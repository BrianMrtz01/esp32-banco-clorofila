// ============================================================
//  calibracion.c  -  parametros persistentes en NVS
// ------------------------------------------------------------
//  Guarda el cero, el factor k, el umbral, el periodo y la
//  temperatura de riesgo. Sobreviven al apagado, asi que el
//  banco no hay que recalibrarlo cada vez que se enchufa.
//
//  Los valores se mantienen ademas en RAM, protegidos con un
//  mutex: varias tareas los leen a la vez y la telemetria
//  puede escribirlos cuando ThingsBoard manda un cambio.
// ============================================================

#include <string.h>

#include "calibracion.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"

static const char *TAG = "calib";

#define NS "calib"

#define DEF_CERO         0.0f
#define DEF_K            0.0f
#define DEF_UMBRAL       0.30f
#define DEF_PERIODO_MS   5000
#define DEF_TEMP_RIESGO  22.0f
#define DEF_TURB_REF     0.0f

static calib_t           s_cal;
static SemaphoreHandle_t s_mtx;

static esp_err_t guardar_i32(const char *clave, int32_t v)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    err = nvs_set_i32(h, clave, v);
    if (err == ESP_OK) err = nvs_commit(h);   // sin commit no se escribe
    nvs_close(h);
    return err;
}

static esp_err_t guardar_float(const char *clave, float v)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    err = nvs_set_blob(h, clave, &v, sizeof(float));
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);
    return err;
}

static void leer_float(nvs_handle_t h, const char *clave, float *dst)
{
    float  v;
    size_t len = sizeof(float);

    // Solo se acepta si existe y tiene el tamano de un float;
    // si no, dst se queda con el valor por defecto
    if (nvs_get_blob(h, clave, &v, &len) == ESP_OK && len == sizeof(float)) {
        *dst = v;
    }
}

esp_err_t calibracion_init(void)
{
    esp_err_t err = nvs_flash_init();
    if (err == ESP_ERR_NVS_NO_FREE_PAGES || err == ESP_ERR_NVS_NEW_VERSION_FOUND) {
        ESP_ERROR_CHECK(nvs_flash_erase());
        err = nvs_flash_init();
    }
    if (err != ESP_OK) return err;

    s_mtx = xSemaphoreCreateMutex();
    if (s_mtx == NULL) return ESP_ERR_NO_MEM;

    // 1) valores por defecto SIEMPRE primero, para que en el
    //    primer arranque no se lea basura
    s_cal.cero_base     = DEF_CERO;
    s_cal.k             = DEF_K;
    s_cal.umbral_alarma = DEF_UMBRAL;
    s_cal.periodo_ms    = DEF_PERIODO_MS;
    s_cal.temp_riesgo   = DEF_TEMP_RIESGO;
    s_cal.turb_ref      = DEF_TURB_REF;

    // 2) si hay algo guardado, lo pisa
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) == ESP_OK) {
        nvs_get_i32(h, "periodo", &s_cal.periodo_ms);
        leer_float(h, "cero",   &s_cal.cero_base);
        leer_float(h, "k",      &s_cal.k);
        leer_float(h, "umbral", &s_cal.umbral_alarma);
        leer_float(h, "trisk",  &s_cal.temp_riesgo);
        leer_float(h, "tref",   &s_cal.turb_ref);
        nvs_close(h);
    } else {
        ESP_LOGW(TAG, "primer arranque: uso valores por defecto");
    }

    ESP_LOGI(TAG, "cero=%.4f  k=%.4f  umbral=%.3f  periodo=%ld ms  trisk=%.1f C  tref=%.0f",
             s_cal.cero_base, s_cal.k, s_cal.umbral_alarma,
             (long)s_cal.periodo_ms, s_cal.temp_riesgo, s_cal.turb_ref);

    return ESP_OK;
}

void calibracion_get(calib_t *out)
{
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    *out = s_cal;
    xSemaphoreGive(s_mtx);
}

esp_err_t calibracion_set_cero(float v)
{
    esp_err_t err = guardar_float("cero", v);
    if (err == ESP_OK) {
        xSemaphoreTake(s_mtx, portMAX_DELAY);
        s_cal.cero_base = v;
        xSemaphoreGive(s_mtx);
        ESP_LOGI(TAG, "nuevo cero base: %.4f", v);
    }
    return err;
}

esp_err_t calibracion_set_k(float v)
{
    if (v < 0.0f) v = 0.0f;   // una k negativa sumaria turbidez en vez de restarla

    esp_err_t err = guardar_float("k", v);
    if (err == ESP_OK) {
        xSemaphoreTake(s_mtx, portMAX_DELAY);
        s_cal.k = v;
        xSemaphoreGive(s_mtx);
        ESP_LOGI(TAG, "nueva k: %.4f", v);
    }
    return err;
}

esp_err_t calibracion_set_umbral(float v)
{
    if (v < 0.0f) v = 0.0f;   // el indice va de 0 a 1
    if (v > 1.0f) v = 1.0f;

    esp_err_t err = guardar_float("umbral", v);
    if (err == ESP_OK) {
        xSemaphoreTake(s_mtx, portMAX_DELAY);
        s_cal.umbral_alarma = v;
        xSemaphoreGive(s_mtx);
        ESP_LOGI(TAG, "nuevo umbral: %.3f", v);
    }
    return err;
}

esp_err_t calibracion_set_periodo(int32_t v)
{
    if (v < 500) v = 500;   // no dejamos muestrear mas rapido de 0,5 s

    esp_err_t err = guardar_i32("periodo", v);
    if (err == ESP_OK) {
        xSemaphoreTake(s_mtx, portMAX_DELAY);
        s_cal.periodo_ms = v;
        xSemaphoreGive(s_mtx);
        ESP_LOGI(TAG, "nuevo periodo: %ld ms", (long)v);
    }
    return err;
}

esp_err_t calibracion_set_temp_riesgo(float v)
{
    esp_err_t err = guardar_float("trisk", v);
    if (err == ESP_OK) {
        xSemaphoreTake(s_mtx, portMAX_DELAY);
        s_cal.temp_riesgo = v;
        xSemaphoreGive(s_mtx);
        ESP_LOGI(TAG, "nueva temperatura de riesgo: %.1f C", v);
    }
    return err;
}

esp_err_t calibracion_set_turb_ref(float v)
{
    if (v < 0.0f) v = 0.0f;

    esp_err_t err = guardar_float("tref", v);
    if (err == ESP_OK) {
        xSemaphoreTake(s_mtx, portMAX_DELAY);
        s_cal.turb_ref = v;
        xSemaphoreGive(s_mtx);
        ESP_LOGI(TAG, "nueva referencia de turbidez (agua limpia): %.0f", v);
    }
    return err;
}

esp_err_t calibracion_reset_defaults(void)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    err = nvs_erase_all(h);
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);

    if (err == ESP_OK) {
        xSemaphoreTake(s_mtx, portMAX_DELAY);
        s_cal.cero_base     = DEF_CERO;
        s_cal.k             = DEF_K;
        s_cal.umbral_alarma = DEF_UMBRAL;
        s_cal.periodo_ms    = DEF_PERIODO_MS;
        s_cal.temp_riesgo   = DEF_TEMP_RIESGO;
        s_cal.turb_ref      = DEF_TURB_REF;
        xSemaphoreGive(s_mtx);
        ESP_LOGW(TAG, "calibracion borrada, vuelta a valores de fabrica");
    }
    return err;
}