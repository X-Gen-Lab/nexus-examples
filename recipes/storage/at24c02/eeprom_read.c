/**
 * \file            eeprom_read.c
 * \brief           Read an AT24C02 through an assembly-selected endpoint
 * \author          Nexus Team
 * \version         1.0.0
 * \date            2026-12-01
 * \copyright       Copyright (c) 2026 Nexus Team
 */
#include "nexus/components/at24c02.h"
#include "nexus/core/time.h"
#include "nexus_bindings.h"
#include "nexus_factory_strong.h"

/* Published only after a complete read, for observation with a debugger. */
static volatile uint8_t s_eeprom_bytes[8];
static volatile nx_result_t s_read_status = NX_ERROR_STATE;

static nx_time_us_t board_time(void* context) {
    (void)context;
    return nx_time_now_us();
}

static nx_result_t read_eeprom(void) {
    if (!nx_platform_ready())
        return NX_ERROR_STATE;
    nx_at24c02_t eeprom = {0};
    const nx_clock_t clock = {.read = board_time};
    nx_result_t result = nx_at24c02_init(
        &eeprom, nx_factory_i2c_device_ref(NX_I2C_DEVICE_REF_EEPROM), clock,
        1U);
    if (result != NX_SUCCESS)
        return result;

    uint8_t bytes[sizeof(s_eeprom_bytes)];
    nx_time_us_t deadline;
    result = nx_deadline_finite_after(nx_time_now_us(), 5000U, &deadline);
    if (result == NX_SUCCESS)
        result = nx_at24c02_read(&eeprom, 0U, bytes, sizeof(bytes), deadline);
    if (result == NX_SUCCESS) {
        for (size_t i = 0U; i < sizeof(bytes); ++i)
            s_eeprom_bytes[i] = bytes[i];
    }
    const nx_result_t stopped = nx_at24c02_stop(&eeprom);
    return result == NX_SUCCESS ? stopped : result;
}

/** \brief Publish the first eight EEPROM bytes and release the I2C owner. */
int main(void) {
    const nx_platform_start_result_t start = nx_platform_start();
    if (start.primary != NX_SUCCESS || start.cleanup != NX_SUCCESS ||
        start.remaining_effects != 0U) {
        if (start.remaining_effects != 0U && nx_platform_stop() != NX_SUCCESS)
            return 3;
        return 1;
    }
    s_read_status = read_eeprom();
    const nx_result_t stopped = nx_platform_stop();
    return s_read_status == NX_SUCCESS && stopped == NX_SUCCESS ? 0 : 2;
}
