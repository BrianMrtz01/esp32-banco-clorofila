#pragma once

#include <stdint.h>
#include "esp_err.h"

// Parametros que sobreviven al apagado (guardados en NVS)
typedef struct {
    int32_t cero_base;      // lectura con agua destilada (Muestra A)
    float   k;              // factor de correccion por turbidez
    int32_t umbral_alarma;  // indice a partir del cual avisamos
    int32_t periodo_ms;     // cada cuanto se muestrea
    float   temp_riesgo;    // temperatura a partir de la cual hay riesgo
} calib_t;

esp_err_t calibracion_init(void);
void      calibracion_get(calib_t *out);

esp_err_t calibracion_set_cero(int32_t v);
esp_err_t calibracion_set_k(float v);
esp_err_t calibracion_set_umbral(int32_t v);
esp_err_t calibracion_set_periodo(int32_t v);
esp_err_t calibracion_set_temp_riesgo(float v);
esp_err_t calibracion_reset_defaults(void);