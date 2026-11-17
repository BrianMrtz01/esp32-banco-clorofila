#include <string.h>

#include "calibracion.h"
#include "nvs_flash.h"
#include "nvs.h"
#include "freertos/FreeRTOS.h"
#include "freertos/semphr.h"
#include "esp_log.h"

static const char *TAG = "calib";

#define NS "calib"

#define DEF_CERO         0
#define DEF_K            0.5f
#define DEF_UMBRAL       600
#define DEF_PERIODO_MS   5000
#define DEF_TEMP_RIESGO  22.0f

static calib_t           s_cal;
static SemaphoreHandle_t s_mtx;

static esp_err_t guardar_i32(const char *clave, int32_t v)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    err = nvs_set_i32(h, clave, v);
    if (err == ESP_OK) err = nvs_commit(h);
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
    size_t len = sizeof(float);
    nvs_get_blob(h, clave, dst, &len);   // si falla, dst no se toca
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

    // 1) valores por defecto SIEMPRE primero
    s_cal.cero_base     = DEF_CERO;
    s_cal.k             = DEF_K;
    s_cal.umbral_alarma = DEF_UMBRAL;
    s_cal.periodo_ms    = DEF_PERIODO_MS;
    s_cal.temp_riesgo   = DEF_TEMP_RIESGO;

    // 2) si hay algo guardado, lo pisa
    nvs_handle_t h;
    if (nvs_open(NS, NVS_READONLY, &h) == ESP_OK) {
        nvs_get_i32(h, "cero",    &s_cal.cero_base);
        nvs_get_i32(h, "umbral",  &s_cal.umbral_alarma);
        nvs_get_i32(h, "periodo", &s_cal.periodo_ms);
        leer_float(h, "k",     &s_cal.k);
        leer_float(h, "trisk", &s_cal.temp_riesgo);
        nvs_close(h);
    } else {
        ESP_LOGW(TAG, "primer arranque: uso valores por defecto");
    }

    ESP_LOGI(TAG, "cero=%ld  k=%.3f  umbral=%ld  periodo=%ld ms  trisk=%.1f C",
             (long)s_cal.cero_base, s_cal.k, (long)s_cal.umbral_alarma,
             (long)s_cal.periodo_ms, s_cal.temp_riesgo);

    return ESP_OK;
}

void calibracion_get(calib_t *out)
{
    xSemaphoreTake(s_mtx, portMAX_DELAY);
    *out = s_cal;
    xSemaphoreGive(s_mtx);
}

esp_err_t calibracion_set_cero(int32_t v)
{
    esp_err_t err = guardar_i32("cero", v);
    if (err == ESP_OK) {
        xSemaphoreTake(s_mtx, portMAX_DELAY);
        s_cal.cero_base = v;
        xSemaphoreGive(s_mtx);
        ESP_LOGI(TAG, "nuevo cero base: %ld", (long)v);
    }
    return err;
}

esp_err_t calibracion_set_k(float v)
{
    esp_err_t err = guardar_float("k", v);
    if (err == ESP_OK) {
        xSemaphoreTake(s_mtx, portMAX_DELAY);
        s_cal.k = v;
        xSemaphoreGive(s_mtx);
        ESP_LOGI(TAG, "nueva k: %.3f", v);
    }
    return err;
}

esp_err_t calibracion_set_umbral(int32_t v)
{
    esp_err_t err = guardar_i32("umbral", v);
    if (err == ESP_OK) {
        xSemaphoreTake(s_mtx, portMAX_DELAY);
        s_cal.umbral_alarma = v;
        xSemaphoreGive(s_mtx);
        ESP_LOGI(TAG, "nuevo umbral: %ld", (long)v);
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
        xSemaphoreGive(s_mtx);
        ESP_LOGW(TAG, "calibracion borrada, vuelta a valores de fabrica");
    }
    return err;
}