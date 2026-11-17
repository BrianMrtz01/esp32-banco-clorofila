#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

// Resultado ya procesado, listo para enviar o mostrar
typedef struct {
    float   indice;
    float   temperatura_c;
    int32_t nir_crudo;
    int32_t turbidez_cruda;
    bool    alarma;
} resultado_t;

esp_err_t telemetria_init(void);
esp_err_t telemetria_enviar(const resultado_t *r);
bool      telemetria_conectada(void);

esp_err_t telemetria_guardar_config(const char *host, const char *token);
void      telemetria_leer_config(char *host, size_t lh, char *token, size_t lt);