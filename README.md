# Timer-Driven Software UART for STM32

[![License: BSD-3-Clause](https://img.shields.io/badge/upstream-BSD--3--Clause-blue)](LICENSE-BSD-3-Clause) [![License: MIT contributions](https://img.shields.io/badge/contributions-MIT-blue)](LICENSE) ![HAL GPIO](https://img.shields.io/badge/STM32-HAL%20GPIO-1769aa) [![Sponsor AndiArvy](https://img.shields.io/badge/GitHub%20Sponsors-AndiArvy-ea4aaa?logo=githubsponsors)](https://github.com/sponsors/AndiArvy)

Add one or more GPIO-based UARTs using a shared STM32 timer interrupt. The driver uses five timer ticks per bit, per-port transmit state, and a receive ring buffer. The application can queue a short transmit block and poll for completion.

## Installation and timer setup

1. Compile `softuart.c` as C11 or newer and add this directory to your include path. The default HAL include is CubeMX's `main.h`. Define `SOFTUART_HAL_HEADER` as a quoted HAL header to override it.
2. Configure TX as push-pull output with an idle high level, and RX as input with a pull-up if the line needs one. Share ground with the other UART. Use compatible logic levels or an appropriate transceiver.
3. Configure a timer with update interrupts enabled. Set its interrupt frequency to five times the target baud rate.
4. Initialize each port before enabling it. Start the timer with `HAL_TIM_Base_Start_IT()`.

For 9600 baud, the interrupt frequency is 48000 Hz. With a 72 MHz timer clock, PSC 74 and ARR 19 give `72000000 / ((74 + 1) * (19 + 1)) = 48000`. Use the timer's input clock from the CubeMX clock tree. Put `SoftUartHandler()` in the callback for the selected timer, and keep other interrupts short enough to service it on schedule.

## Example

```c
#include "softuart.h"

extern TIM_HandleTypeDef htim2;

bool DebugUart_Init(void)
{
    if (SoftUartInit(0, GPIOA, GPIO_PIN_0, GPIOA, GPIO_PIN_1) != SoftUart_OK ||
        SoftUartEnableRx(0) != SoftUart_OK) {
        return false;
    }
    return HAL_TIM_Base_Start_IT(&htim2) == HAL_OK;
}

void HAL_TIM_PeriodElapsedCallback(TIM_HandleTypeDef *timer)
{
    if (timer == &htim2) {
        SoftUartHandler();
    }
}

void DebugUart_Echo(void)
{
    uint8_t byte;
    if (!SoftUartTxBusy(0) && SoftUartRxAlavailable(0) != 0U &&
        SoftUartReadRxBuffer(0, &byte, 1) == SoftUart_OK) {
        (void)SoftUartPuts(0, &byte, 1);
    }
}
```

Use the actual timer and GPIO assignments from your firmware. If you already implement `HAL_TIM_PeriodElapsedCallback()`, add the dispatch inside that function. Call `DebugUart_Echo()` in the application loop.

## Build options

Apply build definitions consistently to the application and driver.

| Definition | Default | Range or meaning |
| --- | --- | --- |
| `Number_Of_SoftUarts` | 1 | 1–8 ports, numbered from zero |
| `SoftUartTxBufferSize` | 32 | 1–255 bytes per transmit block |
| `SoftUartRxBufferSize` | 64 | 1–255 bytes queued per port |
| `SoftUart_DATA_LEN` | 8 | 1–8 data bits, least significant bit first |
| `SoftUart_PARITY` | 0 | 0 none, 1 odd, 2 even |
| `SoftUart_STOP_Bit` | 1 | 1 or 2 stop bits |

All ports share the timer rate and frame format. CPU load depends on baud, port count, GPIO HAL overhead, and other interrupt work. Check the signal timing with a logic analyzer if you change the baud or port count.

## Buffers and ownership

- `SoftUartPuts()` copies a nonempty block and returns `SoftUart_Error` if the port is busy or the length exceeds its TX capacity.
- `SoftUartRxAlavailable()` returns the number of readable bytes. `SoftUartReadRxBuffer()` removes exactly the requested number on success and rejects reads larger than the current count.
- Reception discards invalid parity or stop bits. When the ring is full, the next received byte is dropped.
- Use one foreground owner per port or serialize access between tasks. The timer ISR handles transmission and reception. RX starts disabled and can be enabled after the line is idle.
- `SoftUartWaitUntilTxComplate()` spins until the timer ISR finishes the block. Prefer polling `SoftUartTxBusy()` in tasks that must continue other work.

## Sponsorship and license

Support maintenance through [GitHub Sponsors](https://github.com/sponsors/AndiArvy). This library is based on [Liyanboy74's soft-uart](https://github.com/liyanboy74/soft-uart). Retain its [BSD 3-Clause notice](LICENSE-BSD-3-Clause) when distributing this driver. The [MIT license](LICENSE) covers the collection maintainer's contributions.
