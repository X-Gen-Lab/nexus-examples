/**
 * \file            main.c
 * \brief           Bounded DP83848C link observation on the GD32F470 RMII
 * reference \author          Nexus Team \version         1.0.0 \date 2026-12-02
 * \copyright       Copyright (c) 2026 Nexus Team
 */
#include "nexus/dp83848/dp83848.h"
#include "nexus_bindings.h"
#include "nexus_factory_strong.h"

/* The debugger can read the last applied link after the platform has stopped.
 */
static volatile nx_platform_start_result_t s_start;
static volatile nx_result_t s_link_result = NX_ERROR_STATE;
static volatile nx_result_t s_stop_result = NX_ERROR_STATE;
static volatile nx_eth_link_t s_mac_link;

static nx_result_t observe_link(const nx_eth_port_t* mac,
                                const nx_mdio_port_t* mdio) {
    nx_time_us_t deadline;
    nx_result_t result =
        nx_deadline_finite_after(nx_time_now_us(), 3000000U, &deadline);
    if (result != NX_SUCCESS)
        return result;

    nx_dp83848_t phy = {
        .mdio = mdio, .expected_id = NX_DP83848_TI_ID, .address = 1U};
    const nx_dp83848_mode_t mode = {.advertisement = NX_DP83848_10_FULL |
                                                     NX_DP83848_100_FULL,
                                    .autonegotiation = true};
    result = nx_dp83848_probe(&phy, deadline);
    if (result == NX_SUCCESS)
        result = nx_dp83848_configure(&phy, &mode, deadline);
    while (result == NX_SUCCESS) {
        if (nx_deadline_expired(deadline, nx_time_now_us()))
            return NX_ERROR_TIMEOUT;
        nx_eth_link_t link;
        result = nx_dp83848_link(&phy, &link, deadline);
        if (result == NX_SUCCESS && link.up)
            return nx_eth_port_apply_link(mac, &link);
    }
    return result;
}

int main(void) {
    const nx_platform_start_result_t started = nx_platform_start();
    s_start = started;
    if (started.primary != NX_SUCCESS || started.cleanup != NX_SUCCESS)
        return 1;

    const nx_eth_port_t* mac = nx_factory_eth_ref(NX_ETH_REF_LAN);
    nx_result_t result =
        observe_link(mac, nx_factory_mdio_ref(NX_MDIO_REF_LAN));
    if (result == NX_SUCCESS) {
        nx_eth_state_t state;
        result = nx_eth_port_state(mac, &state);
        if (result == NX_SUCCESS)
            s_mac_link = state.link;
    }
    s_link_result = result;
    const nx_result_t stopped = nx_platform_stop();
    s_stop_result = stopped;
    return result == NX_SUCCESS && stopped == NX_SUCCESS ? 0 : 2;
}
