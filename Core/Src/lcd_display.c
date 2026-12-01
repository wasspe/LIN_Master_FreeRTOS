#include "lcd_display.h"
#include "i2c.h"

/* PCF8574 backpack pin mapping (most common):
   P0 = RS, P1 = RW, P2 = E, P3 = Backlight, P4..P7 = D4..D7 */
#define LCD_RS  0x01
#define LCD_RW  0x02
#define LCD_EN  0x04
#define LCD_BL  0x08

/* Simple blocking delay using SysTick (needs SystemCoreClock to be correct) */
static void delay_ms(uint32_t ms)
{
    SysTick->LOAD = (SystemCoreClock / 1000U) - 1U;
    SysTick->VAL  = 0;
    SysTick->CTRL = SysTick_CTRL_CLKSOURCE_Msk | SysTick_CTRL_ENABLE_Msk;
    while (ms--) {
        while (!(SysTick->CTRL & SysTick_CTRL_COUNTFLAG_Msk)) {}
    }
    SysTick->CTRL = 0;
}

/* Send ONE nibble (in the upper 4 bits) with an E pulse */
static void lcd_write_nibble(uint8_t nibble, uint8_t rs)
{
    uint8_t d = (nibble & 0xF0) | LCD_BL | (rs ? LCD_RS : 0);
    uint8_t buf[2] = { (uint8_t)(d | LCD_EN), d };     // E high, then E low

    I2C1_Start(LCD_ADDR, I2C_WRITE);
    I2C1_WriteMultiple(buf, 2);
    I2C1_Stop();
}

/* Send a full byte as two nibbles (4-bit mode) */
static void lcd_send(uint8_t byte, uint8_t rs)
{
    lcd_write_nibble(byte & 0xF0, rs);
    lcd_write_nibble((uint8_t)(byte << 4), rs);
}

void lcd_send_cmd(uint8_t cmd)
{
    lcd_send(cmd, 0);
    if (cmd == 0x01 || cmd == 0x02) delay_ms(2);       // clear / home are slow
}

void lcd_send_data(uint8_t data)
{
    lcd_send(data, 1);
}

void lcd_init(void)
{
    delay_ms(50);                       // wait for LCD power-up

    /* Reset sequence to force 4-bit mode */
    lcd_write_nibble(0x30, 0); delay_ms(5);
    lcd_write_nibble(0x30, 0); delay_ms(1);
    lcd_write_nibble(0x30, 0); delay_ms(1);
    lcd_write_nibble(0x20, 0); delay_ms(1);   // 4-bit mode

    lcd_send_cmd(0x28);                 // 4-bit, 2 lines, 5x8 font
    lcd_send_cmd(0x08);                 // display off
    lcd_send_cmd(0x01);                 // clear display
    lcd_send_cmd(0x06);                 // entry mode: cursor moves right
    lcd_send_cmd(0x0C);                 // display on, cursor off
}

void lcd_clear(void)
{
    lcd_send_cmd(0x01);
}

void lcd_set_cursor(uint8_t row, uint8_t col)
{
    uint8_t addr = (row == 0 ? 0x00 : 0x40) + col;
    lcd_send_cmd(0x80 | addr);
}

void lcd_print(const char *str)
{
    while (*str) {
        lcd_send_data((uint8_t)*str++);
    }
}