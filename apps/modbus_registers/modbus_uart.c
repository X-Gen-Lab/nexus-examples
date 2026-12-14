/**
 * \file            modbus_uart.c
 * \brief           Serialized Native Modbus UART owner
 * \author          Nexus Team
 * \version         1.0.0
 * \date            2026-12-14
 * \copyright       Copyright (c) 2026 Nexus Team
 */
#include "modbus_uart.h"
#include "nexus/io/native/model.h"

/** \brief Read the explicit monotonic provider domain. */
static uint64_t now_us(void* context) {
    (void)context;
    return nx_time_now_us();
}

/** \brief Reject infinite waits and the unavailable-clock sentinel. */
static bool timely(nx_time_us_t deadline) {
    return deadline != NX_DEADLINE_NEVER &&
           !nx_deadline_expired(deadline, nx_time_now_us());
}

/** \brief Never release modeled DE while UART still borrows server TX bytes. */
static bool direction(void* context, bool transmit) {
    example_modbus_uart_t* app = context;
    if (!transmit && app->sending) {
        return false;
    }
    app->direction_tx = transmit;
    return true;
}

/** \brief Submit exactly one caller-owned descriptor with the protocol
 * deadline. */
static bool write_bytes(void* context, const uint8_t* bytes, size_t length,
                        uint64_t deadline) {
    example_modbus_uart_t* app = context;
    if (!app->direction_tx || app->sending || !timely(deadline) ||
        length > NX_MODBUS_ADU_MAX ||
        nx_uart_tx_prepare(&app->transmit, bytes, length, deadline) !=
            NX_SUCCESS) {
        return false;
    }
    nx_result_t result = nx_uart_port_submit(app->uart, &app->transmit);
    app->sending = result == NX_SUCCESS;
    return app->sending && timely(deadline);
}

/** \brief Own service progress and wait only for the authoritative level state.
 */
static bool settle(example_modbus_uart_t* app, nx_time_us_t wait_deadline) {
    /* Native automatic IRQ models one byte per pass, then TC. Bound even
     * a stalled model clock without permitting an expired dispatch. */
    size_t steps = app->transmit.length + 1U;
    while (nx_request_state(&app->transmit.base) != NX_REQUEST_SETTLED) {
        if (steps == 0U || !timely(wait_deadline) ||
            nx_uart_port_service(app->uart) != NX_SUCCESS) {
            return false;
        }
        --steps;
        if (app->manual_clock &&
            nx_request_state(&app->transmit.base) != NX_REQUEST_SETTLED &&
            nx_native_clock_advance(1U) != NX_SUCCESS) {
            return false;
        }
    }
    app->sending = false;
    return timely(wait_deadline);
}

/** \brief True TC settlement releases borrowed bytes before receive direction.
 */
static bool drain(void* context, uint64_t deadline) {
    example_modbus_uart_t* app = context;
    if (!app->sending || !settle(app, deadline)) {
        return false;
    }
    nx_result_t result;
    size_t length;
    return nx_request_result(&app->transmit.base, &result, &length) ==
               NX_SUCCESS &&
           result == NX_SUCCESS && length == app->transmit.length;
}

/** \brief A failed drain retains stable storage until cancellation really
 * settles. */
static bool abort_and_settle(void* context, uint64_t deadline) {
    example_modbus_uart_t* app = context;
    if (!timely(deadline)) {
        return false;
    }
    if (!app->sending) {
        return true;
    }
    if (nx_request_state(&app->transmit.base) != NX_REQUEST_SETTLED &&
        nx_uart_port_cancel(app->uart, &app->transmit) != NX_SUCCESS) {
        return false;
    }
    return settle(app, deadline);
}

nx_modbus_rs485_port_t example_modbus_uart_port(example_modbus_uart_t* app) {
    return (nx_modbus_rs485_port_t){app,         now_us, direction,
                                    write_bytes, drain,  abort_and_settle};
}
