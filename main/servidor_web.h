#pragma once

#include "esp_err.h"

// Levanta el servidor HTTP de configuracion.
// Funciona tanto en modo STA (en la IP que de el router) como
// en modo AP de rescate (en http://192.168.4.1).
esp_err_t servidor_web_iniciar(void);
esp_err_t servidor_web_parar(void);