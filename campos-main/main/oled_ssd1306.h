#pragma once

#include <stdbool.h>
#include <stdint.h>
#include "driver/i2c_master.h"
#include "esp_err.h"

#define OLED_WIDTH  128
#define OLED_HEIGHT 64

typedef struct {
    i2c_master_bus_handle_t bus;
    i2c_master_dev_handle_t dev;
    uint8_t address;
    uint8_t framebuffer[OLED_WIDTH * OLED_HEIGHT / 8];
} oled_t;

/**
 * @brief Escanea el bus I2C (0x08..0x77) e imprime en el monitor serial
 *        todas las direcciones que responden.
 *
 * @param bus           Handle del bus I2C maestro.
 * @param found_addr    Si no es NULL, guarda la primera direccion OLED valida
 *                      (0x3C o 0x3D) encontrada, o 0 si no se detecto ninguna.
 * @return Cantidad total de dispositivos I2C detectados.
 */
int oled_scan_i2c(i2c_master_bus_handle_t bus, uint8_t *found_addr);

/**
 * @brief Inicializa la pantalla OLED GME12864-42 (SSD1315 / SSD1306, 128x64).
 */
esp_err_t oled_init(oled_t *oled, i2c_master_bus_handle_t bus, uint8_t address);

/**
 * @brief Borra el buffer en memoria (no actualiza la pantalla hasta llamar oled_update).
 */
void oled_clear(oled_t *oled);

/**
 * @brief Enciende o apaga un pixel en el buffer.
 */
void oled_set_pixel(oled_t *oled, int x, int y, bool on);

/**
 * @brief Dibuja una linea horizontal de ancho w pixeles.
 */
void oled_draw_hline(oled_t *oled, int x, int y, int w);

/**
 * @brief Dibuja texto ASCII en tamano 1x (6x8 px por caracter, hasta 21 chars por linea).
 */
void oled_draw_str(oled_t *oled, int x, int y, const char *text);

/**
 * @brief Dibuja texto ASCII en tamano 2x (12x16 px por caracter, ideal para valores grandes).
 */
void oled_draw_str_2x(oled_t *oled, int x, int y, const char *text);

/**
 * @brief Envia el framebuffer completo a la OLED por I2C.
 */
esp_err_t oled_update(oled_t *oled);
