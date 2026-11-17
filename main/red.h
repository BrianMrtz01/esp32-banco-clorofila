#pragma once

#include <stddef.h>
#include <stdbool.h>
#include "esp_err.h"

typedef enum {
    RED_DESCONECTADA = 0,
    RED_CONECTANDO,
    RED_STA_CONECTADA,   // conectado al Wi-Fi de casa / la universidad
    RED_AP_RESCATE,      // el ESP32 crea su propia red
} red_estado_t;

// Arranca el Wi-Fi. Intenta conectarse con las credenciales
// guardadas; si no lo consigue, levanta el AP de rescate.
esp_err_t    red_init(void);

red_estado_t red_estado(void);
const char  *red_estado_texto(void);
void         red_ip_texto(char *buf, size_t len);

esp_err_t red_guardar_credenciales(const char *ssid, const char *pass);
void      red_leer_credenciales(char *ssid, size_t ls, char *pass, size_t lp);