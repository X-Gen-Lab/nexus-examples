/**
 * \file            provider_test.cpp
 * \brief           Actual F407 provider and public motor application
 * integration \author          Nexus Team \version         1.0.0 \date
 * 2026-11-25 \copyright       Copyright (c) 2026 Nexus Team
 */
#include "control.h"
#include "provider_model.h"
#include <gtest/gtest.h>

namespace {
class MotorProvider : public testing::Test {
  protected:
    example_test::ProviderModel hardware;
    example_motor_drive_t drive = {};
    void SetUp() override {
        ASSERT_EQ(
            nx_stm32_power_stage_prepare(&hardware.owner, &hardware.config),
            NX_SUCCESS);
        auto config = example_motor_drive_reference();
        config.commissioned = true;
        config.iq_a = 0.5F;
        ASSERT_EQ(
            example_motor_drive_initialize(&drive, &hardware.port, &config),
            NX_SUCCESS);
        ASSERT_EQ(example_motor_drive_start(&drive, hardware.now), NX_SUCCESS);
        hardware.now = 4;
        EXPECT_EQ(example_motor_drive_step(&drive, hardware.now),
                  NX_ERROR_BUSY);
        ASSERT_TRUE(hardware.owner.running);
    }
    void TearDown() override {
        hardware.refused = nullptr;
        if (drive.borrowed) {
            (void)example_motor_drive_stop(&drive);
        }
        EXPECT_EQ(nx_stm32_power_stage_close(&hardware.owner), NX_SUCCESS);
    }
};

TEST_F(MotorProvider,
       RealCaptureAlgorithmsAndCompleteSubmissionReachSettlement) {
    for (unsigned i = 0; i < 6; ++i) {
        hardware.capture();
        ASSERT_EQ(hardware.owner.completed_cycles, 1U + i)
            << "provider fault=" << hardware.owner.fault
            << " motor fault=" << drive.context.fast.motor.fault;
        EXPECT_EQ(example_motor_drive_step(&drive, hardware.now),
                  NX_ERROR_BUSY);
    }
    EXPECT_TRUE(drive.have_feedback);
    EXPECT_GT(drive.reference_generation, 2U);
    EXPECT_GT(drive.context.last_plan.planned_voltage.q, 0);
    EXPECT_FALSE(drive.context.fast.motor.track_pending);
    EXPECT_EQ(hardware.timer.CCR1, hardware.owner.pwm.duties[0]);
    EXPECT_EQ(hardware.timer.CCR2, hardware.owner.pwm.duties[1]);
    EXPECT_EQ(hardware.timer.CCR3, hardware.owner.pwm.duties[2]);
    EXPECT_EQ(hardware.timer.CCR4, hardware.owner.staged_trigger_ticks);
    EXPECT_EQ(example_motor_drive_stop(&drive), NX_ERROR_CANCELLED);
    EXPECT_FALSE(drive.borrowed);
    EXPECT_EQ(nx_request_state(&drive.session.base), NX_REQUEST_SETTLED);
    EXPECT_EQ(drive.session.base.result, NX_ERROR_CANCELLED);
    EXPECT_EQ(hardware.timer.BDTR & TIM_BDTR_MOE, 0U);
    EXPECT_EQ(hardware.enabled[ADC_IRQn], 0U);
}

TEST_F(MotorProvider,
       ActualAdcFaultInhibitsThenTaskWithdrawsTheOriginalSession) {
    hardware.capture();
    ASSERT_EQ(hardware.owner.completed_cycles, 1U);
    EXPECT_EQ(example_motor_drive_step(&drive, hardware.now), NX_ERROR_BUSY);
    hardware.phase_code[0] = 4095;
    hardware.capture();
    EXPECT_EQ(hardware.timer.BDTR & TIM_BDTR_MOE, 0U);
    EXPECT_TRUE(drive.borrowed);
    EXPECT_NE(nx_request_state(&drive.session.base), NX_REQUEST_SETTLED);
    EXPECT_NE(example_motor_drive_step(&drive, hardware.now), NX_ERROR_BUSY);
    EXPECT_FALSE(drive.borrowed);
    EXPECT_EQ(nx_request_state(&drive.session.base), NX_REQUEST_SETTLED);
    EXPECT_NE(drive.primary, NX_SUCCESS);
}

TEST_F(MotorProvider, TaskInhibitBeforeFirstAdcAlreadyBlocksSubmission) {
    ASSERT_EQ(nx_drive_inhibit(&drive.references, NX_ERROR_CANCELLED),
              NX_SUCCESS);
    hardware.capture();
    nx_power_stage_state_t state{};
    ASSERT_EQ(nx_power_stage_state(&hardware.port, &state), NX_SUCCESS);
    EXPECT_EQ(state.fault, NX_ERROR_CANCELLED);
    EXPECT_FALSE(state.running);
    EXPECT_EQ(state.completed_cycles, 0U);
    EXPECT_EQ(hardware.owner.staged_sequence, 0U);
    EXPECT_EQ(hardware.timer.BDTR & TIM_BDTR_MOE, 0U);
    EXPECT_TRUE(drive.borrowed);
    EXPECT_EQ(example_motor_drive_stop(&drive), NX_ERROR_CANCELLED);
    EXPECT_FALSE(drive.borrowed);
}

TEST_F(MotorProvider, AdcIrqRejectsBeforeTaskWithoutWritingItsInhibit) {
    for (unsigned cycle = 0; cycle < 6; ++cycle) {
        hardware.capture();
        ASSERT_EQ(example_motor_drive_step(&drive, hardware.now),
                  NX_ERROR_BUSY);
    }
    ASSERT_EQ(drive.axis_output.state, NX_AXIS_RUNNING);
    const auto generation = drive.reference_generation;
    const auto expiry = drive.last_reference_until;
    hardware.phase_code[0] = 4095;
    hardware.capture();
    ASSERT_EQ(nx_request_state(&drive.session.base), NX_REQUEST_ACTIVE);
    nx_power_stage_state_t state{};
    ASSERT_EQ(nx_power_stage_state(&hardware.port, &state), NX_SUCCESS);
    ASSERT_NE(state.fault, NX_SUCCESS);
    EXPECT_FALSE(state.running);
    EXPECT_EQ(hardware.timer.BDTR & TIM_BDTR_MOE, 0U);
    EXPECT_EQ(drive.references.inhibited, static_cast<uint32_t>(NX_SUCCESS));

    nx_axis_command_t command{};
    command.mode = NX_AXIS_CURRENT;
    command.clock_domain = drive.references.clock_domain;
    command.epoch = drive.references.epoch;
    command.sequence = 2;
    command.received_at = hardware.now;
    command.valid_until = hardware.now + 10000;
    command.current_a = 0.5F;
    EXPECT_NE(example_motor_drive_accept(&drive, &command, hardware.now),
              NX_SUCCESS);
    EXPECT_FALSE(drive.axis.command_pending);
    example_motor_drive_limits_t limits{};
    limits.current = {-1, 1};
    limits.sampled_at = hardware.now;
    limits.valid_until = command.valid_until;
    limits.clock_domain = command.clock_domain;
    limits.epoch = command.epoch;
    limits.revision = 1;
    EXPECT_NE(example_motor_drive_set_limits(&drive, &limits, hardware.now),
              NX_SUCCESS);
    EXPECT_FALSE(drive.limits_active);
    EXPECT_EQ(example_motor_drive_step(&drive, hardware.now), state.fault);
    EXPECT_FALSE(drive.borrowed);
    EXPECT_EQ(drive.reference_generation, generation);
    EXPECT_EQ(drive.last_reference_until, expiry);
    EXPECT_EQ(drive.context.fast.motor.fault, state.fault);
}

TEST_F(MotorProvider, TaskCancellationCannotObscureAFailedHardwareSubmission) {
    hardware.capture();
    ASSERT_EQ(hardware.owner.completed_cycles, 1U);
    ASSERT_EQ(example_motor_drive_step(&drive, hardware.now), NX_ERROR_BUSY);
    hardware.refused = &hardware.timer.CCR4;
    hardware.capture();
    hardware.refused = nullptr;
    nx_power_stage_state_t fault{};
    ASSERT_EQ(nx_power_stage_state(&hardware.port, &fault), NX_SUCCESS);
    ASSERT_NE(fault.fault, NX_SUCCESS);
    ASSERT_NE(fault.fault, NX_ERROR_CANCELLED);
    ASSERT_EQ(nx_drive_inhibit(&drive.references, NX_ERROR_CANCELLED),
              NX_SUCCESS);
    EXPECT_EQ(example_motor_drive_stop(&drive), fault.fault);
    EXPECT_FALSE(drive.borrowed);
    EXPECT_EQ(drive.context.fast.motor.fault, NX_SUCCESS);
    EXPECT_EQ(drive.session.base.result, fault.fault);
}

TEST_F(MotorProvider, FailedShadowWriteDoesNotCompleteTheCandidateCycle) {
    hardware.capture();
    ASSERT_EQ(hardware.owner.completed_cycles, 1U);
    ASSERT_EQ(example_motor_drive_step(&drive, hardware.now), NX_ERROR_BUSY);
    const auto generation = drive.reference_generation;
    const auto consumed = drive.feedback.consumed;
    const auto previous_trigger = hardware.owner.staged_trigger_ticks;
    hardware.refused = &hardware.timer.CCR4;
    hardware.capture();
    EXPECT_EQ(hardware.owner.completed_cycles, 1U);
    EXPECT_EQ(hardware.owner.staged_trigger_ticks, previous_trigger);
    EXPECT_EQ(hardware.timer.BDTR & TIM_BDTR_MOE, 0U);
    hardware.refused = nullptr;
    EXPECT_NE(example_motor_drive_step(&drive, hardware.now), NX_ERROR_BUSY);
    EXPECT_EQ(drive.reference_generation, generation);
    EXPECT_EQ(drive.feedback.consumed, consumed);
    EXPECT_EQ(nx_request_state(&drive.session.base), NX_REQUEST_SETTLED);
    EXPECT_FALSE(drive.borrowed);
    EXPECT_NE(drive.primary, NX_SUCCESS);
}

TEST_F(MotorProvider,
       RefusedOutputWithdrawalRetainsTheActualContextUntilRetry) {
    hardware.capture();
    ASSERT_EQ(hardware.owner.completed_cycles, 1U);
    hardware.refused = &hardware.timer.BDTR;
    EXPECT_EQ(example_motor_drive_stop(&drive), NX_ERROR_BUSY);
    EXPECT_TRUE(drive.borrowed);
    EXPECT_EQ(nx_request_state(&drive.session.base), NX_REQUEST_QUARANTINED);
    EXPECT_EQ(hardware.owner.active, &drive.session);
    EXPECT_EQ(drive.session.context, &drive.context);
    hardware.refused = nullptr;
    EXPECT_EQ(example_motor_drive_step(&drive, hardware.now),
              NX_ERROR_CANCELLED);
    EXPECT_FALSE(drive.borrowed);
    EXPECT_EQ(hardware.owner.active, nullptr);
    EXPECT_EQ(nx_request_state(&drive.session.base), NX_REQUEST_SETTLED);
    EXPECT_EQ(hardware.timer.BDTR & TIM_BDTR_MOE, 0U);
}
} /* namespace */
