/* USER CODE BEGIN Header */
/**
  ******************************************************************************
  * @file           : main.c
  * @brief          : Main program body
  ******************************************************************************
  * @attention
  *
  * Copyright (c) 2026 STMicroelectronics.
  * All rights reserved.
  *
  * This software is licensed under terms that can be found in the LICENSE file
  * in the root directory of this software component.
  * If no LICENSE file comes with this software, it is provided AS-IS.
  *
  ******************************************************************************
  */
/* USER CODE END Header */
/* Includes ------------------------------------------------------------------*/
#include "main.h"
#include "cmsis_os.h"

/* Private includes ----------------------------------------------------------*/
/* USER CODE BEGIN Includes */
#include "LIN.h"
#include "lcd_display.h"
#include "i2c.h"
#include "stm32f4xx_hal_gpio.h"
/* USER CODE END Includes */

/* Private typedef -----------------------------------------------------------*/
/* USER CODE BEGIN PTD */

/* USER CODE END PTD */

/* Private define ------------------------------------------------------------*/
/* USER CODE BEGIN PD */
/* button events */
#define EVT_HIGH    0
#define EVT_LOW     1
#define EVT_STOP    2
/* rain events: EVT_RAIN + level  ->  3 = dry, 4 = light rain, 5 = heavy rain */
#define EVT_RAIN    3

/* motor states */
#define STATE_STOP  0
#define STATE_LOW   1
#define STATE_HIGH  2

/* rain sensor ADC thresholds (0..4095), the value DROPS when the plate gets wet.
   ON and OFF are different so the motor does not flicker near the limit */
#define RAIN_LOW_ON     2700 //Below 2700: go from STOP to LOW
#define RAIN_LOW_OFF    3100 //At 3100 or more: go from LOW back to STOP
#define RAIN_HIGH_ON    1200 //Below 1200: go to HIGH
#define RAIN_HIGH_OFF   1800

/* USER CODE END PD */

/* Private macro -------------------------------------------------------------*/
/* USER CODE BEGIN PM */

/* USER CODE END PM */

/* Private variables ---------------------------------------------------------*/
UART_HandleTypeDef huart1;

/* Definitions for RainTask */
osThreadId_t RainTaskHandle;
const osThreadAttr_t RainTask_attributes = {
  .name = "RainTask",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityBelowNormal,
};
/* Definitions for ButtonTask */
osThreadId_t ButtonTaskHandle;
const osThreadAttr_t ButtonTask_attributes = {
  .name = "ButtonTask",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityNormal,
};
/* Definitions for ControlTask */
osThreadId_t ControlTaskHandle;
const osThreadAttr_t ControlTask_attributes = {
  .name = "ControlTask",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityAboveNormal,
};
/* Definitions for LinTask */
osThreadId_t LinTaskHandle;
const osThreadAttr_t LinTask_attributes = {
  .name = "LinTask",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityHigh,
};
/* Definitions for LcdTask */
osThreadId_t LcdTaskHandle;
const osThreadAttr_t LcdTask_attributes = {
  .name = "LcdTask",
  .stack_size = 256 * 4,
  .priority = (osPriority_t) osPriorityLow,
};
/* Definitions for buttonQueue */
osMessageQueueId_t buttonQueueHandle;
const osMessageQueueAttr_t buttonQueue_attributes = {
  .name = "buttonQueue"
};
/* Definitions for linQueue */
osMessageQueueId_t linQueueHandle;
const osMessageQueueAttr_t linQueue_attributes = {
  .name = "linQueue"
};
/* Definitions for stateMutex */
osMutexId_t stateMutexHandle;
const osMutexAttr_t stateMutex_attributes = {
  .name = "stateMutex"
};
/* Definitions for displaySem */
osSemaphoreId_t displaySemHandle;
const osSemaphoreAttr_t displaySem_attributes = {
  .name = "displaySem"
};
/* USER CODE BEGIN PV */
uint8_t currentState = STATE_STOP;      /* protected by stateMutex */
volatile uint16_t rainValue = 4095;     /* last ADC value, watch it to tune */
/* USER CODE END PV */

/* Private function prototypes -----------------------------------------------*/
void SystemClock_Config(void);
static void MX_GPIO_Init(void);
static void MX_USART1_UART_Init(void);
void StartDefaultTask(void *argument);
void StartButtonTask(void *argument);
void StartControlTask(void *argument);
void StartLinTask(void *argument);
void StartLcdTask(void *argument);

/* USER CODE BEGIN PFP */
static void Rain_ADC_Init(void);
/* USER CODE END PFP */

/* Private user code ---------------------------------------------------------*/
/* USER CODE BEGIN 0 */

static void show_state(uint8_t st)
{
  char *line;

  if (st == STATE_HIGH)     line = "Mode: HIGH SPEED";
  else if (st == STATE_LOW) line = "Mode: LOW SPEED";
  else                      line = "Mode: STOP";

  lcd_clear();
  lcd_set_cursor(0, 0);
  lcd_print("LIN MASTER");
  lcd_set_cursor(1, 0);
  lcd_print(line);
}

/* ADC1 channel 0 = PA0 (pin already set to analog in MX_GPIO_Init) */
static void Rain_ADC_Init(void)
{
  __HAL_RCC_ADC1_CLK_ENABLE();

  ADC123_COMMON->CCR &= ~ADC_CCR_ADCPRE;
  ADC123_COMMON->CCR |= ADC_CCR_ADCPRE_0;   /* PCLK2 90 MHz / 4 = 22.5 MHz */

  ADC1->CR1 = 0;                            /* 12-bit, single channel */
  ADC1->CR2 = 0;                            /* single conversion, software start */
  ADC1->SMPR2 |= ADC_SMPR2_SMP0;            /* channel 0: 480 cycles */
  ADC1->SQR1 = 0;                           /* 1 conversion in the sequence */
  ADC1->SQR3 = 0;                           /* first conversion = channel 0 */
  ADC1->CR2 |= ADC_CR2_ADON;                /* ADC on */
  HAL_Delay(1);                             /* let it stabilize */
}

/* average of 8 readings to remove noise */
static uint16_t Rain_Read(void)
{
  uint32_t sum = 0;

  for (int i = 0; i < 8; i++) {
    ADC1->CR2 |= ADC_CR2_SWSTART;
    while (!(ADC1->SR & ADC_SR_EOC)) { }
    sum += ADC1->DR;                        /* reading DR clears EOC */
  }
  return (uint16_t)(sum / 8);
}

/* convert the ADC value to a motor state, using the previous level */
static uint8_t Rain_Level(uint16_t value, uint8_t oldLevel)
{
  if (value < RAIN_HIGH_ON) return STATE_HIGH;
  if (oldLevel == STATE_HIGH && value < RAIN_HIGH_OFF) return STATE_HIGH;
  if (value < RAIN_LOW_ON) return STATE_LOW;
  if (oldLevel != STATE_STOP && value < RAIN_LOW_OFF) return STATE_LOW;
  return STATE_STOP;
}
/* USER CODE END 0 */

/**
  * @brief  The application entry point.
  * @retval int
  */
int main(void)
{

  /* USER CODE BEGIN 1 */

  /* USER CODE END 1 */

  /* MCU Configuration--------------------------------------------------------*/

  /* Reset of all peripherals, Initializes the Flash interface and the Systick. */
  HAL_Init();

  /* USER CODE BEGIN Init */
  
  /* USER CODE END Init */

  /* Configure the system clock */
  SystemClock_Config();

  /* USER CODE BEGIN SysInit */
  I2C1_Init();
  /* USER CODE END SysInit */

  /* Initialize all configured peripherals */
  MX_GPIO_Init();
  MX_USART1_UART_Init();
  /* USER CODE BEGIN 2 */
  Rain_ADC_Init();
  /* USER CODE END 2 */

  /* Init scheduler */
  osKernelInitialize();
  /* Create the mutex(es) */
  /* creation of stateMutex */
  stateMutexHandle = osMutexNew(&stateMutex_attributes);

  /* USER CODE BEGIN RTOS_MUTEX */
  /* add mutexes, ... */
  /* USER CODE END RTOS_MUTEX */

  /* Create the semaphores(s) */
  /* creation of displaySem */
  displaySemHandle = osSemaphoreNew(1, 0, &displaySem_attributes);

  /* USER CODE BEGIN RTOS_SEMAPHORES */
  /* add semaphores, ... */
  /* USER CODE END RTOS_SEMAPHORES */

  /* USER CODE BEGIN RTOS_TIMERS */
  /* start timers, add new ones, ... */
  /* USER CODE END RTOS_TIMERS */

  /* Create the queue(s) */
  /* creation of buttonQueue */
  buttonQueueHandle = osMessageQueueNew (8, sizeof(uint8_t), &buttonQueue_attributes);

  /* creation of linQueue */
  linQueueHandle = osMessageQueueNew (4, sizeof(uint8_t), &linQueue_attributes);

  /* USER CODE BEGIN RTOS_QUEUES */
  uint8_t initSt = STATE_STOP;
  osMessageQueuePut(linQueueHandle, &initSt, 0, 0);
  /* USER CODE END RTOS_QUEUES */

  /* Create the thread(s) */
  /* creation of RainTask */
  RainTaskHandle = osThreadNew(StartDefaultTask, NULL, &RainTask_attributes);

  /* creation of ButtonTask */
  ButtonTaskHandle = osThreadNew(StartButtonTask, NULL, &ButtonTask_attributes);

  /* creation of ControlTask */
  ControlTaskHandle = osThreadNew(StartControlTask, NULL, &ControlTask_attributes);

  /* creation of LinTask */
  LinTaskHandle = osThreadNew(StartLinTask, NULL, &LinTask_attributes);

  /* creation of LcdTask */
  LcdTaskHandle = osThreadNew(StartLcdTask, NULL, &LcdTask_attributes);

  /* USER CODE BEGIN RTOS_THREADS */
  /* add threads, ... */
  /* USER CODE END RTOS_THREADS */

  /* USER CODE BEGIN RTOS_EVENTS */
  /* add events, ... */
  /* USER CODE END RTOS_EVENTS */

  /* Start scheduler */
  osKernelStart();

  /* We should never get here as control is now taken by the scheduler */

  /* Infinite loop */
  /* USER CODE BEGIN WHILE */
  while (1)
  {
    /* USER CODE END WHILE */

    /* USER CODE BEGIN 3 */
    
  }
  /* USER CODE END 3 */
}

/**
  * @brief System Clock Configuration
  * @retval None
  */
void SystemClock_Config(void)
{
  RCC_OscInitTypeDef RCC_OscInitStruct = {0};
  RCC_ClkInitTypeDef RCC_ClkInitStruct = {0};

  /** Configure the main internal regulator output voltage
  */
  __HAL_RCC_PWR_CLK_ENABLE();
  __HAL_PWR_VOLTAGESCALING_CONFIG(PWR_REGULATOR_VOLTAGE_SCALE1);

  /** Initializes the RCC Oscillators according to the specified parameters
  * in the RCC_OscInitTypeDef structure.
  */
  RCC_OscInitStruct.OscillatorType = RCC_OSCILLATORTYPE_HSI;
  RCC_OscInitStruct.HSIState = RCC_HSI_ON;
  RCC_OscInitStruct.HSICalibrationValue = RCC_HSICALIBRATION_DEFAULT;
  RCC_OscInitStruct.PLL.PLLState = RCC_PLL_ON;
  RCC_OscInitStruct.PLL.PLLSource = RCC_PLLSOURCE_HSI;
  RCC_OscInitStruct.PLL.PLLM = 8;
  RCC_OscInitStruct.PLL.PLLN = 180;
  RCC_OscInitStruct.PLL.PLLP = RCC_PLLP_DIV2;
  RCC_OscInitStruct.PLL.PLLQ = 2;
  RCC_OscInitStruct.PLL.PLLR = 2;
  if (HAL_RCC_OscConfig(&RCC_OscInitStruct) != HAL_OK)
  {
    Error_Handler();
  }

  /** Activate the Over-Drive mode
  */
  if (HAL_PWREx_EnableOverDrive() != HAL_OK)
  {
    Error_Handler();
  }

  /** Initializes the CPU, AHB and APB buses clocks
  */
  RCC_ClkInitStruct.ClockType = RCC_CLOCKTYPE_HCLK|RCC_CLOCKTYPE_SYSCLK
                              |RCC_CLOCKTYPE_PCLK1|RCC_CLOCKTYPE_PCLK2;
  RCC_ClkInitStruct.SYSCLKSource = RCC_SYSCLKSOURCE_PLLCLK;
  RCC_ClkInitStruct.AHBCLKDivider = RCC_SYSCLK_DIV1;
  RCC_ClkInitStruct.APB1CLKDivider = RCC_HCLK_DIV4;
  RCC_ClkInitStruct.APB2CLKDivider = RCC_HCLK_DIV2;

  if (HAL_RCC_ClockConfig(&RCC_ClkInitStruct, FLASH_LATENCY_5) != HAL_OK)
  {
    Error_Handler();
  }
}

/**
  * @brief USART1 Initialization Function
  * @param None
  * @retval None
  */
static void MX_USART1_UART_Init(void)
{

  /* USER CODE BEGIN USART1_Init 0 */

  /* USER CODE END USART1_Init 0 */

  /* USER CODE BEGIN USART1_Init 1 */

  /* USER CODE END USART1_Init 1 */
  huart1.Instance = USART1;
  huart1.Init.BaudRate = 9600;
  huart1.Init.WordLength = UART_WORDLENGTH_8B;
  huart1.Init.StopBits = UART_STOPBITS_1;
  huart1.Init.Parity = UART_PARITY_NONE;
  huart1.Init.Mode = UART_MODE_TX_RX;
  huart1.Init.HwFlowCtl = UART_HWCONTROL_NONE;
  huart1.Init.OverSampling = UART_OVERSAMPLING_16;
  if (HAL_LIN_Init(&huart1, UART_LINBREAKDETECTLENGTH_11B) != HAL_OK)
  {
    Error_Handler();
  }
  /* USER CODE BEGIN USART1_Init 2 */

  /* USER CODE END USART1_Init 2 */

}

/**
  * @brief GPIO Initialization Function
  * @param None
  * @retval None
  */
static void MX_GPIO_Init(void)
{
  GPIO_InitTypeDef GPIO_InitStruct = {0};
  /* USER CODE BEGIN MX_GPIO_Init_1 */

  /* USER CODE END MX_GPIO_Init_1 */

  /* GPIO Ports Clock Enable */
  __HAL_RCC_GPIOC_CLK_ENABLE();
  __HAL_RCC_GPIOH_CLK_ENABLE();
  __HAL_RCC_GPIOA_CLK_ENABLE();

  /*Configure GPIO pin Output Level */
  HAL_GPIO_WritePin(CS_GPIO_Port, CS_Pin, GPIO_PIN_RESET);

  /*Configure GPIO pins : StopButton_Pin HightSpeedButton_Pin LowSpeedButton_Pin */
  GPIO_InitStruct.Pin = StopButton_Pin|HightSpeedButton_Pin|LowSpeedButton_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_INPUT;
  GPIO_InitStruct.Pull = GPIO_PULLUP;
  HAL_GPIO_Init(GPIOC, &GPIO_InitStruct);

  /*Configure GPIO pin : PA0 */
  GPIO_InitStruct.Pin = GPIO_PIN_0;
  GPIO_InitStruct.Mode = GPIO_MODE_ANALOG;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  HAL_GPIO_Init(GPIOA, &GPIO_InitStruct);

  /*Configure GPIO pin : CS_Pin */
  GPIO_InitStruct.Pin = CS_Pin;
  GPIO_InitStruct.Mode = GPIO_MODE_OUTPUT_PP;
  GPIO_InitStruct.Pull = GPIO_NOPULL;
  GPIO_InitStruct.Speed = GPIO_SPEED_FREQ_LOW;
  HAL_GPIO_Init(CS_GPIO_Port, &GPIO_InitStruct);

  /* USER CODE BEGIN MX_GPIO_Init_2 */

  /* USER CODE END MX_GPIO_Init_2 */
}

/* USER CODE BEGIN 4 */

/* USER CODE END 4 */

/* USER CODE BEGIN Header_StartDefaultTask */
/**
  * @brief  Function implementing the defaultTask thread.
  * @param  argument: Not used
  * @retval None
  */
/* USER CODE END Header_StartDefaultTask */
void StartDefaultTask(void *argument)
{
  /* USER CODE BEGIN 5 */
  /* ===== RainTask ===== */
  uint8_t level = STATE_STOP;
  uint8_t sentLevel = STATE_STOP;
  uint8_t ev;

  for (;;)
  {
    rainValue = Rain_Read();
    level = Rain_Level(rainValue, level);

    /* tell ControlTask only when the rain level changes */
    if (level != sentLevel) {
      ev = EVT_RAIN + level;
      if (osMessageQueuePut(buttonQueueHandle, &ev, 0, 0) == osOK) {
        sentLevel = level;
      }
    }
    osDelay(200);
  }
  /* USER CODE END 5 */
}

/* USER CODE BEGIN Header_StartButtonTask */
/**
* @brief Function implementing the ButtonTask thread.
* @param argument: Not used
* @retval None
*/

/* ===== ButtonTask ===== */
/* USER CODE END Header_StartButtonTask */
void StartButtonTask(void *argument)
{
  /* USER CODE BEGIN StartButtonTask */
  /* buttons use pull-up: SET = released, RESET = pressed */
  uint8_t oldHigh = GPIO_PIN_SET;
  uint8_t oldLow  = GPIO_PIN_SET;
  uint8_t oldStop = GPIO_PIN_SET;
  uint8_t ev;

  for (;;){
    uint8_t h = HAL_GPIO_ReadPin(HightSpeedButton_GPIO_Port, HightSpeedButton_Pin);
    uint8_t l = HAL_GPIO_ReadPin(LowSpeedButton_GPIO_Port,   LowSpeedButton_Pin);
    uint8_t s = HAL_GPIO_ReadPin(StopButton_GPIO_Port,       StopButton_Pin);

    /* a press = it was released before and is pressed now */
    if (oldHigh == GPIO_PIN_SET && h == GPIO_PIN_RESET) { 
      ev = EVT_HIGH;
      osMessageQueuePut(buttonQueueHandle, &ev, 0, 0); 
    }
    if (oldLow  == GPIO_PIN_SET && l == GPIO_PIN_RESET) { 
      ev = EVT_LOW;  
      osMessageQueuePut(buttonQueueHandle, &ev, 0, 0); 
    }
    if (oldStop == GPIO_PIN_SET && s == GPIO_PIN_RESET) {
      ev = EVT_STOP; 
      osMessageQueuePut(buttonQueueHandle, &ev, 0, 0); 
    }

    oldHigh = h;  oldLow = l;  oldStop = s;
    osDelay(20);                      /* check every 20 ms (also removes bounce) */
  }
  /* USER CODE END StartButtonTask */
}

/* USER CODE BEGIN Header_StartControlTask */
/**
* @brief Function implementing the ControlTask thread.
* @param argument: Not used
* @retval None
*/

/* ===== ControlTask ===== */
/* USER CODE END Header_StartControlTask */
void StartControlTask(void *argument)
{
  /* USER CODE BEGIN StartControlTask */
  uint8_t ev;
  uint8_t st;
  uint8_t lastSt      = STATE_STOP;
  uint8_t buttonState = STATE_STOP;
  uint8_t rainState   = STATE_STOP;

  for (;;){
    /* sleep here until a button or rain event arrives */
    if (osMessageQueueGet(buttonQueueHandle, &ev, NULL, osWaitForever) 
        == osOK){

      if (ev == EVT_HIGH)      buttonState = STATE_HIGH;
      else if (ev == EVT_LOW)  buttonState = STATE_LOW;
      else if (ev == EVT_STOP) buttonState = STATE_STOP;
      else                     rainState   = ev - EVT_RAIN;

      /* priority: buttons first, rain sensor only when buttons are in STOP */
      st = (buttonState != STATE_STOP) ? buttonState : rainState;

      /* send on every button press, or when the rain changes the result */
      if (ev < EVT_RAIN || st != lastSt) {
        lastSt = st;

        osMutexAcquire(stateMutexHandle, osWaitForever);
        currentState = st;
        osMutexRelease(stateMutexHandle);

        osMessageQueuePut(linQueueHandle, &st, 0, 0);   /* tell LinTask */
        osSemaphoreRelease(displaySemHandle);           /* wake LcdTask */
      }
    }
  }
  /* USER CODE END StartControlTask */
}

/* USER CODE BEGIN Header_StartLinTask */
/**
* @brief Function implementing the LinTask thread.
* @param argument: Not used
* @retval None
*/

/* ===== LinTask ===== */
/* USER CODE END Header_StartLinTask */
void StartLinTask(void *argument)
{
  /* USER CODE BEGIN StartLinTask */
  uint8_t TxData[4];
  uint8_t st;

  for (;;){
    /* sleep until ControlTask sends a new state, no timeout */
    if (osMessageQueueGet(linQueueHandle, &st, NULL, osWaitForever) == osOK){

      TxData[0] = 0x55;
      TxData[1] = pid_Calc(0x34);
      TxData[2] = st;
      TxData[3] = checksum_Calc(TxData[1], TxData + 2, 1);

      HAL_GPIO_WritePin(CS_GPIO_Port, CS_Pin, GPIO_PIN_SET);
      HAL_LIN_SendBreak(&huart1);
      HAL_UART_Transmit(&huart1, TxData, 4, 100);
      HAL_GPIO_WritePin(CS_GPIO_Port, CS_Pin, GPIO_PIN_RESET);
    }
  }
  /* USER CODE END StartLinTask */
}

/* USER CODE BEGIN Header_StartLcdTask */
/**
* @brief Function implementing the LcdTask thread.
* @param argument: Not used
* @retval None
*/

/* ===== LcdTask ===== */
/* USER CODE END Header_StartLcdTask */
void StartLcdTask(void *argument)
{
  /* USER CODE BEGIN StartLcdTask */
  uint8_t st;

  lcd_init();
  lcd_clear();
  show_state(STATE_STOP);

  for (;;){
    osSemaphoreAcquire(displaySemHandle, osWaitForever);   /* sleep until signaled */

    osMutexAcquire(stateMutexHandle, osWaitForever);
    st = currentState;                                     /* read the real state */
    osMutexRelease(stateMutexHandle);

    show_state(st);
  }
  /* USER CODE END StartLcdTask */
}

/**
  * @brief  Period elapsed callback in non blocking mode
  * @note   This function is called  when TIM6 interrupt took place, inside
  * HAL_TIM_IRQHandler(). It makes a direct call to HAL_IncTick() to increment
  * a global variable "uwTick" used as application time base.
  * @param  htim : TIM handle
  * @retval None
  */
void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *htim)
{
  /* USER CODE BEGIN Callback 0 */

  /* USER CODE END Callback 0 */
  if (htim->Instance == TIM6)
  {
    HAL_IncTick();
  }
  /* USER CODE BEGIN Callback 1 */

  /* USER CODE END Callback 1 */
}

/**
  * @brief  This function is executed in case of error occurrence.
  * @retval None
  */
void Error_Handler(void)
{
  /* USER CODE BEGIN Error_Handler_Debug */
  /* User can add his own implementation to report the HAL error return state */
  __disable_irq();
  while (1)
  {
  }
  /* USER CODE END Error_Handler_Debug */
}
#ifdef USE_FULL_ASSERT
/**
  * @brief  Reports the name of the source file and the source line number
  *         where the assert_param error has occurred.
  * @param  file: pointer to the source file name
  * @param  line: assert_param error line source number
  * @retval None
  */
void assert_failed(uint8_t *file, uint32_t line)
{
  /* USER CODE BEGIN 6 */
  /* User can add his own implementation to report the file name and line number,
     ex: printf("Wrong parameters value: file %s on line %d\r\n", file, line) */
  /* USER CODE END 6 */
}
#endif /* USE_FULL_ASSERT */