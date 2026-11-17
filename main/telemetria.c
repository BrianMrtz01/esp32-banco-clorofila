// ============================================================
//  telemetria.c  -  cliente MQTT para ThingsBoard
// ------------------------------------------------------------
//  Hacia arriba:  publica las medidas en v1/devices/me/telemetry
//  Hacia abajo:   recibe "atributos compartidos" (umbral, k,
//                 periodo...) y los guarda en NVS.
//
//  La alerta de Telegram NO la manda el ESP32: la dispara el
//  motor de reglas de ThingsBoard al ver el valor publicado.
// ============================================================

#include <string.h>

#include "telemetria.h"
#include "calibracion.h"
#include "nvs.h"
#include "mqtt_client.h"
#include "cJSON.h"
#include "esp_log.h"

static const char *TAG = "telem";

#define NS_MQTT "mqtt"

// Valores por defecto. Se pueden cambiar sin recompilar
// llamando a telemetria_guardar_config().
#define DEF_HOST  "mqtt://demo.thingsboard.io"
#define DEF_TOKEN "PON_AQUI_TU_TOKEN"

#define TOPIC_TELEMETRIA  "v1/devices/me/telemetry"
#define TOPIC_ATRIB_SUB   "v1/devices/me/attributes"
#define TOPIC_ATRIB_RESP  "v1/devices/me/attributes/response/+"
#define TOPIC_ATRIB_REQ   "v1/devices/me/attributes/request/1"

static esp_mqtt_client_handle_t s_cli      = NULL;
static bool                     s_conectada = false;

// ------------------------------------------------------------
//  Configuracion en NVS
// ------------------------------------------------------------
void telemetria_leer_config(char *host, size_t lh, char *token, size_t lt)
{
    if (host)  strncpy(host,  DEF_HOST,  lh - 1), host[lh - 1]  = '\0';
    if (token) strncpy(token, DEF_TOKEN, lt - 1), token[lt - 1] = '\0';

    nvs_handle_t h;
    if (nvs_open(NS_MQTT, NVS_READONLY, &h) != ESP_OK) return;

    if (host)  nvs_get_str(h, "host",  host,  &lh);
    if (token) nvs_get_str(h, "token", token, &lt);
    nvs_close(h);
}

esp_err_t telemetria_guardar_config(const char *host, const char *token)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS_MQTT, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    if (host)  err = nvs_set_str(h, "host",  host);
    if (err == ESP_OK && token) err = nvs_set_str(h, "token", token);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

// ------------------------------------------------------------
//  Aplicar atributos compartidos recibidos
// ------------------------------------------------------------
static void aplicar(cJSON *obj)
{
    cJSON *it;

    if ((it = cJSON_GetObjectItem(obj, "umbral")) && cJSON_IsNumber(it))
        calibracion_set_umbral((int32_t)it->valuedouble);

    if ((it = cJSON_GetObjectItem(obj, "k")) && cJSON_IsNumber(it))
        calibracion_set_k((float)it->valuedouble);

    if ((it = cJSON_GetObjectItem(obj, "periodo")) && cJSON_IsNumber(it))
        calibracion_set_periodo((int32_t)it->valuedouble);

    if ((it = cJSON_GetObjectItem(obj, "cero")) && cJSON_IsNumber(it))
        calibracion_set_cero((int32_t)it->valuedouble);

    if ((it = cJSON_GetObjectItem(obj, "temp_riesgo")) && cJSON_IsNumber(it))
        calibracion_set_temp_riesgo((float)it->valuedouble);
}

static void procesar_atributos(const char *datos, int len)
{
    char *copia = malloc(len + 1);
    if (copia == NULL) return;

    memcpy(copia, datos, len);
    copia[len] = '\0';

    ESP_LOGI(TAG, "atributos recibidos: %s", copia);

    cJSON *root = cJSON_Parse(copia);
    if (root != NULL) {
        // ThingsBoard responde a una peticion metiendo los
        // valores dentro de "shared"; en una actualizacion en
        // caliente los manda sueltos. Cubrimos los dos casos.
        cJSON *shared = cJSON_GetObjectItem(root, "shared");
        aplicar(shared != NULL ? shared : root);
        cJSON_Delete(root);
    }

    free(copia);
}

// ------------------------------------------------------------
//  Eventos MQTT
// ------------------------------------------------------------
static void eventos_mqtt(void *arg, esp_event_base_t base,
                         int32_t id, void *data)
{
    esp_mqtt_event_handle_t ev = (esp_mqtt_event_handle_t)data;

    switch ((esp_mqtt_event_id_t)id) {

    case MQTT_EVENT_CONNECTED:
        s_conectada = true;
        ESP_LOGI(TAG, "conectado a ThingsBoard");

        // Escuchar cambios en caliente desde el dashboard
        esp_mqtt_client_subscribe(s_cli, TOPIC_ATRIB_SUB,  1);
        esp_mqtt_client_subscribe(s_cli, TOPIC_ATRIB_RESP, 1);

        // Y pedir de golpe los valores actuales, por si el
        // ESP32 se reinicio y el dashboard tiene otros
        esp_mqtt_client_publish(s_cli, TOPIC_ATRIB_REQ,
            "{\"sharedKeys\":\"umbral,k,periodo,cero,temp_riesgo\"}",
            0, 1, 0);
        break;

    case MQTT_EVENT_DISCONNECTED:
        s_conectada = false;
        ESP_LOGW(TAG, "desconectado de ThingsBoard");
        break;

    case MQTT_EVENT_DATA:
        procesar_atributos(ev->data, ev->data_len);
        break;

    case MQTT_EVENT_ERROR:
        ESP_LOGE(TAG, "error de MQTT");
        break;

    default:
        break;
    }
}

// ------------------------------------------------------------
//  Arranque y envio
// ------------------------------------------------------------
esp_err_t telemetria_init(void)
{
    char host[96];
    char token[48];
    telemetria_leer_config(host, sizeof(host), token, sizeof(token));

    ESP_LOGI(TAG, "broker: %s", host);

    esp_mqtt_client_config_t cfg = {
        .broker.address.uri   = host,
        .credentials.username = token,   // ThingsBoard usa el
                                         // token como usuario
    };

    s_cli = esp_mqtt_client_init(&cfg);
    if (s_cli == NULL) return ESP_FAIL;

    ESP_ERROR_CHECK(esp_mqtt_client_register_event(
        s_cli, ESP_EVENT_ANY_ID, eventos_mqtt, NULL));

    return esp_mqtt_client_start(s_cli);
}

bool telemetria_conectada(void)
{
    return s_conectada;
}

esp_err_t telemetria_enviar(const resultado_t *r)
{
    if (s_cli == NULL || !s_conectada || r == NULL) {
        return ESP_ERR_INVALID_STATE;
    }

    char payload[200];
    snprintf(payload, sizeof(payload),
        "{\"indice\":%.1f,\"nir\":%ld,\"turbidez\":%ld,"
        "\"temperatura\":%.1f,\"alarma\":%s}",
        r->indice,
        (long)r->nir_crudo,
        (long)r->turbidez_cruda,
        r->temperatura_c,
        r->alarma ? "true" : "false");

    // QoS 1 = "al menos una vez". Mas seguro que QoS 0 para
    // que no se pierda la lectura que dispara la alarma.
    int msg = esp_mqtt_client_publish(s_cli, TOPIC_TELEMETRIA,
                                      payload, 0, 1, 0);

    return (msg >= 0) ? ESP_OK : ESP_FAIL;
}