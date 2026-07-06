#include "lcd.h"
#include <stdio.h>

// ---------------------------------------------------------------------------
// Low-level I2C send (1 byte to PCF8574 expander)
// ---------------------------------------------------------------------------
void lcd_send(uint8_t data, LCD_Typedef *LCD)
{
    i2c_cmd_handle_t cmd = i2c_cmd_link_create();
    i2c_master_start(cmd);
    i2c_master_write_byte(cmd, (LCD->LCD_ADD << 1) | I2C_MASTER_WRITE, true);
    i2c_master_write_byte(cmd, data, true);
    i2c_master_stop(cmd);
    i2c_master_cmd_begin(LCD->I2C_MASTER_NUM, cmd, pdMS_TO_TICKS(100));
    i2c_cmd_link_delete(cmd);
}

// ---------------------------------------------------------------------------
// Send a DATA byte (RS=1) in 4-bit mode
// ---------------------------------------------------------------------------
void lcd_send_data(uint8_t data, LCD_Typedef *LCD)
{
    uint8_t high = data & 0xF0;
    uint8_t low  = (data << 4) & 0xF0;

    lcd_send(high | LCD_BACKLLIGHT | LCD_EN | LCD_RS, LCD);
    lcd_send(high | LCD_BACKLLIGHT | LCD_RS,           LCD);
    lcd_send(low  | LCD_BACKLLIGHT | LCD_EN | LCD_RS, LCD);
    lcd_send(low  | LCD_BACKLLIGHT | LCD_RS,           LCD);
}

// ---------------------------------------------------------------------------
// Send a COMMAND byte (RS=0) in 4-bit mode
// ---------------------------------------------------------------------------
void lcd_send_cmd(uint8_t cmd, LCD_Typedef *LCD)
{
    uint8_t high = cmd & 0xF0;
    uint8_t low  = (cmd << 4) & 0xF0;

    lcd_send(high | LCD_BACKLLIGHT | LCD_EN, LCD);
    lcd_send(high | LCD_BACKLLIGHT,           LCD);
    lcd_send(low  | LCD_BACKLLIGHT | LCD_EN, LCD);
    lcd_send(low  | LCD_BACKLLIGHT,           LCD);
    vTaskDelay(pdMS_TO_TICKS(2));
}

// ---------------------------------------------------------------------------
// Print a null-terminated string
// ---------------------------------------------------------------------------
void lcd_send_string(const char *str, LCD_Typedef *LCD)
{
    while (*str)
    {
        lcd_send_data((uint8_t)*str++, LCD);
    }
}

// ---------------------------------------------------------------------------
// Move cursor to (row, col) — row 0/1, col 0–15
// ---------------------------------------------------------------------------
void lcd_set_cursor(uint8_t row, uint8_t col, LCD_Typedef *LCD)
{
    // Row DDRAM base addresses: row0=0x00, row1=0x40
    static const uint8_t row_offsets[] = {0x00, 0x40, 0x14, 0x54};
    lcd_send_cmd(0x80 | (row_offsets[row & 0x03] + col), LCD);
}

// ---------------------------------------------------------------------------
// Clear display and return home
// ---------------------------------------------------------------------------
void lcd_clear(LCD_Typedef *LCD)
{
    lcd_send_cmd(0x01, LCD);
    vTaskDelay(pdMS_TO_TICKS(5));
}

// ---------------------------------------------------------------------------
// Initialise LCD in 4-bit mode
// ---------------------------------------------------------------------------
void lcd_init(LCD_Typedef *LCD)
{
    vTaskDelay(pdMS_TO_TICKS(50));

    // Switch to 4-bit mode (3 x 0x30 then 0x20)
    lcd_send(0x30 | LCD_BACKLLIGHT | LCD_EN, LCD);
    lcd_send(0x30 | LCD_BACKLLIGHT,          LCD);
    vTaskDelay(pdMS_TO_TICKS(5));

    lcd_send(0x30 | LCD_BACKLLIGHT | LCD_EN, LCD);
    lcd_send(0x30 | LCD_BACKLLIGHT,          LCD);
    vTaskDelay(pdMS_TO_TICKS(1));

    lcd_send(0x30 | LCD_BACKLLIGHT | LCD_EN, LCD);
    lcd_send(0x30 | LCD_BACKLLIGHT,          LCD);
    vTaskDelay(pdMS_TO_TICKS(1));

    lcd_send(0x20 | LCD_BACKLLIGHT | LCD_EN, LCD);
    lcd_send(0x20 | LCD_BACKLLIGHT,          LCD);
    vTaskDelay(pdMS_TO_TICKS(1));

    lcd_send_cmd(0x28, LCD); // Function set: 4-bit, 2 lines, 5x8 font
    lcd_send_cmd(0x08, LCD); // Display OFF
    lcd_send_cmd(0x01, LCD); // Clear display
    vTaskDelay(pdMS_TO_TICKS(5));
    lcd_send_cmd(0x06, LCD); // Entry mode: increment, no shift
    lcd_send_cmd(0x0C, LCD); // Display ON, cursor OFF
}

// ---------------------------------------------------------------------------
// Initialise I2C master bus
// ---------------------------------------------------------------------------
void i2c_master_init(LCD_Typedef *LCD,
                     int I2C_MASTER_SDA,
                     int I2C_MASTER_SCL,
                     i2c_port_t I2C_MASTER_NUM,
                     int I2C_MASTER_FREQ_HZ,
                     int LCD_ADD)
{
    LCD->I2C_MASTER_SDA    = I2C_MASTER_SDA;
    LCD->I2C_MASTER_SCL    = I2C_MASTER_SCL;
    LCD->I2C_MASTER_FREQ_HZ = I2C_MASTER_FREQ_HZ;
    LCD->I2C_MASTER_NUM    = I2C_MASTER_NUM;
    LCD->LCD_ADD           = LCD_ADD;

    i2c_config_t conf = {
        .mode             = I2C_MODE_MASTER,
        .sda_io_num       = LCD->I2C_MASTER_SDA,
        .scl_io_num       = LCD->I2C_MASTER_SCL,
        .sda_pullup_en    = GPIO_PULLUP_ENABLE,
        .scl_pullup_en    = GPIO_PULLUP_ENABLE,
        .master.clk_speed = LCD->I2C_MASTER_FREQ_HZ,
    };
    i2c_param_config(LCD->I2C_MASTER_NUM, &conf);
    i2c_driver_install(LCD->I2C_MASTER_NUM, conf.mode, 0, 0, 0);
}
