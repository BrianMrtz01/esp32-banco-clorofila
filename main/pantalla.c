// ============================================================
//  pantalla.c  -  Digilent Pmod OLED (SSD1306, 128x32, SPI)
// ------------------------------------------------------------
//  Trabajamos sobre un buffer en RAM de 512 bytes (128x32/8)
//  y lo volcamos entero cada vez. Es lo mas simple y para
//  refrescar cada medio segundo sobra.
//
//  La pantalla se organiza en 4 "paginas" de 8 pixeles de
//  alto. La fuente es de 5x7, asi que cada caracter ocupa
//  6 columnas (5 de dibujo + 1 de separacion) y entran 21
//  caracteres por linea.
// ============================================================

#include <string.h>
#include <stdio.h>

#include "pantalla.h"
#include "driver/spi_master.h"
#include "driver/gpio.h"
#include "esp_rom_sys.h"
#include "esp_log.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"

static const char *TAG = "pantalla";

// ============================================================
//  PINES  -  cambiar aqui cuando esten decididos
// ============================================================
#define PIN_MOSI     GPIO_NUM_23   // ASIGNAR_PIN  (SDIN, pin 2 del Pmod)
#define PIN_SCLK     GPIO_NUM_18   // ASIGNAR_PIN  (SCLK, pin 4)
#define PIN_CS       GPIO_NUM_5    // ASIGNAR_PIN  (CS,   pin 1)
#define PIN_DC       GPIO_NUM_17   // ASIGNAR_PIN  (D/C,  pin 7)
#define PIN_RES      GPIO_NUM_16   // ASIGNAR_PIN  (RES,  pin 8)
#define PIN_VBATC    GPIO_NUM_27   // ASIGNAR_PIN  (VBATC, pin 9)
#define PIN_VDDC     GPIO_NUM_14   // ASIGNAR_PIN  (VDDC,  pin 10)

// VBATC y VDDC son control de alimentacion y son ACTIVOS A
// NIVEL BAJO: poner un 0 enciende, poner un 1 apaga.
// Si la pantalla no se enciende, prueba a invertirlos.

#define ANCHO        128
#define PAGINAS      4
#define TAM_BUFFER   (ANCHO * PAGINAS)   // 512 bytes
#define ANCHO_CHAR   6                   // 5 de fuente + 1 de hueco
#define MAX_CHARS    (ANCHO / ANCHO_CHAR)

static spi_device_handle_t s_spi;
static uint8_t             s_fb[TAM_BUFFER];

// ============================================================
//  Fuente 5x7, de ASCII 32 (espacio) a 90 ('Z')
//  Cada byte es una columna; el bit 0 es el pixel de arriba.
//  Las minusculas se convierten a mayusculas al imprimir.
// ============================================================
static const uint8_t FUENTE[][5] = {
    {0x00,0x00,0x00,0x00,0x00}, // 32 espacio
    {0x00,0x00,0x5F,0x00,0x00}, // !
    {0x00,0x07,0x00,0x07,0x00}, // "
    {0x14,0x7F,0x14,0x7F,0x14}, // #
    {0x24,0x2A,0x7F,0x2A,0x12}, // $
    {0x23,0x13,0x08,0x64,0x62}, // %
    {0x36,0x49,0x55,0x22,0x50}, // &
    {0x00,0x05,0x03,0x00,0x00}, // '
    {0x00,0x1C,0x22,0x41,0x00}, // (
    {0x00,0x41,0x22,0x1C,0x00}, // )
    {0x14,0x08,0x3E,0x08,0x14}, // *
    {0x08,0x08,0x3E,0x08,0x08}, // +
    {0x00,0x50,0x30,0x00,0x00}, // ,
    {0x08,0x08,0x08,0x08,0x08}, // -
    {0x00,0x60,0x60,0x00,0x00}, // .
    {0x20,0x10,0x08,0x04,0x02}, // /
    {0x3E,0x51,0x49,0x45,0x3E}, // 0
    {0x00,0x42,0x7F,0x40,0x00}, // 1
    {0x42,0x61,0x51,0x49,0x46}, // 2
    {0x21,0x41,0x45,0x4B,0x31}, // 3
    {0x18,0x14,0x12,0x7F,0x10}, // 4
    {0x27,0x45,0x45,0x45,0x39}, // 5
    {0x3C,0x4A,0x49,0x49,0x30}, // 6
    {0x01,0x71,0x09,0x05,0x03}, // 7
    {0x36,0x49,0x49,0x49,0x36}, // 8
    {0x06,0x49,0x49,0x29,0x1E}, // 9
    {0x00,0x36,0x36,0x00,0x00}, // :
    {0x00,0x56,0x36,0x00,0x00}, // ;
    {0x08,0x14,0x22,0x41,0x00}, // <
    {0x14,0x14,0x14,0x14,0x14}, // =
    {0x00,0x41,0x22,0x14,0x08}, // >
    {0x02,0x01,0x51,0x09,0x06}, // ?
    {0x32,0x49,0x79,0x41,0x3E}, // @
    {0x7E,0x11,0x11,0x11,0x7E}, // A
    {0x7F,0x49,0x49,0x49,0x36}, // B
    {0x3E,0x41,0x41,0x41,0x22}, // C
    {0x7F,0x41,0x41,0x22,0x1C}, // D
    {0x7F,0x49,0x49,0x49,0x41}, // E
    {0x7F,0x09,0x09,0x09,0x01}, // F
    {0x3E,0x41,0x49,0x49,0x7A}, // G
    {0x7F,0x08,0x08,0x08,0x7F}, // H
    {0x00,0x41,0x7F,0x41,0x00}, // I
    {0x20,0x40,0x41,0x3F,0x01}, // J
    {0x7F,0x08,0x14,0x22,0x41}, // K
    {0x7F,0x40,0x40,0x40,0x40}, // L
    {0x7F,0x02,0x0C,0x02,0x7F}, // M
    {0x7F,0x04,0x08,0x10,0x7F}, // N
    {0x3E,0x41,0x41,0x41,0x3E}, // O
    {0x7F,0x09,0x09,0x09,0x06}, // P
    {0x3E,0x41,0x51,0x21,0x5E}, // Q
    {0x7F,0x09,0x19,0x29,0x46}, // R
    {0x46,0x49,0x49,0x49,0x31}, // S
    {0x01,0x01,0x7F,0x01,0x01}, // T
    {0x3F,0x40,0x40,0x40,0x3F}, // U
    {0x1F,0x20,0x40,0x20,0x1F}, // V
    {0x3F,0x40,0x38,0x40,0x3F}, // W
    {0x63,0x14,0x08,0x14,0x63}, // X
    {0x07,0x08,0x70,0x08,0x07}, // Y
    {0x61,0x51,0x49,0x45,0x43}, // Z
};

#define CHAR_MIN 32
#define CHAR_MAX 90

// ============================================================
//  Envio por SPI
// ============================================================
static void enviar(const uint8_t *datos, size_t n, bool es_comando)
{
    gpio_set_level(PIN_DC, es_comando ? 0 : 1);

    spi_transaction_t t = {
        .length    = n * 8,
        .tx_buffer = datos,
    };
    spi_device_polling_transmit(s_spi, &t);
}

static void comando(uint8_t c)
{
    enviar(&c, 1, true);
}

static void comando2(uint8_t c, uint8_t arg)
{
    uint8_t b[2] = { c, arg };
    enviar(b, 2, true);
}

// ============================================================
//  Dibujo en el buffer
// ============================================================
void pantalla_limpiar(void)
{
    memset(s_fb, 0, TAM_BUFFER);
}

void pantalla_texto(int fila, const char *txt)
{
    if (fila < 0 || fila >= PAGINAS || txt == NULL) return;

    int col = 0;
    uint8_t *p = &s_fb[fila * ANCHO];

    while (*txt && col < MAX_CHARS) {
        char c = *txt++;

        // minuscula -> mayuscula
        if (c >= 'a' && c <= 'z') c -= 32;
        if (c < CHAR_MIN || c > CHAR_MAX) c = ' ';

        const uint8_t *g = FUENTE[c - CHAR_MIN];
        int x = col * ANCHO_CHAR;

        for (int i = 0; i < 5; i++) p[x + i] = g[i];
        p[x + 5] = 0x00;   // hueco entre caracteres

        col++;
    }

    // el resto de la fila, en blanco
    for (int x = col * ANCHO_CHAR; x < ANCHO; x++) p[x] = 0x00;
}

void pantalla_mostrar(void)
{
    comando2(0x21, 0);              // rango de columnas: 0..127
    comando(ANCHO - 1);
    comando2(0x22, 0);              // rango de paginas: 0..3
    comando(PAGINAS - 1);

    enviar(s_fb, TAM_BUFFER, false);
}

// ============================================================
//  Arranque
// ============================================================
esp_err_t pantalla_init(void)
{
    // --- pines de control ---
    gpio_config_t io = {
        .pin_bit_mask = (1ULL << PIN_DC) | (1ULL << PIN_RES) |
                        (1ULL << PIN_VBATC) | (1ULL << PIN_VDDC),
        .mode = GPIO_MODE_OUTPUT,
    };
    ESP_ERROR_CHECK(gpio_config(&io));

    gpio_set_level(PIN_VDDC,  1);   // alimentacion apagada
    gpio_set_level(PIN_VBATC, 1);
    gpio_set_level(PIN_RES,   1);

    // --- bus SPI ---
    spi_bus_config_t bus = {
        .mosi_io_num     = PIN_MOSI,
        .miso_io_num     = -1,      // la pantalla no devuelve nada
        .sclk_io_num     = PIN_SCLK,
        .quadwp_io_num   = -1,
        .quadhd_io_num   = -1,
        .max_transfer_sz = TAM_BUFFER + 8,
    };
    ESP_ERROR_CHECK(spi_bus_initialize(SPI3_HOST, &bus, SPI_DMA_CH_AUTO));

    spi_device_interface_config_t dev = {
        .clock_speed_hz = 8 * 1000 * 1000,   // 8 MHz; aguanta hasta 10
        .mode           = 0,
        .spics_io_num   = PIN_CS,
        .queue_size     = 1,
    };
    ESP_ERROR_CHECK(spi_bus_add_device(SPI3_HOST, &dev, &s_spi));

    // --- secuencia de encendido ---
    // El fabricante la exige en este orden. Saltarsela puede
    // dejar la pantalla en blanco o dañarla a la larga.
    gpio_set_level(PIN_VDDC, 0);            // 1) alimentar VDD
    vTaskDelay(pdMS_TO_TICKS(20));

    comando(0xAE);                          // 2) pantalla apagada

    gpio_set_level(PIN_RES, 0);             // 3) reset del controlador
    esp_rom_delay_us(50);
    gpio_set_level(PIN_RES, 1);
    vTaskDelay(pdMS_TO_TICKS(10));

    comando2(0x8D, 0x14);                   // 4) bomba de carga ON
    comando2(0xD9, 0xF1);                   //    tiempos de precarga

    gpio_set_level(PIN_VBATC, 0);           // 5) alimentar VBAT
    vTaskDelay(pdMS_TO_TICKS(100));         //    los 100 ms son obligatorios

    // --- configuracion del panel 128x32 ---
    comando2(0xD5, 0x80);   // frecuencia de reloj
    comando2(0xA8, 0x1F);   // multiplexado: 31 = 32 filas
    comando2(0xD3, 0x00);   // sin desplazamiento vertical
    comando(0x40);          // primera linea = 0
    comando2(0x20, 0x00);   // direccionamiento horizontal
    comando(0xA1);          // invertir columnas
    comando(0xC8);          // invertir filas
    comando2(0xDA, 0x02);   // config de pines COM para 128x32
    comando2(0x81, 0x8F);   // contraste
    comando2(0xDB, 0x40);   // nivel VCOMH
    comando(0xA4);          // mostrar el contenido de la RAM
    comando(0xA6);          // sin invertir el video

    pantalla_limpiar();
    pantalla_mostrar();

    comando(0xAF);          // pantalla encendida

    ESP_LOGI(TAG, "OLED lista");
    return ESP_OK;
}

// ============================================================
//  Pantalla de estado
// ============================================================
void pantalla_estado(float indice,
                     float temperatura_c, bool temp_valida,
                     int32_t turbidez,
                     bool alarma,
                     const char *estado_red)
{
    char linea[MAX_CHARS + 1];

    snprintf(linea, sizeof(linea), "INDICE %.3f", indice);
    pantalla_texto(0, linea);

    if (temp_valida) {
        snprintf(linea, sizeof(linea), "TEMP   %.1f C", temperatura_c);
    } else {
        snprintf(linea, sizeof(linea), "TEMP   --");
    }
    pantalla_texto(1, linea);

    snprintf(linea, sizeof(linea), "TURB   %ld", (long)turbidez);
    pantalla_texto(2, linea);

    if (alarma) {
        pantalla_texto(3, "*** ALARMA ***");
    } else {
        snprintf(linea, sizeof(linea), "OK  %s",
                 estado_red ? estado_red : "");
        pantalla_texto(3, linea);
    }

    pantalla_mostrar();
}