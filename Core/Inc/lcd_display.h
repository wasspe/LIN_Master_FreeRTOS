#ifndef LCD_DISPLAY_H
#define LCD_DISPLAY_H

#include <stdint.h>
#include "cmsis_os.h"
#include "i2c.h"

/* 7-bit I2C address of the PCF8574 backpack: 0x27 (PCF8574) or 0x3F (PCF8574A) */
#define LCD_ADDR 0x27

void lcd_init(void);
void lcd_clear(void);
void lcd_set_cursor(uint8_t row, uint8_t col);   // row 0..1, col 0..15
void lcd_print(const char *str);
void lcd_send_cmd(uint8_t cmd);
void lcd_send_data(uint8_t data);

#endif