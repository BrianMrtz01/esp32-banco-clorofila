// ============================================================
//  sensores.c  -  lectura real del hardware
// ------------------------------------------------------------
//  Ciclo de medida completo:
//     1. todo apagado        -> OSCURO   (luz ambiente)
//     2. LED rojo encendido  -> ROJO
//     3. LED verde encendido -> VERDE
//     4. turbidez (SEN0189)
//     5. temperatura (DS18B20 por 1-Wire)
//
//  El DS18B20 se habla a mano, sin librerias externas, para no
//  depender de componentes que haya que descargar.
// ============================================================

#include <string.h>

#include "sensores.h"
#include "driver/gpio.h"
#include "esp_adc/adc_oneshot.h"
#include "esp_rom_sys.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include "freertos/semphr.h"

static const char *TAG = "sensores";

// ============================================================
//  PINES  -  cambiar aqui cuando esten decididos
// ============================================================
// Canales de ADC1. Equivalencia en el ESP32:
//   CH0=GPIO36  CH3=GPIO39  CH4=GPIO32  CH5=GPIO33
//   CH6=GPIO34  CH7=GPIO35
// OJO: tienen que ser de ADC1. El ADC2 no funciona con Wi-Fi.
#define CH_LDR          ADC_CHANNEL_0    // ASIGNAR_PIN
#define CH_TURBIDEZ     ADC_CHANNEL_3    // ASIGNAR_PIN

// El SEN0189 se alimenta a 5 V y saca hasta ~4,5 V. El pin del
// ESP32 no aguanta mas de 3,3 V: hay que meter un divisor
//     salida SEN0189 ---- 10k ----+---- 20k ---- GND
//                                 |
//                             pin ADC
// (4,5 V * 20/30 = 3,0 V)

// Salidas digitales para los dos colores del LED RGB
#define PIN_LED_ROJO    GPIO_NUM_25      // ASIGNAR_PIN
#define PIN_LED_VERDE   GPIO_NUM_26      // ASIGNAR_PIN

// 1-Wire del DS18B20. NO puede ser 34-39 (son solo entrada).
#define PIN_DS18B20     GPIO_NUM_4       // ASIGNAR_PIN

// ============================================================
//  AJUSTES
// ============================================================
// Cuantas lecturas de ADC se promedian en cada medida.
// El ADC del ESP32 es ruidoso: sin esto, las lecturas bailan.
#define N_PROMEDIO      64

// Espera entre encender un LED y medir. El LDR es lento:
// tarda decenas de ms en estabilizarse y arrastra "memoria"
// de la luz anterior.
#define ESPERA_LDR_MS   200

// Cableado del LDR que damos por supuesto:
//     3V3 ---- LDR ---- (pin ADC) ---- 10k ---- GND
// Con ese orden, MAS luz = MAS lectura.
// Si lo cableas al reves, pon esto a 1.
#define INVERTIR_LDR    0

static adc_oneshot_unit_handle_t s_adc;
static muestra_t                 s_ultima;
static SemaphoreHandle_t         s_mtx;

// ============================================================
//  1-Wire a pelo (DS18B20)
// ------------------------------------------------------------
//  El pin se configura en drenador abierto: poner un 0 tira la
//  linea abajo, poner un 1 la suelta y la resistencia de 4,7k
//  la sube. Esa resistencia es OBLIGATORIA, no es opcional.
// ============================================================
static portMUX_TYPE s_ow_mux = portMUX_INITIALIZER_UNLOCKED;

static inline void ow_bajo(void)  { gpio_set_level(PIN_DS18B20, 0); }
static inline void ow_libre(void) { gpio_set_level(PIN_DS18B20, 1); }

static void ow_init(void)
{
    gpio_config_t io = {
        .pin_bit_mask = 1ULL << PIN_DS18B20,
        .mode         = GPIO_MODE_INPUT_OUTPUT_OD,
        .pull_up_en   = GPIO_PULLUP_ENABLE,
    };
    gpio_config(&io);
    ow_libre();
}

static bool ow_reset(void)
{
    bool presencia;

    // Los tiempos son criticos: si FreeRTOS nos interrumpe en
    // medio, el DS18B20 no entiende nada. De ahi la seccion
    // critica.
    portENTER_CRITICAL(&s_ow_mux);
    ow_bajo();
    esp_rom_delay_us(480);
    ow_libre();
    esp_rom_delay_us(70);
    presencia = (gpio_get_level(PIN_DS18B20) == 0);
    portEXIT_CRITICAL(&s_ow_mux);

    esp_rom_delay_us(410);
    return presencia;
}

static void ow_escribir_bit(int bit)
{
    portENTER_CRITICAL(&s_ow_mux);
    ow_bajo();
    esp_rom_delay_us(bit ? 6 : 60);
    ow_libre();
    esp_rom_delay_us(bit ? 64 : 10);
    portEXIT_CRITICAL(&s_ow_mux);
}

static int ow_leer_bit(void)
{
    int b;

    portENTER_CRITICAL(&s_ow_mux);
    ow_bajo();
    esp_rom_delay_us(6);
    ow_libre();
    esp_rom_delay_us(9);
    b = gpio_get_level(PIN_DS18B20);
    portEXIT_CRITICAL(&s_ow_mux);

    esp_rom_delay_us(55);
    return b;
}

static void ow_escribir_byte(uint8_t b)
{
    for (int i = 0; i < 8; i++) {
        ow_escribir_bit(b & 0x01);
        b >>= 1;
    }
}

static uint8_t ow_leer_byte(void)
{
    uint8_t b = 0;
    for (int i = 0; i < 8; i++) {
        if (ow_leer_bit()) b |= (1 << i);
    }
    return b;
}

// CRC de Dallas, para descartar lecturas corruptas
static uint8_t ow_crc8(const uint8_t *d, int n)
{
    uint8_t crc = 0;
    while (n--) {
        uint8_t b = *d++;
        for (int i = 0; i < 8; i++) {
            uint8_t mix = (crc ^ b) & 0x01;
            crc >>= 1;
            if (mix) crc ^= 0x8C;
            b >>= 1;
        }
    }
    return crc;
}

static bool ds18b20_leer(float *temp)
{
    // 0xCC = "saltar ROM": vale porque solo hay un sensor
    //        en el bus. Con dos habria que direccionarlos.
    // 0x44 = "convierte temperatura"
    if (!ow_reset()) return false;
    ow_escribir_byte(0xCC);
    ow_escribir_byte(0x44);

    // A 12 bits la conversion tarda hasta 750 ms.
    // Bloquea la tarea de muestreo, pero no pasa nada: esa
    // tarea no tiene otra cosa que hacer, y el periodo son 5 s.
    vTaskDelay(pdMS_TO_TICKS(750));

    // 0xBE = "dame el scratchpad" (9 bytes)
    if (!ow_reset()) return false;
    ow_escribir_byte(0xCC);
    ow_escribir_byte(0xBE);

    uint8_t d[9];
    for (int i = 0; i < 9; i++) d[i] = ow_leer_byte();

    if (ow_crc8(d, 8) != d[8]) {
        ESP_LOGW(TAG, "CRC del DS18B20 incorrecto, descarto lectura");
        return false;
    }

    int16_t crudo = (int16_t)((d[1] << 8) | d[0]);
    *temp = crudo / 16.0f;
    return true;
}

// ============================================================
//  ADC
// ============================================================
static int32_t leer_adc(adc_channel_t canal)
{
    int32_t suma = 0;
    int v;

    for (int i = 0; i < N_PROMEDIO; i++) {
        if (adc_oneshot_read(s_adc, canal, &v) != ESP_OK) return -1;
        suma += v;
    }
    return suma / N_PROMEDIO;
}

static int32_t leer_ldr(void)
{
    int32_t v = leer_adc(CH_LDR);
    if (v < 0) return -1;
#if INVERTIR_LDR
    v = 4095 - v;
#endif
    return v;
}

// ============================================================
//  API
// ============================================================
esp_err_t sensores_init(void)
{
    s_mtx = xSemaphoreCreateMutex();
    if (s_mtx == NULL) return ESP_ERR_NO_MEM;

    // --- ADC1 ---
    adc_oneshot_unit_init_cfg_t uni = { .unit_id = ADC_UNIT_1 };
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&uni, &s_adc));

    adc_oneshot_chan_cfg_t ch = {
        .atten    = ADC_ATTEN_DB_12,   // rango hasta ~3,1 V
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    ESP_ERROR_CHECK(adc_oneshot_config_channel(s_adc, CH_LDR,      &ch));
    ESP_ERROR_CHECK(adc_oneshot_config_channel(s_adc, CH_TURBIDEZ, &ch));

    // --- LEDs ---
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << PIN_LED_ROJO) | (1ULL << PIN_LED_VERDE),
        .mode         = GPIO_MODE_OUTPUT,
    };
    ESP_ERROR_CHECK(gpio_config(&io));
    gpio_set_level(PIN_LED_ROJO,  0);
    gpio_set_level(PIN_LED_VERDE, 0);

    // --- DS18B20 ---
    ow_init();
    if (!ow_reset()) {
        ESP_LOGW(TAG, "el DS18B20 no responde. Comprueba la "
                      "resistencia de 4,7k y el pin %d", PIN_DS18B20);
    } else {
        ESP_LOGI(TAG, "DS18B20 detectado");
    }

    ESP_LOGI(TAG, "sensores listos");
    return ESP_OK;
}

esp_err_t sensores_leer(muestra_t *out)
{
    if (out == NULL) return ESP_ERR_INVALID_ARG;

    // --- 1. OSCURO: cuanta luz ambiente esta entrando ---
    gpio_set_level(PIN_LED_ROJO,  0);
    gpio_set_level(PIN_LED_VERDE, 0);
    vTaskDelay(pdMS_TO_TICKS(ESPERA_LDR_MS));
    out->oscuro = leer_ldr();

    // --- 2. ROJO ---
    gpio_set_level(PIN_LED_ROJO, 1);
    vTaskDelay(pdMS_TO_TICKS(ESPERA_LDR_MS));
    out->rojo = leer_ldr();
    gpio_set_level(PIN_LED_ROJO, 0);

    // --- 3. VERDE ---
    // Esperamos antes de encender para que el LDR se olvide
    // del rojo anterior.
    vTaskDelay(pdMS_TO_TICKS(ESPERA_LDR_MS));
    gpio_set_level(PIN_LED_VERDE, 1);
    vTaskDelay(pdMS_TO_TICKS(ESPERA_LDR_MS));
    out->verde = leer_ldr();
    gpio_set_level(PIN_LED_VERDE, 0);

    // --- 4. TURBIDEZ ---
    out->turbidez = leer_adc(CH_TURBIDEZ);

    // --- 5. TEMPERATURA ---
    out->temp_valida = ds18b20_leer(&out->temperatura_c);
    if (!out->temp_valida) out->temperatura_c = 0.0f;

    if (out->oscuro < 0 || out->rojo < 0 ||
        out->verde  < 0 || out->turbidez < 0) {
        ESP_LOGE(TAG, "fallo leyendo el ADC");
        return ESP_FAIL;
    }

    xSemaphoreTake(s_mtx, portMAX_DELAY);
    s_ultima = *out;
    xSemaphoreGive(s_mtx);

    return ESP_OK;
}

void sensores_ultima(muestra_t *out)
{
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    *out = s_ultima;
    xSemaphoreGive(s_mtx);
}

float sensores_indice_bruto(const muestra_t *m)
{
    if (m == NULL) return 0.0f;

    // Restar el oscuro quita la luz ambiente y la corriente de
    // reposo del sensor. Es lo que hace que el montaje funcione
    // sin caja totalmente estanca.
    float rojo  = (float)(m->rojo  - m->oscuro);
    float verde = (float)(m->verde - m->oscuro);

    if (rojo  < 0.0f) rojo  = 0.0f;
    if (verde < 0.0f) verde = 0.0f;

    float suma = verde + rojo;
    if (suma < 1.0f) return 0.0f;

    return (verde - rojo) / suma;
}

float sensores_turbidez_norm(const muestra_t *m, float ref)
{
    if (m == NULL) return 0.0f;

    // El SEN0189 da MENOS tension cuanto mas turbia esta el agua.
    // Se compara con la lectura del agua limpia (ref, se guarda al
    // fijar el cero con la Muestra A): 0 = como el agua limpia,
    // 1 = opaca del todo. Sin referencia se usa el fondo de escala.
    if (ref < 1.0f) ref = 4095.0f;

    float t = (ref - (float)m->turbidez) / ref;
    if (t < 0.0f) t = 0.0f;
    if (t > 1.0f) t = 1.0f;
    return t;
}