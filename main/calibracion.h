#pragma once

#include <stdint.h>
#include "esp_err.h"

// Parametros que sobreviven al apagado (guardados en NVS).
// El indice va de 0 a 1, por eso el cero y el umbral son
// decimales y no enteros.
typedef struct {
    float   cero_base;      // indice medido con agua destilada (Muestra A)
    float   k;              // factor de correccion por turbidez (Muestra B)
    float   umbral_alarma;  // indice a partir del cual avisamos (0..1)
    int32_t periodo_ms;     // cada cuanto se muestrea
    float   temp_riesgo;    // temperatura a partir de la cual hay riesgo
    float   turb_ref;       // ADC de turbidez con agua limpia (Muestra A), 0 = sin fijar
} calib_t;

esp_err_t calibracion_init(void);
void      calibracion_get(calib_t *out);

esp_err_t calibracion_set_cero(float v);
esp_err_t calibracion_set_k(float v);
esp_err_t calibracion_set_umbral(float v);
esp_err_t calibracion_set_periodo(int32_t v);
esp_err_t calibracion_set_temp_riesgo(float v);
esp_err_t calibracion_set_turb_ref(float v);
esp_err_t calibracion_reset_defaults(void);