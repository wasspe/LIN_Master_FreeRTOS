
#include "i2c.h"

#define I2C_TIMEOUT 10000

void I2C1_Init(void){
    //Enable Clocks
    RCC->APB1ENR |= (1 << 21);              //RCC APB1ENR I2C1EN
    RCC->AHB1ENR |= (1 << 1);               //GPIO B Enable

    //configure GPIO B PIN7->SDA and PIN6->SCL
    GPIOB->MODER &= ~(15 << 12);            // clear bit 12 to 15
    GPIOB->MODER |= (10 << 12);             // select alternate function

    GPIOB->OTYPER |= (3 << 6);              //set open-drain conf

    GPIOB->OSPEEDR &= ~(15 << 12);
    GPIOB->OSPEEDR |= (10 << 12);           //set HIGH speed

    GPIOB->PUPDR &= ~(15 << 12);
    GPIOB->PUPDR |= (5 << 12);              //set PULL-UP resistor

    GPIOB->AFR[0] &= ~(255 << 24);
    GPIOB->AFR[0] |= (1 << 26);
    GPIOB->AFR[0] |= (1 << 30);             //set AF4 I2C1 for PB7 and PB6


    //I2C configuration [check 24.3.3 I2C controller mode page 24.3.3]
    I2C1->CR1 &= ~(1 << 0);                 //Disable I2C before configuration
    I2C1->CR2 |= (45 & (0x3FUL << 0));      //Set APB1 clock frequency (45 MHz)
    I2C1->CCR = 225;                        //to generate a 100 kHz in Standard mode 
    /*
    CCR = PCLK1 / (2 × f_SCL)
    = 45 000 000 / (2 × 100 000)
    = 225*/
    I2C1->TRISE |= 46;                      //set max rise time
    /*
    TRISE = (max rise time / T_PCLK1) + 1
      = (1000 ns / 22.2 ns) + 1
      = 45 + 1 = 46
    */
    I2C1->CR1 |= (1 << 0);                  //Ensable I2C after configuration
}

void I2C1_Start(uint8_t address, uint8_t direction){
    while (I2C1->SR2 & (1 << 1)) {}     // wait for bus free
    I2C1->CR1 |=(1 << 8);                   //generate start condition
    while (!(I2C1->SR1 & (1 << 0))) {}      //wait until start bit is set

    I2C1->DR = (address << 1) | direction;  //send slave address and direction bit
    while (!(I2C1->SR1 & (1 << 1)));        // Wait until address flag is set
    (void)I2C1->SR2;                        // Read SR2 to clear the address flag
}

void I2C1_Stop(void) {
    I2C1->CR1 |= (1 << 9);              
    while (I2C1->CR1 & (1 << 9)) {}     // wait until STOP is really done
}

void I2C1_Write(uint8_t data) {
    while (!(I2C1->SR1 & (1 << 7)));        // Wait until data register is empty
    I2C1->DR = data;                        // Write data to the data register
    while (!(I2C1->SR1 & (1 << 2)));        // Wait until byte transfer is finished
}

void I2C1_WriteMultiple(uint8_t *data, uint16_t size) {
    for (uint16_t i = 0; i < size; i++) {
    I2C1_Write(data[i]);               // Write each byte in the array
    }
}