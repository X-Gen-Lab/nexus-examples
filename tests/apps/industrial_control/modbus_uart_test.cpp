/**
 * \file            modbus_uart_test.cpp
 * \brief           One executor retains the Modbus reply through settlement
 * \author          Nexus Team
 * \version         1.0.0
 * \date            2026-12-14
 * \copyright       Copyright (c) 2026 Nexus Team
 */
#include "modbus_uart.h"
#include "nexus/io/native/model.h"
#include "nexus_bindings.h"
#include <gtest/gtest.h>

namespace {
class ModbusUart : public testing::Test {
  protected:
    example_modbus_uart_t app{};
    nx_modbus_rs485_port_t port{};
    nx_uart_ops_t ops{};
    nx_uart_port_t uart{&ops, this};
    const uint8_t bytes[2]{1U, 2U};
    unsigned services = 0U;
    unsigned cancellations = 0U;
    bool complete = false;
    nx_result_t cancel_result = NX_SUCCESS;

    void SetUp() override {
        ASSERT_EQ(nx_platform_start().primary, NX_SUCCESS);
        ASSERT_EQ(nx_native_clock_configure(true, 0U), NX_SUCCESS);
        ops.submit = [](void*, nx_uart_tx_request_t* request) {
            return nx_request_admit(&request->base, NX_REQUEST_ACTIVE);
        };
        ops.cancel = [](void* p, nx_uart_tx_request_t*) {
            auto* self = static_cast<ModbusUart*>(p);
            ++self->cancellations;
            return self->cancel_result;
        };
        ops.service = [](void* p) {
            auto* self = static_cast<ModbusUart*>(p);
            ++self->services;
            if (self->complete) {
                nx_request_settle(&self->app.transmit.base, NX_SUCCESS,
                                  sizeof(self->bytes));
            }
        };
        app.uart = &uart;
        app.manual_clock = true;
        nx_request_initialize(&app.transmit.base);
        port = example_modbus_uart_port(&app);
        ASSERT_TRUE(port.direction(&app, true));
    }
    void TearDown() override {
        if (app.sending) {
            nx_request_settle(&app.transmit.base, NX_ERROR_CANCELLED, 0U);
            EXPECT_TRUE(port.abort_and_settle(&app, 100U));
        }
        EXPECT_TRUE(port.direction(&app, false));
        EXPECT_EQ(nx_platform_stop(), NX_SUCCESS);
    }
};

TEST_F(ModbusUart, ExpiredWriteCannotBorrow) {
    EXPECT_FALSE(port.write(&app, bytes, sizeof(bytes), 0U));
    EXPECT_FALSE(app.sending);
}

TEST_F(ModbusUart, NoExtraServiceOrCancelAtEquality) {
    ASSERT_TRUE(port.write(&app, bytes, sizeof(bytes), 1U));
    EXPECT_FALSE(port.drain(&app, 1U));
    EXPECT_EQ(services, 1U);
    EXPECT_FALSE(port.abort_and_settle(&app, 1U));
    EXPECT_EQ(cancellations, 0U);
    EXPECT_TRUE(app.sending);
    EXPECT_FALSE(port.direction(&app, false));
    complete = true;
    EXPECT_TRUE(port.abort_and_settle(&app, 2U));
    EXPECT_EQ(cancellations, 1U);
    EXPECT_FALSE(app.sending);
}

TEST_F(ModbusUart, FailedCancellationRequiresAnotherCleanupAttempt) {
    ASSERT_TRUE(port.write(&app, bytes, sizeof(bytes), 1U));
    cancel_result = NX_ERROR_IO;
    EXPECT_FALSE(port.abort_and_settle(&app, 2U));
    EXPECT_TRUE(app.sending);
    EXPECT_FALSE(port.direction(&app, false));
    EXPECT_TRUE(app.direction_tx);
    EXPECT_EQ(services, 0U);
    cancel_result = NX_SUCCESS;
    complete = true;
    EXPECT_TRUE(port.abort_and_settle(&app, 3U));
    EXPECT_EQ(cancellations, 2U);
    EXPECT_FALSE(app.sending);
}

TEST_F(ModbusUart, MissingServiceRetainsReplyAndDirection) {
    ops.service = nullptr;
    ASSERT_TRUE(port.write(&app, bytes, sizeof(bytes), 2U));
    EXPECT_FALSE(port.drain(&app, 2U));
    EXPECT_EQ(nx_time_now_us(), 0U);
    EXPECT_FALSE(port.direction(&app, false));
    EXPECT_FALSE(port.abort_and_settle(&app, 3U));
    EXPECT_TRUE(app.sending);
    nx_request_settle(&app.transmit.base, NX_ERROR_CANCELLED, 0U);
    EXPECT_TRUE(port.abort_and_settle(&app, 4U));
    EXPECT_EQ(cancellations, 1U);
    EXPECT_FALSE(app.sending);
}

TEST_F(ModbusUart, SettledShortWriteDoesNotQualifyAsDrain) {
    ASSERT_TRUE(port.write(&app, bytes, sizeof(bytes), 2U));
    nx_request_settle(&app.transmit.base, NX_SUCCESS, 1U);
    EXPECT_FALSE(port.drain(&app, 2U));
    EXPECT_FALSE(app.sending);
}

TEST_F(ModbusUart, LateSettlementCannotMakeElapsedDrainSuccessful) {
    ASSERT_TRUE(port.write(&app, bytes, sizeof(bytes), 1U));
    ASSERT_EQ(nx_native_clock_advance(1U), NX_SUCCESS);
    nx_request_settle(&app.transmit.base, NX_SUCCESS, sizeof(bytes));
    EXPECT_FALSE(port.drain(&app, 1U));
    EXPECT_TRUE(port.abort_and_settle(&app, 2U));
    EXPECT_EQ(cancellations, 0U);
}
} /* namespace */
