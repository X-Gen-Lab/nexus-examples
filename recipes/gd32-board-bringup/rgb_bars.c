/**
 * \file            rgb_bars.c
 * \brief           Display RGB565 color bars on the Liangshan FPC2 panel.
 * \author          Nexus Team
 * \version         1.0.0
 * \date            2026-12-01
 * \copyright       Copyright (c) 2026 Nexus Team
 */
#include "nexus_bindings.h"
#include "nexus_factory_strong.h"

enum { WIDTH = 800, HEIGHT = 480, FRAME_BYTES = WIDTH * HEIGHT * 2 };
static nx_display_request_t frame;
static nx_memory_window_lease_t loan;

static nx_result_t prepare_frame(const nx_memory_window_port_t* ram) {
    static const uint16_t colors[] = {0xffffU, 0xffe0U, 0x07ffU, 0x07e0U,
                                      0xf81fU, 0xf800U, 0x001fU, 0x0000U};
    nx_result_t result = nx_memory_window_port_acquire(ram, &loan);
    if (result != NX_SUCCESS)
        return result;
    if (loan.bytes < FRAME_BYTES || loan.address % _Alignof(uint16_t) != 0U) {
        result = NX_ERROR_INVALID;
    } else {
        volatile uint16_t* pixels = (volatile uint16_t*)loan.address;
        for (size_t y = 0; y < HEIGHT; ++y) {
            for (size_t x = 0; x < WIDTH; ++x)
                pixels[y * WIDTH + x] = colors[x / (WIDTH / 8U)];
        }
        const nx_display_operation_t operation = {
            .frame = {.data = (const uint8_t*)loan.address,
                      .row_bytes = WIDTH * 2U,
                      .stride = WIDTH * 2U,
                      .rows = HEIGHT,
                      .span_bytes = FRAME_BYTES},
            .format = NX_IMAGE_RGB565,
            .layer = 0};
        nx_request_initialize(&frame.base);
        result = nx_display_prepare(&frame, &operation, NX_DEADLINE_NEVER);
    }
    const nx_result_t released =
        nx_memory_window_port_release(ram, &loan, loan.epoch);
    return released == NX_SUCCESS ? result : released;
}

static nx_result_t show_frame(const nx_display_port_t* panel,
                              const nx_gpio_signal_t* light) {
    nx_time_us_t deadline;
    nx_result_t result =
        nx_deadline_finite_after(nx_time_now_us(), 150000U, &deadline);
    if (result != NX_SUCCESS)
        return result;
    result = nx_display_port_submit(panel, &frame);
    if (result != NX_SUCCESS)
        return result;
    bool lit = false;
    for (uint32_t poll = 0; poll < 20000000U; ++poll) {
        nx_display_snapshot_t state;
        result = nx_display_port_service(panel);
        if (result != NX_SUCCESS && result != NX_ERROR_BUSY)
            return result;
        result = nx_display_port_snapshot(panel, 0U, &state);
        if (result != NX_SUCCESS)
            return result;
        if (state.quarantined || state.first_failure != NX_SUCCESS)
            return NX_ERROR_IO;
        const nx_time_us_t now = nx_time_now_us();
        if (nx_deadline_expired(deadline, now))
            return lit ? NX_SUCCESS : NX_ERROR_TIMEOUT;
        if (!lit && state.visible && !state.pending) {
            result = nx_gpio_signal_write(light, true);
            if (result != NX_SUCCESS)
                return result;
            result = nx_deadline_finite_after(now, 1000000U, &deadline);
            if (result != NX_SUCCESS)
                return result;
            lit = true;
        }
    }
    return NX_ERROR_TIMEOUT;
}

/** \brief Own the SDRAM window while drawing and the panel while scanning. */
int main(void) {
    const nx_platform_start_result_t start = nx_platform_start();
    if (start.primary != NX_SUCCESS || start.cleanup != NX_SUCCESS)
        return 1;
    const nx_display_port_t* panel =
        nx_factory_display_ref(NX_DISPLAY_REF_PANEL);
    const nx_gpio_signal_t* light =
        nx_factory_gpio_signal_ref(NX_GPIO_REF_BACKLIGHT);
    nx_result_t result =
        prepare_frame(nx_factory_memory_window_ref(NX_MEMORY_WINDOW_REF_RAM));
    if (result == NX_SUCCESS)
        result = show_frame(panel, light);
    const nx_result_t dark = nx_gpio_signal_write(light, false);
    nx_result_t stopped = NX_ERROR_BUSY;
    for (unsigned i = 0; i < 200000U && stopped == NX_ERROR_BUSY; ++i)
        stopped = nx_display_port_stop(panel);
    if (stopped != NX_SUCCESS)
        return 3;
    const nx_result_t closed = nx_platform_stop();
    return result == NX_SUCCESS && dark == NX_SUCCESS && closed == NX_SUCCESS
               ? 0
               : 2;
}
