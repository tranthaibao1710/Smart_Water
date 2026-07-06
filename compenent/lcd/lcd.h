#ifndef LCD_H
#define LCD_H

#include "driver/i2c.h"
#include "freertos/FreeRTOS.h"
#include "freertos/task.h"
#include <stdint.h>

// --- Backlight & control bits (PCF8574 pin mapping) ---
#define LCD_BACKLLIGHT  0x08  // P3
#define LCD_EN          0x04  // P2
#define LCD_RW          0x02  // P1
#define LCD_RS          0x01  // P0

typedef struct
{
    int          I2C_MASTER_SDA;
    int          I2C_MASTER_SCL;
    int          I2C_MASTER_FREQ_HZ;
    i2c_port_t   I2C_MASTER_NUM;
    int          LCD_ADD;
} LCD_Typedef;

// --- Initialisation ---
void i2c_master_init(LCD_Typedef *LCD,
                     int I2C_MASTER_SDA,
                     int I2C_MASTER_SCL,
                     i2c_port_t I2C_MASTER_NUM,
                     int I2C_MASTER_FREQ_HZ,
                     int LCD_ADD);
void lcd_init(LCD_Typedef *LCD);

// --- Primitives ---
void lcd_send(uint8_t data, LCD_Typedef *LCD);
void lcd_send_cmd(uint8_t cmd, LCD_Typedef *LCD);
void lcd_send_data(uint8_t data, LCD_Typedef *LCD);

// --- High-level helpers ---
void lcd_send_string(const char *str, LCD_Typedef *LCD);
void lcd_set_cursor(uint8_t row, uint8_t col, LCD_Typedef *LCD);
void lcd_clear(LCD_Typedef *LCD);

#endif // LCD_H
