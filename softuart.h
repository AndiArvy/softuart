/*
 * Software UART for STM32. Based on Liyanboy74's soft-uart.
 * Copyright (c) 2020 Liyanboy74. See LICENSE-BSD-3-Clause.
 */
#ifndef INC_SOFTUART_H_
#define INC_SOFTUART_H_

#include <stdbool.h>
#include <stdint.h>

#ifndef SOFTUART_HAL_HEADER
#define SOFTUART_HAL_HEADER "main.h"
#endif
#include SOFTUART_HAL_HEADER

#ifdef __cplusplus
extern "C" {
#endif

#ifndef Number_Of_SoftUarts
#define Number_Of_SoftUarts 1U
#endif
#ifndef SoftUartTxBufferSize
#define SoftUartTxBufferSize 32U
#endif
#ifndef SoftUartRxBufferSize
#define SoftUartRxBufferSize 64U
#endif
#ifndef SoftUart_DATA_LEN
#define SoftUart_DATA_LEN 8U
#endif
#ifndef SoftUart_PARITY
#define SoftUart_PARITY 0U /* 0: none, 1: odd, 2: even. */
#endif
#ifndef SoftUart_STOP_Bit
#define SoftUart_STOP_Bit 1U
#endif

typedef enum {
    SoftUart_OK,
    SoftUart_Error
} SoftUartState_E;

/* Call from a timer interrupt running at five times the baud rate. */
void SoftUartHandler(void);

SoftUartState_E SoftUartInit(uint8_t port, GPIO_TypeDef *tx_port, uint16_t tx_pin,
                            GPIO_TypeDef *rx_port, uint16_t rx_pin);
SoftUartState_E SoftUartEnableRx(uint8_t port);
SoftUartState_E SoftUartDisableRx(uint8_t port);
uint8_t SoftUartRxAlavailable(uint8_t port);
SoftUartState_E SoftUartReadRxBuffer(uint8_t port, uint8_t *buffer, uint8_t length);
SoftUartState_E SoftUartPuts(uint8_t port, const uint8_t *data, uint8_t length);
bool SoftUartTxBusy(uint8_t port);
void SoftUartWaitUntilTxComplate(uint8_t port);

#ifdef __cplusplus
}
#endif
#endif
