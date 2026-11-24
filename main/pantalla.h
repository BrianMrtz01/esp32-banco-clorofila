#pragma once

#include <stdbool.h>
#include "esp_err.h"

esp_err_t pantalla_init(void);

void pantalla_limpiar(void);                      // borra el buffer
void pantalla_texto(int fila, const char *txt);   // fila 0..3
void pantalla_mostrar(void);                      // vuelca el buffer

// Pinta la pantalla de estado completa de una vez
void pantalla_estado(float indice,
                     float temperatura_c, bool temp_valida,
                     int32_t turbidez,
                     bool alarma, bool riesgo,
                     const char *estado_red);