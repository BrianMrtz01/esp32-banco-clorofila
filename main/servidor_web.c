// ============================================================
//  servidor_web.c  -  pagina de configuracion
// ------------------------------------------------------------
//  Sirve una pagina HTML con dos formularios:
//    - credenciales Wi-Fi
//    - parametros de calibracion
//
//  Permite recalibrar el banco SIN recompilar ni conectar el
//  cable USB. Util en la demo: el tribunal puede ver como se
//  cambia un umbral desde el movil.
// ============================================================

#include <string.h>
#include <stdlib.h>

#include "servidor_web.h"
#include "calibracion.h"
#include "red.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "web";

static httpd_handle_t s_srv = NULL;

// Buffer de la pagina. Es static (no local) porque la pila de
// la tarea del servidor es pequena y 2 KB no caben ahi.
static char s_html[2600];

// ------------------------------------------------------------
//  Decodifica %20, %2F, + ... de los formularios HTML
// ------------------------------------------------------------
static void url_decode(char *s)
{
    char *d = s;
    while (*s) {
        if (*s == '%' && s[1] && s[2]) {
            char hex[3] = { s[1], s[2], '\0' };
            *d++ = (char)strtol(hex, NULL, 16);
            s += 3;
        } else if (*s == '+') {
            *d++ = ' ';
            s++;
        } else {
            *d++ = *s++;
        }
    }
    *d = '\0';
}

// ------------------------------------------------------------
//  GET /   ->  la pagina
// ------------------------------------------------------------
static esp_err_t h_raiz(httpd_req_t *req)
{
    calib_t cal;
    calibracion_get(&cal);

    char ssid[33] = { 0 };
    char pass[65] = { 0 };
    red_leer_credenciales(ssid, sizeof(ssid), pass, sizeof(pass));

    char ip[16];
    red_ip_texto(ip, sizeof(ip));

    snprintf(s_html, sizeof(s_html),
        "<!DOCTYPE html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>Banco de clorofila</title><style>"
        "body{font-family:sans-serif;max-width:480px;margin:16px auto;padding:0 12px}"
        "h2{font-size:17px;margin:22px 0 8px}"
        "label{display:block;margin:10px 0 3px;font-size:14px}"
        "input{width:100%%;padding:7px;box-sizing:border-box;font-size:15px}"
        "button{width:100%%;padding:11px;margin-top:14px;font-size:15px;"
        "background:#1d9e75;color:#fff;border:0;border-radius:6px}"
        ".e{background:#eee;padding:9px;border-radius:6px;font-size:14px}"
        "</style></head><body>"
        "<h1 style='font-size:20px'>Banco de clorofila</h1>"
        "<div class='e'>Estado: <b>%s</b><br>IP: %s</div>"

        "<h2>Wi-Fi</h2><form method='POST' action='/wifi'>"
        "<label>Red (SSID)</label><input name='ssid' value='%s'>"
        "<label>Contrasena</label><input name='pass' type='password' value='%s'>"
        "<button>Guardar y reiniciar</button></form>"

        "<h2>Calibracion</h2><form method='POST' action='/calib'>"
        "<label>Cero base (Muestra A)</label><input name='cero' value='%ld'>"
        "<label>Factor k (turbidez)</label><input name='k' value='%.3f'>"
        "<label>Umbral de alarma</label><input name='umbral' value='%ld'>"
        "<label>Periodo de muestreo (ms)</label><input name='periodo' value='%ld'>"
        "<label>Temperatura de riesgo (C)</label><input name='trisk' value='%.1f'>"
        "<button>Guardar calibracion</button></form>"
        "</body></html>",
        red_estado_texto(), ip, ssid, pass,
        (long)cal.cero_base, cal.k, (long)cal.umbral_alarma,
        (long)cal.periodo_ms, cal.temp_riesgo);

    httpd_resp_set_type(req, "text/html");
    return httpd_resp_sendstr(req, s_html);
}

// ------------------------------------------------------------
//  Lee el cuerpo de un POST a un buffer
// ------------------------------------------------------------
static int leer_cuerpo(httpd_req_t *req, char *buf, size_t len)
{
    size_t total = req->content_len;
    if (total >= len) total = len - 1;

    int leido = httpd_req_recv(req, buf, total);
    if (leido <= 0) return -1;

    buf[leido] = '\0';
    return leido;
}

// Saca un campo del formulario y lo decodifica
static bool campo(const char *cuerpo, const char *clave,
                  char *out, size_t len)
{
    if (httpd_query_key_value(cuerpo, clave, out, len) != ESP_OK) return false;
    url_decode(out);
    return true;
}

// ------------------------------------------------------------
//  POST /wifi
// ------------------------------------------------------------
static void tarea_reinicio(void *arg)
{
    vTaskDelay(pdMS_TO_TICKS(1500));
    esp_restart();
}

static esp_err_t h_wifi(httpd_req_t *req)
{
    char cuerpo[160];
    if (leer_cuerpo(req, cuerpo, sizeof(cuerpo)) < 0) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    char ssid[33] = { 0 };
    char pass[65] = { 0 };
    campo(cuerpo, "ssid", ssid, sizeof(ssid));
    campo(cuerpo, "pass", pass, sizeof(pass));

    if (ssid[0] == '\0') {
        httpd_resp_set_type(req, "text/html");
        return httpd_resp_sendstr(req,
            "<meta charset='utf-8'><p>El SSID no puede estar vacio."
            "<a href='/'>Volver</a>");
    }

    red_guardar_credenciales(ssid, pass);
    ESP_LOGI(TAG, "nuevas credenciales, reiniciando");

    httpd_resp_set_type(req, "text/html");
    httpd_resp_sendstr(req,
        "<meta charset='utf-8'><p>Guardado. Reiniciando para "
        "conectarse a la nueva red...");

    xTaskCreate(tarea_reinicio, "reinicio", 2048, NULL, 5, NULL);
    return ESP_OK;
}

// ------------------------------------------------------------
//  POST /calib
// ------------------------------------------------------------
static esp_err_t h_calib(httpd_req_t *req)
{
    char cuerpo[200];
    if (leer_cuerpo(req, cuerpo, sizeof(cuerpo)) < 0) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    char v[24];

    if (campo(cuerpo, "cero",    v, sizeof(v))) calibracion_set_cero(atol(v));
    if (campo(cuerpo, "k",       v, sizeof(v))) calibracion_set_k(atof(v));
    if (campo(cuerpo, "umbral",  v, sizeof(v))) calibracion_set_umbral(atol(v));
    if (campo(cuerpo, "periodo", v, sizeof(v))) calibracion_set_periodo(atol(v));
    if (campo(cuerpo, "trisk",   v, sizeof(v))) calibracion_set_temp_riesgo(atof(v));

    ESP_LOGI(TAG, "calibracion actualizada desde la web");

    // 303 = "mira en otro sitio": vuelve a la pagina principal
    httpd_resp_set_status(req, "303 See Other");
    httpd_resp_set_hdr(req, "Location", "/");
    return httpd_resp_sendstr(req, "");
}

// ------------------------------------------------------------
//  Arranque
// ------------------------------------------------------------
esp_err_t servidor_web_iniciar(void)
{
    if (s_srv != NULL) return ESP_OK;

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size      = 6144;
    cfg.lru_purge_enable = true;

    esp_err_t err = httpd_start(&s_srv, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "no se pudo arrancar el servidor: %s",
                 esp_err_to_name(err));
        return err;
    }

    httpd_uri_t u_raiz  = { .uri = "/",       .method = HTTP_GET,
                            .handler = h_raiz  };
    httpd_uri_t u_wifi  = { .uri = "/wifi",   .method = HTTP_POST,
                            .handler = h_wifi  };
    httpd_uri_t u_calib = { .uri = "/calib",  .method = HTTP_POST,
                            .handler = h_calib };

    httpd_register_uri_handler(s_srv, &u_raiz);
    httpd_register_uri_handler(s_srv, &u_wifi);
    httpd_register_uri_handler(s_srv, &u_calib);

    char ip[16];
    red_ip_texto(ip, sizeof(ip));
    ESP_LOGI(TAG, "servidor web en http://%s", ip);

    return ESP_OK;
}

esp_err_t servidor_web_parar(void)
{
    if (s_srv == NULL) return ESP_OK;
    esp_err_t err = httpd_stop(s_srv);
    s_srv = NULL;
    return err;
}