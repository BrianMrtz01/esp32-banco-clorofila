// ============================================================
//  sensores.c  -  NIR + turbidez (ADC1) y temperatura (DS18B20)
// ------------------------------------------------------------
//  Cada canal analogico se muestrea N veces, se descartan el
//  maximo y el minimo y se promedia (filtro de recorte).
//
//  Indice Clorofila Corregido = NIR - k * Turbidez
//  Se le resta ademas el cero base medido con la Muestra A.
// ============================================================

#include <math.h>

#include "sensores.h"
#include "calibracion.h"
#include "esp_adc/adc_oneshot.h"
#include "driver/gpio.h"
#include "esp_rom_sys.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "sens";

#define N_MUESTRAS      32
#define N_CAL_CERO      10        // lecturas para calibrar el cero

static adc_oneshot_unit_handle_t s_adc = NULL;
static adc_channel_t s_ch_nir, s_ch_turb;
static portMUX_TYPE  s_mux = portMUX_INITIALIZER_UNLOCKED;

// ------------------------------------------------------------
//  ADC
// ------------------------------------------------------------
static esp_err_t adc_canal(int gpio, adc_channel_t *canal)
{
    adc_unit_t unidad;
    esp_err_t err = adc_oneshot_io_to_channel(gpio, &unidad, canal);
    if (err != ESP_OK) return err;
    if (unidad != ADC_UNIT_1) {
        ESP_LOGE(TAG, "GPIO%d no es ADC1", gpio);
        return ESP_ERR_INVALID_ARG;
    }

    adc_oneshot_chan_cfg_t cfg = {
        .atten    = ADC_ATTEN_DB_12,      // rango ~0..3,1 V
        .bitwidth = ADC_BITWIDTH_DEFAULT,
    };
    return adc_oneshot_config_channel(s_adc, *canal, &cfg);
}

// Promedio recortado: quita el mayor y el menor
static int32_t leer_adc(adc_channel_t canal)
{
    int32_t suma = 0, mn = INT32_MAX, mx = INT32_MIN;
    int validas = 0;

    for (int i = 0; i < N_MUESTRAS; i++) {
        int v;
        if (adc_oneshot_read(s_adc, canal, &v) != ESP_OK) continue;
        suma += v;
        if (v < mn) mn = v;
        if (v > mx) mx = v;
        validas++;
        esp_rom_delay_us(200);
    }

    if (validas < 3) return -1;
    return (suma - mn - mx) / (validas - 2);
}

// ------------------------------------------------------------
//  DS18B20 por bit-banging (un solo sensor en el bus)
// ------------------------------------------------------------
static inline void ow_bajo(void)  { gpio_set_level(SENS_GPIO_TEMP, 0); }
static inline void ow_libre(void) { gpio_set_level(SENS_GPIO_TEMP, 1); }
static inline int  ow_nivel(void) { return gpio_get_level(SENS_GPIO_TEMP); }

static bool ow_reset(void)
{
    portENTER_CRITICAL(&s_mux);
    ow_bajo();  esp_rom_delay_us(480);
    ow_libre(); esp_rom_delay_us(70);
    bool presente = (ow_nivel() == 0);
    portEXIT_CRITICAL(&s_mux);
    esp_rom_delay_us(410);
    return presente;
}

static void ow_escribir_bit(int b)
{
    portENTER_CRITICAL(&s_mux);
    ow_bajo();
    esp_rom_delay_us(b ? 6 : 60);
    ow_libre();
    esp_rom_delay_us(b ? 64 : 10);
    portEXIT_CRITICAL(&s_mux);
}

static int ow_leer_bit(void)
{
    portENTER_CRITICAL(&s_mux);
    ow_bajo();  esp_rom_delay_us(3);
    ow_libre(); esp_rom_delay_us(10);
    int b = ow_nivel();
    portEXIT_CRITICAL(&s_mux);
    esp_rom_delay_us(53);
    return b;
}

static void ow_escribir(uint8_t v)
{
    for (int i = 0; i < 8; i++) ow_escribir_bit((v >> i) & 1);
}

static uint8_t ow_leer(void)
{
    uint8_t v = 0;
    for (int i = 0; i < 8; i++) v |= (uint8_t)(ow_leer_bit() << i);
    return v;
}

static uint8_t crc8(const uint8_t *d, int n)
{
    uint8_t crc = 0;
    for (int i = 0; i < n; i++) {
        uint8_t b = d[i];
        for (int j = 0; j < 8; j++) {
            uint8_t mix = (crc ^ b) & 1;
            crc >>= 1;
            if (mix) crc ^= 0x8C;
            b >>= 1;
        }
    }
    return crc;
}

static float leer_temperatura(void)
{
    if (!ow_reset()) return NAN;
    ow_escribir(0xCC);                 // SKIP ROM
    ow_escribir(0x44);                 // CONVERT T
    vTaskDelay(pdMS_TO_TICKS(750));    // 12 bits => 750 ms

    if (!ow_reset()) return NAN;
    ow_escribir(0xCC);
    ow_escribir(0xBE);                 // READ SCRATCHPAD

    uint8_t sp[9];
    for (int i = 0; i < 9; i++) sp[i] = ow_leer();

    if (crc8(sp, 8) != sp[8]) {
        ESP_LOGW(TAG, "CRC DS18B20 incorrecto");
        return NAN;
    }

    int16_t raw = (int16_t)((sp[1] << 8) | sp[0]);
    float t = raw / 16.0f;
    if (t < -55.0f || t > 125.0f || raw == 0x0550) return NAN;  // 85 C = reset de fabrica
    return t;
}

// ------------------------------------------------------------
//  API
// ------------------------------------------------------------
esp_err_t sensores_init(void)
{
    adc_oneshot_unit_init_cfg_t u = { .unit_id = ADC_UNIT_1 };
    ESP_ERROR_CHECK(adc_oneshot_new_unit(&u, &s_adc));

    ESP_ERROR_CHECK(adc_canal(SENS_GPIO_NIR,      &s_ch_nir));
    ESP_ERROR_CHECK(adc_canal(SENS_GPIO_TURBIDEZ, &s_ch_turb));

    gpio_config_t io = {
        .pin_bit_mask = 1ULL << SENS_GPIO_TEMP,
        .mode         = GPIO_MODE_INPUT_OUTPUT_OD,
        .pull_up_en   = GPIO_PULLUP_ENABLE,   // ayuda; pon igualmente el 4k7 externo
    };
    ESP_ERROR_CHECK(gpio_config(&io));
    ow_libre();

    ESP_LOGI(TAG, "sensores listos (NIR=GPIO%d, turb=GPIO%d, temp=GPIO%d)",
             SENS_GPIO_NIR, SENS_GPIO_TURBIDEZ, SENS_GPIO_TEMP);
    return ESP_OK;
}

esp_err_t sensores_leer_crudo(medida_cruda_t *m)
{
    if (m == NULL || s_adc == NULL) return ESP_ERR_INVALID_STATE;

    m->nir           = leer_adc(s_ch_nir);
    m->turbidez      = leer_adc(s_ch_turb);
    m->temperatura_c = leer_temperatura();

    if (m->nir < 0 || m->turbidez < 0) return ESP_FAIL;
    return ESP_OK;
}

esp_err_t sensores_medir(resultado_t *r)
{
    if (r == NULL) return ESP_ERR_INVALID_ARG;

    medida_cruda_t m;
    esp_err_t err = sensores_leer_crudo(&m);
    if (err != ESP_OK) return err;

    calib_t cal;
    calibracion_get(&cal);

    float indice = ((float)m.nir - cal.k * (float)m.turbidez) - (float)cal.cero_base;
    if (indice < 0.0f) indice = 0.0f;   // ruido por debajo del cero

    r->indice         = indice;
    r->nir_crudo      = m.nir;
    r->turbidez_cruda = m.turbidez;
    r->temperatura_c  = isnan(m.temperatura_c) ? -127.0f : m.temperatura_c;
    r->alarma         = (indice >= (float)cal.umbral_alarma);

    ESP_LOGI(TAG, "NIR=%ld turb=%ld T=%.1f -> indice=%.1f %s",
             (long)m.nir, (long)m.turbidez, r->temperatura_c, indice,
             r->alarma ? "[ALARMA]" : "");
    return ESP_OK;
}

esp_err_t sensores_calibrar_cero(void)
{
    calib_t cal;
    calibracion_get(&cal);

    float acum = 0;
    int   ok   = 0;

    for (int i = 0; i < N_CAL_CERO; i++) {
        int32_t nir  = leer_adc(s_ch_nir);
        int32_t turb = leer_adc(s_ch_turb);
        if (nir >= 0 && turb >= 0) {
            acum += (float)nir - cal.k * (float)turb;
            ok++;
        }
        vTaskDelay(pdMS_TO_TICKS(200));
    }

    if (ok == 0) return ESP_FAIL;

    int32_t cero = (int32_t)lroundf(acum / ok);
    ESP_LOGI(TAG, "cero medido con %d lecturas: %ld", ok, (long)cero);
    return calibracion_set_cero(cero);
}
