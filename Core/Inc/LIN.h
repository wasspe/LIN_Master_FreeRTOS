#include "stm32f4xx.h"
#include "main.h"

uint8_t pid_Calc (uint8_t ID);
uint8_t checksum_Calc (uint8_t PID, uint8_t *data, int size);