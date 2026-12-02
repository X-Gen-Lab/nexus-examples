/**
 * \file            main.c
 * \brief           Bare-metal LED witness for the two public GD32 boards
 * \author          Nexus Team
 * \version         1.0.0
 * \date            2026-12-01
 * \copyright       Copyright (c) 2026 Nexus Team
 */
#include "nexus/core/time.h"
#include "nexus/io/gpio.h"
#include "nexus_bindings.h"
#include "nexus_factory_strong.h"

#ifdef NX_UART_REF_CONSOLE
#include "finite_uart.h"
#include "rx_policy.h"

static example_finite_uart_t s_transmit;
static const uint8_t s_greeting[] = "Nexus GD32F470ZGT6 Liangshan ready\r\n";
static uint8_t s_echo[8];

/** \brief Echo intact RX events only after the preceding TX has settled. */
static nx_result_t service_echo(const nx_uart_port_t* console) {
    if (s_transmit.pending) {
        return example_finite_uart_step(&s_transmit);
    }
    size_t count;
    nx_result_t result =
        example_reference_read(console, s_echo, sizeof(s_echo), &count);
    if (result == NX_ERROR_EMPTY || (result == NX_SUCCESS && count == 0U)) {
        return NX_SUCCESS;
    }
    if (result != NX_SUCCESS) {
        return result;
    }
    return example_finite_uart_start(&s_transmit, console, s_echo, count,
                                     nx_time_now_us(), 100000U);
}
#endif

/** \brief Display a 1 Hz heartbeat until reset, using the platform clock. */
int main(void) {
    nx_platform_start_result_t start = nx_platform_start();
    if (start.primary != NX_SUCCESS || start.cleanup != NX_SUCCESS ||
        start.remaining_effects != 0U) {
        return 1;
    }
#ifdef NX_UART_REF_CONSOLE
    const nx_uart_port_t* console = nx_factory_uart_ref(NX_UART_REF_CONSOLE);
    if (example_finite_uart_start(&s_transmit, console, s_greeting,
                                  sizeof(s_greeting) - 1U, nx_time_now_us(),
                                  100000U) != NX_SUCCESS) {
        return 2;
    }
#endif
    const nx_gpio_signal_t* led =
        nx_factory_gpio_signal_ref(NX_GPIO_REF_STATUS);
    bool active = true;
    nx_time_us_t next = nx_time_now_us();
    for (;;) {
        nx_time_us_t now = nx_time_now_us();
        if (nx_deadline_expired(next, now)) {
            if (nx_gpio_signal_write(led, active) != NX_SUCCESS) {
                return 3;
            }
            next = nx_deadline_after(now, 500000U);
            active = !active;
        }
#ifdef NX_UART_REF_CONSOLE
        nx_result_t result = service_echo(console);
        if (result != NX_SUCCESS && result != NX_ERROR_BUSY) {
            return 4;
        }
#endif
    }
}
