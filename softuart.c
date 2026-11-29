/*
 * Software UART for STM32. Based on https://github.com/liyanboy74/soft-uart.
 * Copyright (c) 2020 Liyanboy74. See LICENSE-BSD-3-Clause.
 */
#include "softuart.h"
#include <stddef.h>

_Static_assert(Number_Of_SoftUarts >= 1U && Number_Of_SoftUarts <= 8U, "Use 1 to 8 ports");
_Static_assert(SoftUartTxBufferSize >= 1U && SoftUartTxBufferSize <= 255U, "Invalid TX capacity");
_Static_assert(SoftUartRxBufferSize >= 1U && SoftUartRxBufferSize <= 255U, "Invalid RX capacity");
_Static_assert(SoftUart_DATA_LEN >= 1U && SoftUart_DATA_LEN <= 8U, "Invalid data bits");
_Static_assert(SoftUart_PARITY <= 2U, "Invalid parity");
_Static_assert(SoftUart_STOP_Bit == 1U || SoftUart_STOP_Bit == 2U, "Invalid stop bits");

enum {
    SAMPLES_PER_BIT = 5,
    FRAME_BITS = 1 + SoftUart_DATA_LEN + (SoftUart_PARITY != 0U) + SoftUart_STOP_Bit,
    RX_RING_SIZE = SoftUartRxBufferSize + 1U
};

typedef struct {
    GPIO_TypeDef *tx_port;
    GPIO_TypeDef *rx_port;
    uint16_t tx_pin, rx_pin;
    volatile bool initialized;
    volatile bool rx_enabled;
    volatile bool tx_busy;
    volatile uint8_t tx_buffer[SoftUartTxBufferSize];
    volatile uint8_t tx_length;
    uint8_t tx_index, tx_bit, tx_parity;

    /* The ISR writes rx_head; the application writes rx_tail. */
    volatile uint8_t rx_buffer[RX_RING_SIZE];
    volatile uint16_t rx_head, rx_tail;
    uint8_t rx_ticks, rx_bit, rx_value, rx_parity;
    bool rx_valid;
} SoftUartPort;

static SoftUartPort ports[Number_Of_SoftUarts];
static uint8_t tx_phase;

static SoftUartPort *get_port(uint8_t port)
{
    return port < Number_Of_SoftUarts && ports[port].initialized ? &ports[port] : NULL;
}

SoftUartState_E SoftUartInit(uint8_t port, GPIO_TypeDef *tx_port, uint16_t tx_pin,
                            GPIO_TypeDef *rx_port, uint16_t rx_pin)
{
    if (port >= Number_Of_SoftUarts || tx_port == NULL || rx_port == NULL ||
        tx_pin == 0U || rx_pin == 0U) {
        return SoftUart_Error;
    }

    SoftUartPort *uart = &ports[port];
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    if (uart->tx_busy) {
        __set_PRIMASK(primask);
        return SoftUart_Error;
    }
    uart->tx_port = tx_port;
    uart->rx_port = rx_port;
    uart->tx_pin = tx_pin;
    uart->rx_pin = rx_pin;
    uart->tx_index = 0;
    uart->tx_bit = 0;
    uart->rx_head = 0;
    uart->rx_tail = 0;
    uart->rx_ticks = 0;
    uart->rx_bit = 0;
    uart->rx_enabled = false;
    HAL_GPIO_WritePin(tx_port, tx_pin, GPIO_PIN_SET);
    uart->initialized = true;
    __set_PRIMASK(primask);
    return SoftUart_OK;
}

SoftUartState_E SoftUartEnableRx(uint8_t port)
{
    SoftUartPort *uart = get_port(port);
    if (uart == NULL) {
        return SoftUart_Error;
    }
    uart->rx_enabled = true;
    return SoftUart_OK;
}

SoftUartState_E SoftUartDisableRx(uint8_t port)
{
    SoftUartPort *uart = get_port(port);
    if (uart == NULL) {
        return SoftUart_Error;
    }
    uint32_t primask = __get_PRIMASK();
    __disable_irq();
    uart->rx_enabled = false;
    uart->rx_ticks = 0;
    uart->rx_bit = 0;
    __set_PRIMASK(primask);
    return SoftUart_OK;
}

static uint16_t next_position(uint16_t index)
{
    ++index;
    return index == RX_RING_SIZE ? 0U : index;
}

static uint8_t available(const SoftUartPort *uart)
{
    uint16_t head = uart->rx_head;
    uint16_t tail = uart->rx_tail;
    return (uint8_t)(head >= tail ? head - tail : RX_RING_SIZE + head - tail);
}

uint8_t SoftUartRxAlavailable(uint8_t port)
{
    SoftUartPort *uart = get_port(port);
    return uart != NULL ? available(uart) : 0U;
}

SoftUartState_E SoftUartReadRxBuffer(uint8_t port, uint8_t *buffer, uint8_t length)
{
    SoftUartPort *uart = get_port(port);
    if (uart == NULL || buffer == NULL || length > available(uart)) {
        return SoftUart_Error;
    }

    uint16_t tail = uart->rx_tail;
    for (uint8_t i = 0; i < length; ++i) {
        buffer[i] = uart->rx_buffer[tail];
        tail = next_position(tail);
    }
    uart->rx_tail = tail;
    return SoftUart_OK;
}

SoftUartState_E SoftUartPuts(uint8_t port, const uint8_t *data, uint8_t length)
{
    SoftUartPort *uart = get_port(port);
    if (uart == NULL || data == NULL || length == 0U || length > SoftUartTxBufferSize ||
        uart->tx_busy) {
        return SoftUart_Error;
    }

    for (uint8_t i = 0; i < length; ++i) {
        uart->tx_buffer[i] = data[i];
    }
    uart->tx_length = length;
    uart->tx_busy = true;
    return SoftUart_OK;
}

bool SoftUartTxBusy(uint8_t port)
{
    SoftUartPort *uart = get_port(port);
    return uart != NULL && uart->tx_busy;
}

void SoftUartWaitUntilTxComplate(uint8_t port)
{
    while (SoftUartTxBusy(port)) {
        /* The timer interrupt advances transmission. */
    }
}

static void transmit_bit(SoftUartPort *uart)
{
    if (uart->tx_bit == FRAME_BITS) {
        uart->tx_bit = 0;
        ++uart->tx_index;
        if (uart->tx_index == uart->tx_length) {
            uart->tx_index = 0;
            uart->tx_busy = false;
            return;
        }
    }

    bool high;
    if (uart->tx_bit == 0U) {
        high = false;
        uart->tx_parity = 0;
    } else if (uart->tx_bit <= SoftUart_DATA_LEN) {
        high = ((uart->tx_buffer[uart->tx_index] >> (uart->tx_bit - 1U)) & 1U) != 0U;
        uart->tx_parity ^= (uint8_t)high;
    } else if (SoftUart_PARITY != 0U && uart->tx_bit == SoftUart_DATA_LEN + 1U) {
        high = uart->tx_parity != (SoftUart_PARITY == 1U);
    } else {
        high = true;
    }
    HAL_GPIO_WritePin(uart->tx_port, uart->tx_pin, high ? GPIO_PIN_SET : GPIO_PIN_RESET);
    ++uart->tx_bit;
}

static void receive_sample(SoftUartPort *uart)
{
    if (uart->rx_ticks != 0U && --uart->rx_ticks != 0U) {
        return;
    }
    bool high = HAL_GPIO_ReadPin(uart->rx_port, uart->rx_pin) == GPIO_PIN_SET;
    if (uart->rx_bit == 0U) {
        if (high) {
            return; /* Idle or a false start. */
        }
        uart->rx_ticks = 2;
        uart->rx_bit = 1;
        return;
    }
    if (uart->rx_bit == 1U) {
        /* Confirm the start bit near its center. */
        if (high) {
            uart->rx_bit = 0;
            return;
        }
        uart->rx_value = 0;
        uart->rx_parity = 0;
        uart->rx_valid = true;
    } else if (uart->rx_bit <= SoftUart_DATA_LEN + 1U) {
        uint8_t bit = (uint8_t)high;
        uart->rx_value |= (uint8_t)(bit << (uart->rx_bit - 2U));
        uart->rx_parity ^= bit;
    } else if (SoftUart_PARITY != 0U && uart->rx_bit == SoftUart_DATA_LEN + 2U) {
        uart->rx_valid = high == (uart->rx_parity != (SoftUart_PARITY == 1U));
    } else {
        uart->rx_valid = uart->rx_valid && high;
        if (uart->rx_bit == FRAME_BITS) {
            uint16_t head = uart->rx_head;
            uint16_t next = next_position(head);
            if (uart->rx_valid && next != uart->rx_tail) {
                uart->rx_buffer[head] = uart->rx_value;
                uart->rx_head = next;
            }
            uart->rx_bit = 0;
            return;
        }
    }
    ++uart->rx_bit;
    uart->rx_ticks = SAMPLES_PER_BIT;
}

void SoftUartHandler(void)
{
    for (size_t i = 0; i < Number_Of_SoftUarts; ++i) {
        SoftUartPort *uart = &ports[i];
        if (!uart->initialized) {
            continue;
        }
        if (uart->rx_enabled) {
            receive_sample(uart);
        }
        if (tx_phase == 0U && uart->tx_busy) {
            transmit_bit(uart);
        }
    }
    if (++tx_phase == SAMPLES_PER_BIT) {
        tx_phase = 0;
    }
}
