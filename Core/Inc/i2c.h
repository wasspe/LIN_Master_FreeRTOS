#ifndef MY_I2C_H
#define MY_I2C_H

#include "stm32f4xx.h"
#include "cmsis_os.h"
#include "i2c.h"

#define I2C_TIMEOUT 10000

#define I2C_WRITE 0
#define I2C_READ  1

void I2C1_Init(void);
void I2C1_Start(uint8_t add, uint8_t direction);
void I2C1_Stop(void);
void I2C1_Write(uint8_t data);
void I2C1_WriteMultiple(uint8_t *data, uint16_t size);

#endif