// ============================================================
//  banco_clorofila - main.c
// ------------------------------------------------------------
//  Arranca el sistema y crea las tareas. A partir de ese
//  momento app_main() termina y todo corre por su cuenta.
//
//    [sensores] --> muestreo --> COLA --> procesado --+--> MQTT
//                                                     |
//                                                     +--> OLED
// ============================================================

#include <stdio.h>
#include <string.h>

#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/queue.h"
#include "freertos/semphr.h"
#include "esp_log.h"

#include "calibracion.h"
#include "sensores.h"
#include "pantalla.h"
#include "red.h"
#include "servidor_web.h"
#include "telemetria.h"

static const char *TAG = "main";

#define LARGO_COLA 10

static QueueHandle_t q_muestras;     // muestreo  -> procesado
static QueueHandle_t q_resultados;   // procesado -> telemetria

// Ultimo resultado calculado, para que la pantalla lo lea sin
// competir con la cola de telemetria. Protegido con mutex
// porque lo escribe una tarea y lo lee otra.
static resultado_t       s_ultimo_res;
static SemaphoreHandle_t s_mtx_res;
static bool              s_hay_datos = false;

// ------------------------------------------------------------
//  TAREA 1: muestreo
//  Solo lee los sensores y suelta la muestra en la cola.
//  Ni calcula ni toca la red: asi nada puede pararla.
// ------------------------------------------------------------
static void tarea_muestreo(void *arg)
{
    TickType_t ultimo = xTaskGetTickCount();

    while (1) {
        calib_t cal;
        calibracion_get(&cal);

        muestra_t m;
        if (sensores_leer(&m) == ESP_OK) {
            // El 0 significa "no esperes si la cola esta llena".
            // Preferimos perder una muestra antes que bloquear
            // el muestreo.
            if (xQueueSend(q_muestras, &m, 0) != pdTRUE) {
                ESP_LOGW(TAG, "cola llena, descarto muestra");
            }
        }

        // vTaskDelayUntil marca un periodo EXACTO. Con
        // vTaskDelay el periodo se iria desviando, porque no
        // descuenta lo que tarda el propio codigo.
        vTaskDelayUntil(&ultimo, pdMS_TO_TICKS(cal.periodo_ms));
    }
}

// ------------------------------------------------------------
//  TAREA 2: procesado
//  Aplica la calibracion, calcula el indice y decide la alarma.
//  Duerme en xQueueReceive hasta que llega algo, asi que no
//  gasta CPU cuando no hay trabajo.
// ------------------------------------------------------------
static void tarea_procesado(void *arg)
{
    muestra_t m;

    while (1) {
        if (xQueueReceive(q_muestras, &m, portMAX_DELAY) != pdTRUE) continue;

        calib_t cal;
        calibracion_get(&cal);

        float bruto = sensores_indice_bruto(&m);
        float turb  = sensores_turbidez_norm(&m, cal.turb_ref);

        //  1) quitar el cero del agua limpia   (Muestra A)
        //  2) quitar la turbidez residual      (factor k, Muestra B)
        float indice = bruto - cal.cero_base - (cal.k * turb);
        if (indice < 0.0f) indice = 0.0f;

        // Dos niveles: la alarma solo mira el indice, asi salta con
        // la Muestra D aunque el agua este a temperatura ambiente.
        // El riesgo de floracion exige ademas el agua caliente.
        bool alarma = indice > cal.umbral_alarma;
        bool riesgo = alarma
                   && m.temp_valida
                   && (m.temperatura_c > cal.temp_riesgo);

        ESP_LOGI(TAG,
            "osc=%4ld R=%4ld V=%4ld turb=%4ld (%.3f) T=%.1fC | bruto=%.4f -> indice=%.4f  %s",
            (long)m.oscuro, (long)m.rojo, (long)m.verde, (long)m.turbidez, turb,
            m.temperatura_c, bruto, indice,
            riesgo ? "*** RIESGO ***" : alarma ? "*** ALARMA ***" : "ok");

        resultado_t r = {
            .indice         = indice,
            .temperatura_c  = m.temperatura_c,
            .temp_valida    = m.temp_valida,
            .rojo_crudo     = m.rojo  - m.oscuro,
            .verde_crudo    = m.verde - m.oscuro,
            .turbidez_cruda = m.turbidez,
            .turbidez_norm  = turb,
            .alarma         = alarma,
            .riesgo         = riesgo,
        };

        // Cola de longitud 1 con sobrescritura: la telemetria
        // manda siempre el valor mas reciente. Si la red va
        // lenta se pierden los intermedios, que es lo correcto.
        xQueueOverwrite(q_resultados, &r);

        // Copia para la pantalla
        xSemaphoreTake(s_mtx_res, portMAX_DELAY);
        s_ultimo_res = r;
        s_hay_datos  = true;
        xSemaphoreGive(s_mtx_res);
    }
}

// ------------------------------------------------------------
//  TAREA 3: telemetria
//  La unica que toca la red. Si se queda bloqueada esperando
//  al servidor, las demas siguen funcionando.
// ------------------------------------------------------------
static void tarea_telemetria(void *arg)
{
    resultado_t r;

    while (1) {
        if (xQueueReceive(q_resultados, &r, portMAX_DELAY) != pdTRUE) continue;

        if (telemetria_conectada()) {
            telemetria_enviar(&r);
        }
    }
}

// ------------------------------------------------------------
//  TAREA 4: pantalla
//  Prioridad baja: si se refresca medio segundo tarde, da igual.
// ------------------------------------------------------------
static void tarea_oled(void *arg)
{
    while (1) {
        resultado_t r;
        bool hay;

        xSemaphoreTake(s_mtx_res, portMAX_DELAY);
        r   = s_ultimo_res;
        hay = s_hay_datos;
        xSemaphoreGive(s_mtx_res);

        if (hay) {
            pantalla_estado(r.indice, r.temperatura_c, r.temp_valida,
                            r.turbidez_cruda, r.alarma, r.riesgo,
                            red_estado_texto());
        } else {
            char ip[16];
            red_ip_texto(ip, sizeof(ip));

            pantalla_limpiar();
            pantalla_texto(0, "BANCO CLOROFILA");
            pantalla_texto(1, "esperando medida");
            pantalla_texto(2, red_estado_texto());
            pantalla_texto(3, ip);
            pantalla_mostrar();
        }

        vTaskDelay(pdMS_TO_TICKS(500));
    }
}

// ------------------------------------------------------------
//  ARRANQUE
// ------------------------------------------------------------
void app_main(void)
{
    ESP_LOGI(TAG, "=== Banco de pruebas de clorofila ===");

    // 1) Calibracion guardada en NVS (o valores por defecto)
    ESP_ERROR_CHECK(calibracion_init());

    // 2) Sensores
    ESP_ERROR_CHECK(sensores_init());

    // 3) Pantalla, cuanto antes mejor: asi se ve que arranca
    ESP_ERROR_CHECK(pantalla_init());
    pantalla_limpiar();
    pantalla_texto(0, "BANCO CLOROFILA");
    pantalla_texto(1, "iniciando...");
    pantalla_mostrar();

    // 4) Colas y mutex
    q_muestras   = xQueueCreate(LARGO_COLA, sizeof(muestra_t));
    q_resultados = xQueueCreate(1, sizeof(resultado_t));
    s_mtx_res    = xSemaphoreCreateMutex();

    if (q_muestras == NULL || q_resultados == NULL || s_mtx_res == NULL) {
        ESP_LOGE(TAG, "no se pudieron crear las colas, me paro");
        pantalla_texto(1, "ERROR COLAS");
        pantalla_mostrar();
        return;
    }
    memset(&s_ultimo_res, 0, sizeof(s_ultimo_res));

    // 5) Red: intenta conectarse y, si no puede, levanta el AP
    ESP_ERROR_CHECK(red_init());
    servidor_web_iniciar();

    // 6) MQTT solo tiene sentido si hay salida a internet
    if (red_estado() == RED_STA_CONECTADA) {
        telemetria_init();
    } else {
        ESP_LOGW(TAG, "sin conexion: no arranco MQTT. "
                      "Configura el Wi-Fi desde la pagina web.");
    }

    // 7) Tareas.
    //    Argumentos: funcion, nombre, stack, parametro,
    //                prioridad, handle
    //
    //    El muestreo tiene la prioridad mas alta porque es el
    //    unico que no puede llegar tarde. La pantalla, la mas
    //    baja, porque es la que menos importa.
    xTaskCreate(tarea_muestreo,   "muestreo",   4096, NULL, 5, NULL);
    xTaskCreate(tarea_procesado,  "procesado",  4096, NULL, 4, NULL);
    xTaskCreate(tarea_telemetria, "telemetria", 4096, NULL, 3, NULL);
    xTaskCreate(tarea_oled,       "oled",       3072, NULL, 2, NULL);

    ESP_LOGI(TAG, "tareas arrancadas, app_main termina aqui");

    // app_main puede terminar sin problema: las tareas que ha
    // creado siguen corriendo por su cuenta.
}