#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

typedef struct {
    int32_t oscuro;         // LDR con todos los LEDs apagados
    int32_t rojo;           // LDR con el LED rojo encendido
    int32_t verde;          // LDR con el LED verde encendido
    int32_t turbidez;       // SEN0189
    float   temperatura_c;  // DS18B20
    bool    temp_valida;    // false si el DS18B20 no respondio
} muestra_t;

esp_err_t sensores_init(void);
esp_err_t sensores_leer(muestra_t *out);
void      sensores_ultima(muestra_t *out);

float sensores_indice_bruto(const muestra_t *m);
float sensores_turbidez_norm(const muestra_t *m, float ref);