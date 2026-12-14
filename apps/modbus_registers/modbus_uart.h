/**
 * \file            modbus_uart.h
 * \brief           Serialized Native Modbus UART owner
 * \author          Nexus Team
 */
#ifndef EXAMPLE_MODBUS_UART_H
#define EXAMPLE_MODBUS_UART_H
#include "nexus/components/modbus_rtu.h"
#include "nexus/io/uart.h"
#ifdef __cplusplus
extern "C" {
#endif

/** \brief Zero-initialized owner of one reply and its modeled direction. */
typedef struct {
    const nx_uart_port_t* uart;
    nx_uart_tx_request_t transmit;
    bool manual_clock;
    bool sending;
    bool direction_tx;
} example_modbus_uart_t;

/**
 * \brief Bind the model to one live UART and the current Native clock.
 * \param[in,out] app: Set uart, select manual clock mode and initialize
 *                    transmit.base before binding. Retain through server stop.
 * \return Bounded callbacks for one serialized task. No worker is installed.
 * \note Manual time advances only during active progress. A failed drain or
 *       cancellation retains the reply and direction until actual settlement.
 */
nx_modbus_rs485_port_t example_modbus_uart_port(example_modbus_uart_t* app);
#ifdef __cplusplus
}
#endif
#endif
