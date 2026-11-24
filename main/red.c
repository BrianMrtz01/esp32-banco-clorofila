// ============================================================
//  red.c  -  Wi-Fi en modo cliente (STA) con AP de rescate
// ------------------------------------------------------------
//  Al arrancar intenta conectarse a la red guardada en NVS.
//  Si tras varios reintentos no lo consigue (o si no hay nada
//  guardado), el ESP32 crea SU PROPIA red Wi-Fi para que
//  puedas conectarte con el movil y configurarlo.
//
//  Esto es lo que te salva si el dia de la demo falla el Wi-Fi
//  de la universidad.
// ============================================================

#include <string.h>

#include "red.h"
#include "nvs.h"
#include "esp_wifi.h"
#include "esp_event.h"
#include "esp_netif.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/event_groups.h"

static const char *TAG = "red";

#define NS_RED          "red"
#define MAX_REINTENTOS  8
#define ESPERA_MS       20000

// Datos del AP de rescate. Apuntatelos, los necesitaras.
#define AP_SSID         "BancoClorofila"
#define AP_PASS         "clorofila2026"
#define AP_CANAL        1
#define AP_MAX_CLIENTES 4

#define BIT_CONECTADO   BIT0
#define BIT_FALLO       BIT1

static EventGroupHandle_t s_eventos;
static red_estado_t       s_estado        = RED_DESCONECTADA;
static int                s_reintentos    = 0;
static bool               s_ya_conectado  = false;
static char               s_ip[16]        = "0.0.0.0";
static esp_netif_t       *s_netif_sta     = NULL;
static esp_netif_t       *s_netif_ap      = NULL;

// ------------------------------------------------------------
//  Credenciales en NVS
// ------------------------------------------------------------
void red_leer_credenciales(char *ssid, size_t ls, char *pass, size_t lp)
{
    if (ssid && ls) ssid[0] = '\0';
    if (pass && lp) pass[0] = '\0';

    nvs_handle_t h;
    if (nvs_open(NS_RED, NVS_READONLY, &h) != ESP_OK) return;

    if (ssid) nvs_get_str(h, "ssid", ssid, &ls);
    if (pass) nvs_get_str(h, "pass", pass, &lp);
    nvs_close(h);
}

esp_err_t red_guardar_credenciales(const char *ssid, const char *pass)
{
    nvs_handle_t h;
    esp_err_t err = nvs_open(NS_RED, NVS_READWRITE, &h);
    if (err != ESP_OK) return err;

    err = nvs_set_str(h, "ssid", ssid ? ssid : "");
    if (err == ESP_OK) err = nvs_set_str(h, "pass", pass ? pass : "");
    if (err == ESP_OK) err = nvs_commit(h);
    nvs_close(h);

    if (err == ESP_OK) ESP_LOGI(TAG, "credenciales guardadas para '%s'", ssid);
    return err;
}

// ------------------------------------------------------------
//  Manejador de eventos de Wi-Fi e IP
// ------------------------------------------------------------
static void manejador(void *arg, esp_event_base_t base,
                      int32_t id, void *data)
{
    if (base == WIFI_EVENT && id == WIFI_EVENT_STA_START) {
        s_estado = RED_CONECTANDO;
        esp_wifi_connect();
    }
    else if (base == WIFI_EVENT && id == WIFI_EVENT_STA_DISCONNECTED) {
        s_estado = RED_CONECTANDO;

        // Si ya habiamos conectado alguna vez, reintentamos
        // para siempre: se habra caido el router un momento.
        if (s_ya_conectado) {
            ESP_LOGW(TAG, "conexion perdida, reintentando");
            esp_wifi_connect();
            return;
        }

        if (s_reintentos < MAX_REINTENTOS) {
            s_reintentos++;
            ESP_LOGW(TAG, "intento %d de %d", s_reintentos, MAX_REINTENTOS);
            esp_wifi_connect();
        } else {
            xEventGroupSetBits(s_eventos, BIT_FALLO);
        }
    }
    else if (base == IP_EVENT && id == IP_EVENT_STA_GOT_IP) {
        ip_event_got_ip_t *ev = (ip_event_got_ip_t *)data;
        snprintf(s_ip, sizeof(s_ip), IPSTR, IP2STR(&ev->ip_info.ip));

        s_reintentos   = 0;
        s_ya_conectado = true;
        s_estado       = RED_STA_CONECTADA;

        ESP_LOGI(TAG, "conectado. IP = %s", s_ip);
        xEventGroupSetBits(s_eventos, BIT_CONECTADO);
    }
    else if (base == WIFI_EVENT && id == WIFI_EVENT_AP_STACONNECTED) {
        ESP_LOGI(TAG, "alguien se ha conectado al AP de rescate");
    }
}

// ------------------------------------------------------------
//  AP de rescate
// ------------------------------------------------------------
static void arrancar_ap_rescate(void)
{
    esp_wifi_stop();

    if (s_netif_ap == NULL) {
        s_netif_ap = esp_netif_create_default_wifi_ap();
    }

    wifi_config_t cfg = { 0 };
    strncpy((char *)cfg.ap.ssid, AP_SSID, sizeof(cfg.ap.ssid) - 1);
    cfg.ap.ssid_len       = strlen(AP_SSID);
    strncpy((char *)cfg.ap.password, AP_PASS, sizeof(cfg.ap.password) - 1);
    cfg.ap.channel        = AP_CANAL;
    cfg.ap.max_connection = AP_MAX_CLIENTES;
    cfg.ap.authmode       = WIFI_AUTH_WPA2_PSK;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_AP, &cfg));
    ESP_ERROR_CHECK(esp_wifi_start());

    strncpy(s_ip, "192.168.4.1", sizeof(s_ip) - 1);
    s_estado = RED_AP_RESCATE;

    ESP_LOGW(TAG, "===========================================");
    ESP_LOGW(TAG, " AP DE RESCATE ACTIVO");
    ESP_LOGW(TAG, "   red:  %s", AP_SSID);
    ESP_LOGW(TAG, "   pass: %s", AP_PASS);
    ESP_LOGW(TAG, "   web:  http://192.168.4.1");
    ESP_LOGW(TAG, "===========================================");
}

// ------------------------------------------------------------
//  Arranque
// ------------------------------------------------------------
esp_err_t red_init(void)
{
    s_eventos = xEventGroupCreate();
    if (s_eventos == NULL) return ESP_ERR_NO_MEM;

    ESP_ERROR_CHECK(esp_netif_init());
    ESP_ERROR_CHECK(esp_event_loop_create_default());
    s_netif_sta = esp_netif_create_default_wifi_sta();

    wifi_init_config_t ini = WIFI_INIT_CONFIG_DEFAULT();
    ESP_ERROR_CHECK(esp_wifi_init(&ini));

    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        WIFI_EVENT, ESP_EVENT_ANY_ID, &manejador, NULL, NULL));
    ESP_ERROR_CHECK(esp_event_handler_instance_register(
        IP_EVENT, IP_EVENT_STA_GOT_IP, &manejador, NULL, NULL));

    char ssid[33] = { 0 };
    char pass[65] = { 0 };
    red_leer_credenciales(ssid, sizeof(ssid), pass, sizeof(pass));

    if (ssid[0] == '\0') {
        ESP_LOGW(TAG, "no hay red guardada, voy directo al AP de rescate");
        ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_AP));
        arrancar_ap_rescate();
        return ESP_OK;
    }

    wifi_config_t cfg = { 0 };
    strncpy((char *)cfg.sta.ssid,     ssid, sizeof(cfg.sta.ssid) - 1);
    strncpy((char *)cfg.sta.password, pass, sizeof(cfg.sta.password) - 1);

    // Con MAX_MODEM la radio solo se despierta cada listen_interval
    // balizas (3 x ~102 ms), en vez de en cada una
    cfg.sta.listen_interval = 3;

    ESP_ERROR_CHECK(esp_wifi_set_mode(WIFI_MODE_STA));
    ESP_ERROR_CHECK(esp_wifi_set_config(WIFI_IF_STA, &cfg));
    ESP_ERROR_CHECK(esp_wifi_start());

    // MODEM SLEEP: la radio se apaga entre balizas del router.
    // Baja mucho el consumo y MANTIENE la conexion viva, al
    // contrario que Light Sleep o Deep Sleep, que la romperian
    // y obligarian a reconectar en cada ciclo.
    // MIN_MODEM es lo que ESP-IDF ya hace por defecto; MAX_MODEM
    // duerme mas a cambio de unos cientos de ms de latencia al
    // recibir atributos, que aqui no importan.
    ESP_ERROR_CHECK(esp_wifi_set_ps(WIFI_PS_MAX_MODEM));

    ESP_LOGI(TAG, "conectando a '%s'...", ssid);

    EventBits_t bits = xEventGroupWaitBits(
        s_eventos,
        BIT_CONECTADO | BIT_FALLO,
        pdFALSE, pdFALSE,
        pdMS_TO_TICKS(ESPERA_MS));

    if (bits & BIT_CONECTADO) {
        return ESP_OK;
    }

    ESP_LOGE(TAG, "no se pudo conectar a '%s'", ssid);
    arrancar_ap_rescate();
    return ESP_OK;
}

red_estado_t red_estado(void)
{
    return s_estado;
}

const char *red_estado_texto(void)
{
    switch (s_estado) {
        case RED_STA_CONECTADA: return "Conectado";
        case RED_AP_RESCATE:    return "AP rescate";
        case RED_CONECTANDO:    return "Conectando";
        default:                return "Sin red";
    }
}

void red_ip_texto(char *buf, size_t len)
{
    if (buf && len) strncpy(buf, s_ip, len - 1), buf[len - 1] = '\0';
}