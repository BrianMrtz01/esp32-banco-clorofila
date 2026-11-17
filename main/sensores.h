#pragma once

#include <stdint.h>
#include "esp_err.h"
#include "telemetria.h"   // resultado_t

// ------------------------------------------------------------
//  Conexionado (ajustalo a tu placa). ADC1 es obligatorio: el
//  ADC2 no se puede usar con el Wi-Fi activo.
//  ESP32 clasico: GPIO32..39 son ADC1.
// ------------------------------------------------------------
#define SENS_GPIO_NIR        34   // fototransistor / fotodiodo NIR
#define SENS_GPIO_TURBIDEZ   35   // sensor optico de turbidez
#define SENS_GPIO_TEMP        4   // DS18B20 (1-Wire) + pull-up 4k7 a 3V3

// Medidas crudas, sin procesar
typedef struct {
    int32_t nir;            // cuentas ADC filtradas (0..4095)
    int32_t turbidez;       // cuentas ADC filtradas (0..4095)
    float   temperatura_c;  // NAN si el sensor falla
} medida_cruda_t;

esp_err_t sensores_init(void);

// Lee los tres sensores (bloquea ~0,8 s por la conversion del DS18B20)
esp_err_t sensores_leer_crudo(medida_cruda_t *m);

// Lee, aplica la calibracion y rellena el resultado listo para
// mostrar/enviar:  indice = (NIR - k*Turbidez) - cero_base
esp_err_t sensores_medir(resultado_t *r);

// Calibracion de la Muestra A (agua destilada): promedia varias
// lecturas y guarda el "cero base" en NVS.
esp_err_t sensores_calibrar_cero(void);
