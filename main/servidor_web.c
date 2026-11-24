// ============================================================
//  servidor_web.c  -  pagina de configuracion
// ------------------------------------------------------------
//  Sirve una pagina HTML con:
//    - el estado de la red y la lectura actual
//    - dos botones de calibracion asistida
//    - el formulario del Wi-Fi
//    - el formulario de calibracion manual
//
//  Permite calibrar el banco SIN recompilar ni conectar el
//  cable. En la demo, el tribunal puede ver como se recalibra
//  desde el movil.
// ============================================================

#include <string.h>
#include <stdlib.h>

#include "servidor_web.h"
#include "calibracion.h"
#include "sensores.h"
#include "red.h"
#include "telemetria.h"
#include "esp_http_server.h"
#include "esp_log.h"
#include "esp_system.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "web";

static httpd_handle_t s_srv = NULL;

// La pagina se monta en un buffer static (no local) porque la
// pila de la tarea del servidor es pequena y 4 KB no caben.
static char s_html[4096];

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

    muestra_t ult;
    sensores_ultima(&ult);

    // La contrasena no se lee: no se devuelve nunca en la pagina
    char ssid[33] = { 0 };
    red_leer_credenciales(ssid, sizeof(ssid), NULL, 0);

    char host[96];
    telemetria_leer_config(host, sizeof(host), NULL, 0);

    char ip[16];
    red_ip_texto(ip, sizeof(ip));

    int n = snprintf(s_html, sizeof(s_html),
        "<!DOCTYPE html><html><head><meta charset='utf-8'>"
        "<meta name='viewport' content='width=device-width,initial-scale=1'>"
        "<title>Banco de clorofila</title><style>"
        "body{font-family:sans-serif;max-width:480px;margin:16px auto;padding:0 12px}"
        "h2{font-size:17px;margin:22px 0 8px}"
        "label{display:block;margin:10px 0 3px;font-size:14px}"
        "input{width:100%%;padding:7px;box-sizing:border-box;font-size:15px}"
        "button{width:100%%;padding:11px;margin-top:10px;font-size:15px;"
        "background:#1d9e75;color:#fff;border:0;border-radius:6px}"
        ".e{background:#eee;padding:9px;border-radius:6px;font-size:14px;margin-top:8px}"
        "</style></head><body>"
        "<h1 style='font-size:20px'>Banco de clorofila</h1>"

        "<div class='e'>Estado: <b>%s</b><br>IP: %s</div>"

        "<div class='e'>Lectura actual<br>"
        "Rojo: %ld &nbsp; Verde: %ld &nbsp; Turbidez: %ld (%.3f)<br>"
        "Indice bruto: <b>%.4f</b></div>"

        "<h2>Calibracion asistida</h2>"
        "<form method='POST' action='/cero'>"
        "<button>1. Fijar cero (Muestra A: agua destilada)</button></form>"
        "<form method='POST' action='/calibrark'>"
        "<button>2. Calibrar k (Muestra B: con sedimento)</button></form>"

        "<h2>Wi-Fi</h2><form method='POST' action='/wifi'>"
        "<label>Red (SSID)</label><input name='ssid' value='%s'>"
        "<label>Contrasena</label><input name='pass' type='password' "
        "placeholder='vacia = la misma de antes'>"
        "<button>Guardar y reiniciar</button></form>"

        "<h2>ThingsBoard</h2><form method='POST' action='/tb'>"
        "<label>Servidor MQTT</label><input name='host' value='%s'>"
        "<label>Token del dispositivo</label><input name='token' type='password' "
        "placeholder='vacio = el mismo de antes'>"
        "<button>Guardar y reiniciar</button></form>"

        "<h2>Calibracion manual</h2><form method='POST' action='/calib'>"
        "<label>Cero base</label><input name='cero' value='%.4f'>"
        "<label>Turbidez del agua limpia (ADC)</label><input name='tref' value='%.0f'>"
        "<label>Factor k</label><input name='k' value='%.4f'>"
        "<label>Umbral de alarma (0 a 1)</label><input name='umbral' value='%.3f'>"
        "<label>Periodo de muestreo (ms)</label><input name='periodo' value='%ld'>"
        "<label>Temperatura de riesgo (C)</label><input name='trisk' value='%.1f'>"
        "<button>Guardar calibracion</button></form>"

        "</body></html>",
        red_estado_texto(), ip,
        (long)ult.rojo, (long)ult.verde, (long)ult.turbidez,
        sensores_turbidez_norm(&ult, cal.turb_ref),
        sensores_indice_bruto(&ult),
        ssid,
        host,
        cal.cero_base, cal.turb_ref, cal.k, cal.umbral_alarma,
        (long)cal.periodo_ms, cal.temp_riesgo);

    if (n >= (int)sizeof(s_html)) {
        ESP_LOGW(TAG, "la pagina no cabe en el buffer (%d bytes)", n);
    }

    httpd_resp_set_type(req, "text/html");
    return httpd_resp_sendstr(req, s_html);
}

// ------------------------------------------------------------
//  Utilidades para los POST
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

static bool campo(const char *cuerpo, const char *clave,
                  char *out, size_t len)
{
    if (httpd_query_key_value(cuerpo, clave, out, len) != ESP_OK) return false;
    url_decode(out);
    return true;
}

static void volver_a_inicio(httpd_req_t *req)
{
    // 303 = "mira en otro sitio": devuelve a la pagina principal
    httpd_resp_set_status(req, "303 See Other");
    httpd_resp_set_hdr(req, "Location", "/");
    httpd_resp_sendstr(req, "");
}

// ------------------------------------------------------------
//  POST /cero   ->  fija el cero con la lectura actual
//  Se pulsa con la Muestra A (agua destilada) dentro.
//  Guarda tambien la turbidez del agua limpia, que es la
//  referencia para normalizar la turbidez.
// ------------------------------------------------------------
static esp_err_t h_cero(httpd_req_t *req)
{
    muestra_t m;
    sensores_ultima(&m);

    float bruto = sensores_indice_bruto(&m);
    calibracion_set_cero(bruto);
    calibracion_set_turb_ref((float)m.turbidez);

    ESP_LOGI(TAG, "cero fijado en %.4f, turbidez del agua limpia %ld",
             bruto, (long)m.turbidez);

    volver_a_inicio(req);
    return ESP_OK;
}

// ------------------------------------------------------------
//  POST /calibrark  ->  calcula k con la lectura actual
//  Se pulsa con la Muestra B (sedimento, cero algas) dentro.
//
//  Queremos que el indice corregido de 0:
//      0 = bruto - cero - k * turbidez
//  Despejando:
//      k = (bruto - cero) / turbidez
// ------------------------------------------------------------
static esp_err_t h_calibrark(httpd_req_t *req)
{
    muestra_t m;
    sensores_ultima(&m);

    calib_t cal;
    calibracion_get(&cal);

    if (cal.turb_ref < 1.0f) {
        httpd_resp_set_type(req, "text/html");
        return httpd_resp_sendstr(req,
            "<meta charset='utf-8'><p>Primero fija el cero con la "
            "Muestra A (agua destilada). <a href='/'>Volver</a>");
    }

    float bruto = sensores_indice_bruto(&m);
    float turb  = sensores_turbidez_norm(&m, cal.turb_ref);

    if (turb < 0.05f) {
        // Sin turbidez apreciable estariamos dividiendo por
        // casi cero y saldria una k absurda.
        httpd_resp_set_type(req, "text/html");
        return httpd_resp_sendstr(req,
            "<meta charset='utf-8'><p>Turbidez demasiado baja para "
            "calibrar k. Usa la Muestra B (agua con sedimento). "
            "<a href='/'>Volver</a>");
    }

    float k = (bruto - cal.cero_base) / turb;
    calibracion_set_k(k);

    ESP_LOGI(TAG, "k calibrada: %.4f (bruto=%.4f turb=%.3f)", k, bruto, turb);

    volver_a_inicio(req);
    return ESP_OK;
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
            "<meta charset='utf-8'><p>El SSID no puede estar vacio. "
            "<a href='/'>Volver</a>");
    }

    // La pagina no muestra la contrasena guardada: si se deja
    // vacia y la red es la misma, se conserva la de antes
    if (pass[0] == '\0') {
        char ssid_ant[33] = { 0 };
        char pass_ant[65] = { 0 };
        red_leer_credenciales(ssid_ant, sizeof(ssid_ant), pass_ant, sizeof(pass_ant));
        if (strcmp(ssid, ssid_ant) == 0) {
            strcpy(pass, pass_ant);
        }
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
//  POST /tb  ->  servidor y token de ThingsBoard
// ------------------------------------------------------------
static esp_err_t h_tb(httpd_req_t *req)
{
    char cuerpo[256];
    if (leer_cuerpo(req, cuerpo, sizeof(cuerpo)) < 0) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    char host[96]  = { 0 };
    char token[48] = { 0 };
    campo(cuerpo, "host",  host,  sizeof(host));
    campo(cuerpo, "token", token, sizeof(token));

    // Un campo vacio no se toca
    telemetria_guardar_config(host[0]  ? host  : NULL,
                              token[0] ? token : NULL);
    ESP_LOGI(TAG, "nueva configuracion de ThingsBoard, reiniciando");

    httpd_resp_set_type(req, "text/html");
    httpd_resp_sendstr(req,
        "<meta charset='utf-8'><p>Guardado. Reiniciando para "
        "conectarse a ThingsBoard...");

    xTaskCreate(tarea_reinicio, "reinicio", 2048, NULL, 5, NULL);
    return ESP_OK;
}

// ------------------------------------------------------------
//  POST /calib  ->  calibracion manual
// ------------------------------------------------------------
static esp_err_t h_calib(httpd_req_t *req)
{
    char cuerpo[220];
    if (leer_cuerpo(req, cuerpo, sizeof(cuerpo)) < 0) {
        httpd_resp_send_500(req);
        return ESP_FAIL;
    }

    char v[24];

    if (campo(cuerpo, "cero",    v, sizeof(v))) calibracion_set_cero((float)atof(v));
    if (campo(cuerpo, "tref",    v, sizeof(v))) calibracion_set_turb_ref((float)atof(v));
    if (campo(cuerpo, "k",       v, sizeof(v))) calibracion_set_k((float)atof(v));
    if (campo(cuerpo, "umbral",  v, sizeof(v))) calibracion_set_umbral((float)atof(v));
    if (campo(cuerpo, "periodo", v, sizeof(v))) calibracion_set_periodo(atol(v));
    if (campo(cuerpo, "trisk",   v, sizeof(v))) calibracion_set_temp_riesgo((float)atof(v));

    ESP_LOGI(TAG, "calibracion actualizada desde la web");

    volver_a_inicio(req);
    return ESP_OK;
}

// ------------------------------------------------------------
//  Arranque
// ------------------------------------------------------------
esp_err_t servidor_web_iniciar(void)
{
    if (s_srv != NULL) return ESP_OK;

    httpd_config_t cfg = HTTPD_DEFAULT_CONFIG();
    cfg.stack_size       = 6144;
    cfg.lru_purge_enable = true;

    esp_err_t err = httpd_start(&s_srv, &cfg);
    if (err != ESP_OK) {
        ESP_LOGE(TAG, "no se pudo arrancar el servidor: %s",
                 esp_err_to_name(err));
        return err;
    }

    httpd_uri_t u_raiz  = { .uri = "/",          .method = HTTP_GET,
                            .handler = h_raiz      };
    httpd_uri_t u_cero  = { .uri = "/cero",      .method = HTTP_POST,
                            .handler = h_cero      };
    httpd_uri_t u_calk  = { .uri = "/calibrark", .method = HTTP_POST,
                            .handler = h_calibrark };
    httpd_uri_t u_wifi  = { .uri = "/wifi",      .method = HTTP_POST,
                            .handler = h_wifi      };
    httpd_uri_t u_calib = { .uri = "/calib",     .method = HTTP_POST,
                            .handler = h_calib     };
    httpd_uri_t u_tb    = { .uri = "/tb",        .method = HTTP_POST,
                            .handler = h_tb        };

    httpd_register_uri_handler(s_srv, &u_raiz);
    httpd_register_uri_handler(s_srv, &u_cero);
    httpd_register_uri_handler(s_srv, &u_calk);
    httpd_register_uri_handler(s_srv, &u_wifi);
    httpd_register_uri_handler(s_srv, &u_calib);
    httpd_register_uri_handler(s_srv, &u_tb);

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