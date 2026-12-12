/**
 * \file            freertos_led.c
 * \brief           Static FreeRTOS heartbeat using the board's logical LED
 * \author          Nexus Team
 * \version         1.0.0
 * \date            2026-12-01
 * \copyright       Copyright (c) 2026 Nexus Team
 */

#include "nexus/io/gpio.h"
#include "nexus/os/storage.h"
#include "nexus/os/task.h"
#include "nexus_bindings.h"
#include "nexus_factory_strong.h"

static nx_task_t s_heartbeat;
NX_OS_STACK_DEFINE(s_stack, 1024U);
static volatile nx_result_t s_result;

/** \brief Keep the most recent error observable after the task returns. */
static void heartbeat(void* context) {
    (void)context;
    const nx_gpio_signal_t* led =
        nx_factory_gpio_signal_ref(NX_GPIO_REF_STATUS);
    bool active = true;
    for (;;) {
        s_result = nx_gpio_signal_write(led, active);
        if (s_result != NX_SUCCESS)
            return;
        nx_time_us_t wake;
        s_result = nx_deadline_finite_after(nx_os_now_us(), 500000U, &wake);
        if (s_result != NX_SUCCESS)
            return;
        s_result = nx_sleep_until(wake);
        if (s_result != NX_SUCCESS)
            return;
        active = !active;
    }
}

/** \brief Launch the sole application task from the kernel bootstrap. */
static void bootstrap(void* context) {
    (void)context;
    s_result = nx_task_start(&s_heartbeat, "gd-led", s_stack, sizeof(s_stack),
                             1U, heartbeat, NULL);
}

/** \brief Start the physical timebase before starting the selected kernel. */
int main(void) {
    const nx_platform_start_result_t start = nx_platform_start();
    if (start.primary != NX_SUCCESS || start.cleanup != NX_SUCCESS ||
        start.remaining_effects != 0U)
        return 1;
    (void)nx_os_run(bootstrap, NULL);
    return 2;
}
