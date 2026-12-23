# LIN Master with FreeRTOS: Rain-Sensing Wiper Control

A college RTOS project that combines **FreeRTOS** with the **LIN bus**, which I learned during a previous internship.

An STM32 master node reads three buttons and a rain sensor, selects a mode (STOP, LOW or HIGH), shows it on an LCD and sends it to a slave node over LIN.

> This repository contains the **master** code. The slave code is in [LIN_Slave](https://github.com/wasspe/LIN_Slave).

## Features

- Manual control with STOP, LOW and HIGH buttons
- Automatic mode driven by a rain sensor, with hysteresis
- Manual LOW and HIGH take priority over the sensor
- Current mode displayed on an LCD
- LIN frames sent on button presses and mode changes

## Hardware

| Part | Role |
|---|---|
| NUCLEO-F446RE | LIN master |
| STM32F103C8T6 Blue Pill | LIN slave |
| 2 x MCP2003 | LIN transceiver, one per node |
| MH-RD raindrop sensor | Rain detection |
| 16x2 LCD with PCF8574 I2C backpack | Mode display |
| 3 x push button | STOP, LOW, HIGH |
| 1 kΩ resistor | Master pull-up on the LIN bus |

## Wiring (master)

| STM32F446RE pin | Function | Connects to |
|---|---|---|
| PA9 | USART1 TX | MCP2003 TXD |
| PA10 | USART1 RX | MCP2003 RXD |
| PC7 | Transceiver enable | MCP2003 CS |
| PA0 | ADC1 channel 0 | Rain sensor AO |
| PB6 | I2C1 SCL | LCD SCL |
| PB7 | I2C1 SDA | LCD SDA |
| PC13 | STOP button | On-board user button B1 |
| PC1 | LOW button | Button to GND |
| PC0 | HIGH button | Button to GND |

The buttons use the internal pull-ups, so a pressed button reads low.

**LIN side**

- MCP2003 VBB to the 12 V supply, VSS to ground
- LBUS of the master to LBUS of the slave
- 1 kΩ between VBB and LBUS on the master node only
- VREN and WAKE left unconnected
- Common ground between both nodes

**Power:** rain sensor on 3.3 V, LCD on 5 V.

## Software architecture

```mermaid
flowchart LR
    BTN[/Buttons/] --> BT["ButtonTask<br/>Normal (24)<br/>polls every 20 ms"]
    RAIN[/Rain sensor/] --> RT["RainTask<br/>BelowNormal (16)<br/>reads every 200 ms"]

    BT -- button event --> BQ[("buttonQueue<br/>8 x uint8_t")]
    RT -- level change --> BQ
    BQ --> CT["ControlTask<br/>AboveNormal (32)"]

    CT -- new state --> LQ[("linQueue<br/>4 x uint8_t")]
    LQ --> LT["LinTask<br/>High (40)"]
    LT --> BUS[/LIN bus/]

    CT -. write .-> MX{{"stateMutex<br/>guards currentState"}}
    MX -. read .-> LCDT["LcdTask<br/>Low (8)"]
    CT -- release --> SEM(["displaySem<br/>binary"])
    SEM -- acquire --> LCDT
    LCDT --> LCD[/LCD/]

    classDef task fill:#dbeafe,stroke:#1d4ed8,color:#111
    classDef sync fill:#fef3c7,stroke:#b45309,color:#111
    class BT,RT,CT,LT,LCDT task
    class BQ,LQ,MX,SEM sync
```

| Object | Why it is used |
|---|---|
| `buttonQueue` | Two producers (buttons and rain) send events to one consumer, in order |
| `linQueue` | LinTask sleeps until there is a new state to send |
| `displaySem` | Wakes LcdTask, which then reads the latest state |
| `stateMutex` | Protects `currentState`, shared between ControlTask and LcdTask |

At startup, `main()` puts one STOP message in `linQueue` so the slave receives a known state. RainTask runs in the `StartDefaultTask()` function.

## Behaviour

| Button state | Resulting mode |
|---|---|
| LOW or HIGH | Same as the button, the rain sensor is ignored |
| STOP | Decided by the rain sensor (automatic mode) |

Pressing STOP while the sensor is wet therefore does not stop the motor. It returns control to the sensor.

### Rain thresholds

The ADC value (0 to 4095) **drops** when the plate gets wet. Each reading is an average of 8 samples.

| Change | ADC condition |
|---|---|
| STOP to LOW | below 2700 |
| STOP or LOW to HIGH | below 1200 |
| HIGH to LOW | 1800 to 3099 |
| LOW or HIGH to STOP | 3100 or above |

The gap between the "on" and "off" values prevents the motor from flickering near a limit.

## LIN frame

USART1 in LIN mode, 9600 baud, 8N1.

| Break | Sync | Protected ID | Data (1 byte) | Checksum |
|---|---|---|---|---|
| Break field | `0x55` | `0xB4` (ID `0x34`) | Mode | Enhanced (PID + data) |

| Mode | Sync, PID, Data, Checksum (after the break) |
|---|---|
| STOP | `55 B4 00 4B` |
| LOW | `55 B4 01 4A` |
| HIGH | `55 B4 02 49` |

## Build and flash

**Tools:** `arm-none-eabi-gcc`, CMake, Ninja, STM32CubeProgrammer. STM32CubeMX is only needed to change the `.ioc` configuration.

```bash
git clone https://github.com/wasspe/LIN_Master_FreeRTOS.git
cd LIN_Master_FreeRTOS
cmake --preset Debug
cmake --build --preset Debug
STM32_Programmer_CLI -c port=SWD -w build/Debug/LIN_Master.elf -rst
```

After regenerating code with CubeMX, check that `LIN.c`, `i2c.c` and `lcd_display.c` are still listed in `CMakeLists.txt`.

## Project structure

```
Core/
  Inc/              headers
  Src/
    main.c          tasks, queues, rain sensor ADC
    LIN.c           protected ID and checksum
    i2c.c           register-level I2C1 driver
    lcd_display.c   I2C LCD driver
Drivers/            CMSIS and HAL
Middlewares/        FreeRTOS
CMakeLists.txt
```

## Known limitations

- There is no LIN schedule table. A lost frame is not repeated until the next button press or mode change.
- The master only transmits, so it gets no confirmation from the slave.
- Buttons are polled every 20 ms instead of using interrupts.
- Rain thresholds may need tuning for another sensor.
- The I2C driver has no timeouts, so LcdTask can hang if the LCD does not respond.

## Next steps

- Send frames periodically
- Read a status response from the slave

## Author

Mohamed Wassim Ben Ayed, ENISo Sousse
## Credits and license

The LIN code is based on the ControllersTech LIN tutorial. My code is under the [MIT License](LICENSE). ST HAL, CMSIS and FreeRTOS files keep their own licenses.
