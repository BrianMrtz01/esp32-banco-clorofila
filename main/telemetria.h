#pragma once

#include <stdint.h>
#include <stdbool.h>
#include "esp_err.h"

// Resultado ya procesado, listo para enviar o mostrar
typedef struct {
    float   indice;
    float   temperatura_c;
    bool    temp_valida;
    int32_t rojo_crudo;       // LDR con el LED rojo, ya sin la luz ambiente
    int32_t verde_crudo;      // LDR con el LED verde, ya sin la luz ambiente
    int32_t turbidez_cruda;
    float   turbidez_norm;    // 0 = agua limpia, 1 = opaca
    bool    alarma;           // indice por encima del umbral
    bool    riesgo;           // alarma y ademas agua por encima de temp_riesgo
} resultado_t;

esp_err_t telemetria_init(void);
esp_err_t telemetria_enviar(const resultado_t *r);
bool      telemetria_conectada(void);

esp_err_t telemetria_guardar_config(const char *host, const char *token);
void      telemetria_leer_config(char *host, size_t lh, char *token, size_t lt);