/**
 * \file            control.c
 * \brief           Explicit Task Axis and IRQ current-drive composition
 * \author          Nexus Team
 * \version         1.0.0
 * \date            2026-11-24
 * \copyright       Copyright (c) 2026 Nexus Team
 */
#include "control.h"
#include "current_path.h"
#include "nexus/arch/atomic.h"
#include <math.h>
#include <stddef.h>

#define EXAMPLE_TWO_PI 6.28318530717958647693F

example_motor_drive_config_t example_motor_drive_reference(void) {
    const example_motor_drive_config_t selected = {
        .motor = {.pole_pairs = 7,
                  .clock_domain = 1,
                  .nominal_period_us = 1000,
                  .maximum_gap_us = 1100,
                  .maximum_angle_age_us = 100,
                  .maximum_prediction_us = 1100,
                  .kp_d = 2,
                  .ki_d = 100,
                  .kp_q = 2,
                  .ki_q = 100,
                  .current_limit_a = 3,
                  .phase_current_limit_a = 5,
                  .current_sum_tolerance_a = 0.2F,
                  .integral_limit_v = 12,
                  .minimum_bus_voltage_v = 10,
                  .maximum_bus_voltage_v = 30,
                  .maximum_modulation = 0.9F,
                  .minimum_duty = 0,
                  .anti_windup_per_s = 100},
        .axis = {.clock_domain = 1,
                 .maximum_step_us = 3000,
                 .maximum_feedback_age_us = 3000,
                 .stop_policy = NX_AXIS_HOLD_ZERO_VELOCITY},
        .axis_parameters = {.revision = 1,
                            .velocity_kp = 0.2F,
                            .velocity_ki = 2,
                            .tracking_rate_per_s = 0,
                            .integral_limit_a = 3,
                            .position_kp = 8,
                            .current_limit_a = 3,
                            .velocity_limit_rad_s = 50,
                            .acceleration_rad_s2 = 100,
                            .minimum_position_rad = -100,
                            .maximum_position_rad = 100,
                            .position_tolerance_rad = 0.005F,
                            .velocity_tolerance_rad_s = 0.05F,
                            .settling_us = 10000},
        .topology = NX_MODULATION_THREE_SHUNT,
        .phase_samples = 3,
        .current_zero_code = {2048, 2048, 2048},
        .current_a_per_code = {0.01F, 0.01F, 0.01F},
        .bus_v_per_code = 0.01F,
        .encoder_counts_per_turn = 4096,
        .initial_mode = NX_AXIS_CURRENT,
        .maximum_encoder_delta = 100,
        .maximum_scan_span_us = 4,
        .run_duration_us = 100000,
        .startup_budget_us = 10000,
        .reference_lifetime_us = 4000,
        .feedback_division = 1,
        .calibration_identity = 1,
        .expected_calibration_identity = 1,
        .calibration_revision = 1,
        .motor_revision = 1,
        .commissioned = false};
    return selected;
}

static nx_result_t failed(example_motor_drive_context_t* context,
                          nx_result_t reason) {
    if (context->fast.initialized) {
        /* IRQ owns Motor. The provider suppresses a rejected callback
         * before Task resumes. Only Task writes the reference inhibit. */
        (void)nx_motor_latch_fault(&context->fast.motor, reason);
    }
    return reason;
}

/* This F407 reference consumes the provider's effective commit boundary
 * (including shared-domain reservations). Its declared rearm budget also
 * covers final shadow release. No board-specific tick constant is inferred. */
static nx_result_t modulation_for(example_motor_drive_context_t* context,
                                  const nx_power_stage_state_t* stage) {
    const example_motor_drive_config_t* config = context->config;
    nx_modulation_config_t* selected = &context->modulation;
    *selected = (nx_modulation_config_t){
        .topology = config->topology,
        .alignment = stage->center_aligned ? NX_MODULATION_CENTER_ALIGNED
                                           : NX_MODULATION_EDGE_ALIGNED,
        .period_ticks = stage->period_ticks,
        .minimum_duty_ticks = stage->minimum_duty_ticks,
        .maximum_duty_ticks = stage->maximum_duty_ticks,
        .deadtime_ticks = stage->deadtime_ticks,
        .settling_ticks = stage->settling_ticks,
        .aperture_ticks = stage->aperture_ticks,
        .conversion_ticks = stage->conversion_ticks,
        .irq_ticks = stage->irq_ticks,
        .compute_ticks = stage->compute_ticks,
        .rearm_ticks = stage->rearm_ticks,
        .commit_before_ticks = stage->commit_before_ticks,
        .capture_begin_ticks = stage->capture_begin_ticks,
        .capture_end_ticks = stage->capture_end_ticks,
        .sensor_mask = stage->current_phase_mask,
        .samples_per_trigger = config->phase_samples};
    if (stage->center_aligned) {
        selected->minimum_duty_ticks += stage->minimum_duty_ticks & 1U;
        selected->maximum_duty_ticks &= ~UINT32_C(1);
    }
    if (nx_modulation_check(selected) != NX_SUCCESS ||
        stage->rearm_ticks >= stage->commit_before_ticks) {
        return NX_ERROR_INVALID;
    }
    selected->commit_before_ticks -= stage->rearm_ticks;
    if (stage->dc_link) {
        if (stage->center_aligned || stage->rearm_ticks == 0U) {
            return NX_ERROR_UNSUPPORTED;
        }
        /* The integer planner admits equality. Reserve one tick on both
         * sides of each active vector and between conversions. The extra
         * conversion tick is for spacing only, not a second ADC scan. */
        ++selected->deadtime_ticks;
        ++selected->aperture_ticks;
        ++selected->conversion_ticks;
        ++selected->commit_before_ticks;
        const uint32_t first = stage->irq_ticks + stage->rearm_ticks + 1U;
        if (first > selected->capture_begin_ticks) {
            selected->capture_begin_ticks = first;
        }
    } else {
        const uint32_t width = selected->maximum_duty_ticks;
        const uint32_t edge = stage->center_aligned ? width / 2U : width;
        const uint32_t first =
            edge + stage->deadtime_ticks + stage->settling_ticks + 1U;
        if (first > selected->capture_begin_ticks) {
            selected->capture_begin_ticks = first;
        }
        const uint32_t end = stage->capture_end_ticks != 0U
                                 ? stage->capture_end_ticks
                                 : stage->period_ticks;
        const uint64_t scan_end =
            (uint64_t)stage->trigger_ticks + stage->conversion_ticks;
        if (stage->trigger_ticks < selected->capture_begin_ticks ||
            scan_end >= end ||
            scan_end + stage->irq_ticks + stage->compute_ticks >=
                selected->commit_before_ticks) {
            return NX_ERROR_UNSUPPORTED;
        }
        /* The provider's aperture ends before the rising edge. The
         * modulator's slot includes extraction and rearming as well. */
        const uint32_t tail = stage->irq_ticks + stage->rearm_ticks;
        const uint32_t slot_end = end + tail - 1U;
        selected->capture_end_ticks =
            slot_end < stage->period_ticks ? slot_end : stage->period_ticks;
    }
    context->tick_hz = stage->tick_hz;
    context->scan_span_us = stage->scan_span_us;
    context->expected_trigger = stage->trigger_ticks;
    context->bus_available = stage->bus_available;
    context->encoder_available = stage->encoder_available;
    return nx_modulation_check(selected);
}

static void expect_capture(example_motor_drive_context_t* context,
                           const nx_power_stage_plan_t* plan) {
    context->expected_sequence = plan->sequence;
    context->expected_trigger = plan->trigger_ticks;
    context->expected_mask = plan->current_phase_mask;
}

static nx_result_t calculate(void* argument, const nx_power_stage_sample_t* raw,
                             nx_power_stage_plan_t* plan) {
    example_motor_drive_context_t* context = argument;
    const example_motor_drive_config_t* config = context->config;
    /* Warmup can bypass nx_drive_step. Observe Task withdrawal before
     * validating any capture or consuming an external observation. */
    const nx_result_t inhibited = (nx_result_t)nx_atomic_u32_load_acquire(
        &context->fast.references->inhibited);
    if (inhibited != NX_SUCCESS) {
        return failed(context, inhibited);
    }
    const bool anchored = context->expected_sequence != 0U;
    const uint32_t period = config->motor.nominal_period_us;
    if (raw->clock_epoch != context->fast.motor.config.clock_epoch ||
        raw->sequence != context->expected_sequence ||
        raw->trigger_ticks != context->expected_trigger ||
        raw->current_phase_mask != context->expected_mask ||
        raw->planned_apply_at < period ||
        raw->sample_at < context->cycle_start ||
        (anchored && raw->planned_apply_at - period != context->cycle_start) ||
        raw->sample_at !=
            raw->planned_apply_at - period +
                (uint64_t)raw->trigger_ticks * 1000000U / context->tick_hz ||
        raw->scan_span_us > config->maximum_scan_span_us ||
        (raw->bus_valid && !context->bus_available) ||
        (raw->encoder_valid && !context->encoder_available) ||
        (!raw->bus_valid && config->bus == NULL) ||
        (!raw->encoder_valid && config->rotor == NULL) ||
        raw->plan_sequence != raw->sequence || raw->sequence == UINT64_MAX ||
        raw->sample_at > raw->observed_at || raw->angle_at > raw->observed_at ||
        raw->observed_at >= raw->planned_apply_at) {
        return failed(context, NX_ERROR_STATE);
    }
    if (raw->planned_apply_at >= context->run_until ||
        (!anchored && raw->planned_apply_at >= context->startup_until)) {
        return failed(context, NX_ERROR_TIMEOUT);
    }
    float bus_voltage;
    if (config->bus != NULL) {
        const nx_result_t result = example_bus_take(
            config->bus, raw->observed_at, config->motor.clock_domain,
            raw->clock_epoch, config->bus_source_id,
            &context->scratch.work.measured);
        if (result != NX_SUCCESS) {
            return failed(context, result);
        }
        if (context->scratch.work.measured.valid_until <=
            raw->planned_apply_at) {
            return failed(context, NX_ERROR_TIMEOUT);
        }
        bus_voltage = context->scratch.work.measured.voltage_v;
    } else {
        bus_voltage = raw->bus_raw * config->bus_v_per_code;
    }
    if (!isfinite(bus_voltage) ||
        bus_voltage < config->motor.minimum_bus_voltage_v ||
        bus_voltage > config->motor.maximum_bus_voltage_v) {
        return failed(context, NX_ERROR_IO);
    }

    nx_result_t status =
        example_motor_path_sample(context, raw, &context->scratch.work.current);
    if (status != NX_SUCCESS) {
        return failed(context, status);
    }
    nx_motor_sample_t* sample = &context->scratch.sample;
    sample->bus_voltage_v = bus_voltage;
    sample->sample_time_us = raw->sample_at;
    sample->angle_time_us = raw->angle_at;
    sample->observed_at_us = raw->observed_at;
    sample->apply_time_us = raw->planned_apply_at;
    sample->sequence = raw->sequence;
    sample->clock_domain = config->motor.clock_domain;
    sample->clock_epoch = raw->clock_epoch;
    sample->valid = true;
    for (size_t i = 0; i < 3; ++i) {
        sample->phase_current_a[i] = context->scratch.work.current.phase_a[i];
    }
    float position;
    if (config->rotor != NULL) {
        status = example_rotor_take(
            config->rotor, raw->observed_at, config->motor.clock_domain,
            raw->clock_epoch, &context->scratch.work.rotor);
        if (status != NX_SUCCESS) {
            return failed(context, status);
        }
        sample->mechanical_angle_rad =
            context->scratch.work.rotor.mechanical_angle_rad;
        sample->mechanical_velocity_rad_s =
            context->scratch.work.rotor.mechanical_velocity_rad_s;
        sample->angle_time_us = context->scratch.work.rotor.angle_at;
        position = context->scratch.work.rotor.mechanical_position_rad;
    } else {
        const float scale =
            (config->encoder_reversed ? -EXAMPLE_TWO_PI : EXAMPLE_TWO_PI) /
            (float)config->encoder_counts_per_turn;
        if (anchored && (raw->angle_at <= context->last_angle_at ||
                         raw->angle_at - context->last_angle_at >
                             config->motor.maximum_gap_us)) {
            return failed(context, NX_ERROR_STATE);
        }

        const float dt =
            anchored
                ? (float)(raw->angle_at - context->last_angle_at) * 0.000001F
                : (float)config->motor.nominal_period_us * 0.000001F;
        status =
            nx_encoder_tracker_step(&context->encoder, raw->encoder_count,
                                    scale, dt, &context->scratch.work.encoder);
        if (status != NX_SUCCESS ||
            (anchored && !context->scratch.work.encoder.velocity_valid)) {
            return failed(context,
                          status == NX_SUCCESS ? NX_ERROR_STATE : status);
        }
        const int64_t within = context->scratch.work.encoder.position_counts %
                               (int64_t)config->encoder_counts_per_turn;
        sample->mechanical_angle_rad =
            config->initial_mechanical_angle_rad + (float)within * scale;
        sample->mechanical_velocity_rad_s =
            context->scratch.work.encoder.velocity;
        position = (float)context->scratch.work.encoder.position_counts * scale;
    }
    /* Feedback uses the same explicit bounded constant-velocity alignment as
     * commutation. The source observation retains its own time provenance. */
    const float alignment_s =
        sample->sample_time_us >= sample->angle_time_us
            ? (float)(sample->sample_time_us - sample->angle_time_us) *
                  0.000001F
            : -(float)(sample->angle_time_us - sample->sample_time_us) *
                  0.000001F;
    position += sample->mechanical_velocity_rad_s * alignment_s;
    nx_drive_output_t* output = &context->scratch.output;
    nx_power_stage_plan_t* next = &context->scratch.next;
    if (!anchored) {
        status =
            example_motor_path_initial(context, &context->modulation,
                                       &context->scratch.work.modulated, next);
        if (status != NX_SUCCESS) {
            return failed(context, status);
        }
    } else {
        status = nx_drive_step(&context->fast, sample, output);
        if (status != NX_SUCCESS) {
            return failed(context, status);
        }

        status = example_motor_path_plan(
            context, &context->modulation, output->stationary_voltage,
            sample->bus_voltage_v, &context->scratch.work.modulated, next);
        if (status != NX_SUCCESS) {
            return failed(context, status);
        }
        nx_motor_dq_t final;
        status =
            nx_motor_park(context->scratch.work.modulated.voltage,
                          output->voltage.output_electrical_angle_rad, &final);
        if (status == NX_SUCCESS) {
            status =
                nx_drive_track_voltage(&context->fast, raw->sequence, final);
        }
        if (status != NX_SUCCESS) {
            return failed(context, status);
        }
        output->voltage.planned_voltage = final;
        output->voltage.limited =
            output->voltage.limited || context->scratch.work.modulated.limited;
        context->last_plan = output->voltage;

        status = nx_drive_feedback_sample(&context->feedback_sampler, sample,
                                          position, output,
                                          &context->scratch.work.feedback);
        if (status == NX_SUCCESS) {
            status = nx_drive_feedback_publish(context->feedback,
                                               &context->scratch.work.feedback);
        }
        if (status != NX_SUCCESS && status != NX_ERROR_BUSY) {
            return failed(context, status);
        }
    }
    context->last_angle_at = sample->angle_time_us;
    context->cycle_start = raw->planned_apply_at;
    next->sequence = raw->sequence + 1;
    expect_capture(context, next);
    *plan = *next;
    return NX_SUCCESS;
}

static nx_result_t compute(void* argument, const nx_power_stage_sample_t* raw,
                           nx_power_stage_plan_t* plan) {
    example_motor_drive_context_t* context = argument;
    const nx_result_t status = calculate(argument, raw, plan);
    context->scratch.next.dc = NULL;
    example_motor_observation_publish(
        context->observations, raw, status == NX_SUCCESS ? plan : NULL, status);
    return status;
}

/** \brief Reject empty, wrapping or overlapping object ranges. */
static inline bool storage_disjoint(const void* first, size_t first_size,
                                    const void* second, size_t second_size) {
    const uintptr_t a = (uintptr_t)first;
    const uintptr_t b = (uintptr_t)second;
    if (first == NULL || second == NULL || first_size == 0 ||
        second_size == 0 || first_size - 1U > UINTPTR_MAX - a ||
        second_size - 1U > UINTPTR_MAX - b) {
        return false;
    }
    return a > b ? a - b >= second_size : b - a >= first_size;
}

nx_result_t
example_motor_drive_initialize(example_motor_drive_t* drive,
                               const nx_power_stage_t* port,
                               const example_motor_drive_config_t* config) {
    if (!storage_disjoint(drive, sizeof(*drive), port, sizeof(*port)) ||
        !storage_disjoint(drive, sizeof(*drive), config, sizeof(*config)) ||
        (config->rotor != NULL &&
         !storage_disjoint(drive, sizeof(*drive), config->rotor,
                           sizeof(*config->rotor))) ||
        (config->bus != NULL &&
         !storage_disjoint(drive, sizeof(*drive), config->bus,
                           sizeof(*config->bus))) ||
        !isfinite(config->bus_v_per_code) || config->bus_v_per_code <= 0 ||
        config->encoder_counts_per_turn < 2 ||
        !isfinite(config->initial_mechanical_angle_rad) ||
        fabsf(config->initial_mechanical_angle_rad) > 3.141592653589793F ||
        !isfinite(config->id_a) || !isfinite(config->iq_a) ||
        config->motor.nominal_period_us == 0 ||
        config->maximum_scan_span_us == 0 || config->run_duration_us == 0 ||
        config->startup_budget_us == 0 || config->feedback_division == 0 ||
        config->reference_lifetime_us == 0 || config->motor_revision == 0 ||
        ((config->bus == NULL) != (config->bus_source_id == 0)) ||
        config->axis.clock_domain != config->motor.clock_domain ||
        (config->initial_mode != NX_AXIS_CURRENT &&
         config->initial_mode != NX_AXIS_VELOCITY &&
         config->initial_mode != NX_AXIS_POSITION) ||
        !isfinite(config->initial_position_rad) ||
        !isfinite(config->initial_velocity_rad_s) ||
        (config->initial_mode == NX_AXIS_POSITION &&
         (config->initial_velocity_rad_s != 0 ||
          config->initial_position_rad <
              config->axis_parameters.minimum_position_rad ||
          config->initial_position_rad >
              config->axis_parameters.maximum_position_rad)) ||
        (config->initial_mode == NX_AXIS_VELOCITY &&
         fabsf(config->initial_velocity_rad_s) >
             config->axis_parameters.velocity_limit_rad_s) ||
        config->calibration_revision == 0 ||
        config->calibration_identity == 0 ||
        config->calibration_identity != config->expected_calibration_identity ||
        (uint64_t)config->startup_budget_us + config->motor.nominal_period_us >=
            config->run_duration_us) {
        return NX_ERROR_INVALID;
    }
    /* The finite local-reference example never silently converts unbounded
     * multi-turn counts to f32. Keep half the exact integer range as margin;
     * long-running products must explicitly re-reference after joined stop. */
    const uint64_t cycles = ((uint64_t)config->run_duration_us +
                             config->motor.nominal_period_us - 1) /
                            config->motor.nominal_period_us;
    if (config->rotor == NULL &&
        cycles * config->maximum_encoder_delta > UINT64_C(8388608)) {
        return NX_ERROR_INVALID;
    }
    if (drive->borrowed ||
        (drive->initialized &&
         nx_atomic_u32_load_acquire(&drive->observations.published) !=
             nx_atomic_u32_load_acquire(&drive->observations.consumed))) {
        return NX_ERROR_STATE;
    }
    nx_current_calibration_t calibration = {0};
    calibration.identity = config->calibration_identity;
    calibration.revision = config->calibration_revision;
    calibration.maximum_code = 4095;
    calibration.maximum_skew_ticks = UINT32_MAX;
    calibration.maximum_current_a = config->motor.phase_current_limit_a;
    calibration.maximum_sum_a = config->motor.current_sum_tolerance_a;
    for (size_t i = 0; i < 3; ++i) {
        calibration.zero_code[i] = config->current_zero_code[i];
        calibration.a_per_code[i] = fabsf(config->current_a_per_code[i]);
        calibration.direction[i] = config->current_a_per_code[i] == 0  ? 0
                                   : config->current_a_per_code[i] < 0 ? -1
                                                                       : 1;
    }
    nx_result_t status = nx_current_calibration_check(&calibration);
    if (status == NX_SUCCESS) {
        nx_motor_config_t profile = config->motor;
        profile.clock_epoch = 1;
        nx_motor_t probe = {0};
        status = nx_motor_initialize(&probe, &profile);
    }
    if (status == NX_SUCCESS) {
        nx_axis_t axis_probe;
        nx_axis_config_t axis_profile = config->axis;
        axis_profile.epoch = 1;
        status = nx_axis_initialize(&axis_probe, &axis_profile,
                                    &config->axis_parameters);
    }
    nx_encoder_tracker_t encoder;
    if (status != NX_SUCCESS ||
        hypotf(config->id_a, config->iq_a) > config->motor.current_limit_a ||
        nx_encoder_tracker_init(&encoder, 65536, config->maximum_encoder_delta,
                                0) != NX_SUCCESS) {
        return NX_ERROR_INVALID;
    }
    /* Every fallible check precedes the first write. Initialize the joined
     * owner in place so its queues and observations never occupy the MSP. */
    *drive = (example_motor_drive_t){0};
    drive->port = port;
    drive->config = *config;
    nx_request_initialize(&drive->session.base);
    drive->context.calibration = calibration;
    drive->context.encoder = encoder;
    drive->context.config = &drive->config;
    drive->context.observations = &drive->observations;
    drive->context.feedback = &drive->feedback;
    drive->initialized = true;
    return NX_SUCCESS;
}

static nx_result_t publish(example_motor_drive_t* drive, nx_time_us_t now,
                           float iq, uint32_t command, nx_time_us_t receipt,
                           bool bootstrap) {
    if (drive->reference_generation == UINT32_MAX) {
        return NX_ERROR_EXHAUSTED;
    }
    nx_time_us_t expiry;
    if (bootstrap) {
        /* Before admission only. The IRQ owns context thereafter. */
        expiry = drive->context.startup_until;
    } else {
        nx_result_t status = nx_deadline_finite_after(
            now, drive->config.reference_lifetime_us, &expiry);
        if (status != NX_SUCCESS) {
            return status;
        }
        if (expiry > drive->authorized_until) {
            expiry = drive->authorized_until;
        }
        if (drive->axis_output.state == NX_AXIS_RUNNING &&
            expiry > drive->axis.command.valid_until) {
            expiry = drive->axis.command.valid_until;
        }
        if (drive->limits_active && expiry > drive->limits.valid_until) {
            expiry = drive->limits.valid_until;
        }
    }
    const nx_drive_reference_t reference = {
        .current = {bootstrap ? 0 : drive->config.id_a, iq, expiry},
        .clock_domain = drive->config.motor.clock_domain,
        .epoch = drive->references.epoch,
        .generation = drive->reference_generation + 1,
        .parameters_revision = drive->config.motor_revision,
        .command_sequence = command,
        .received_at = receipt};
    const nx_result_t status =
        nx_drive_reference_publish(&drive->references, &reference);
    if (status == NX_SUCCESS) {
        ++drive->reference_generation;
        if (!bootstrap && expiry > drive->last_reference_until) {
            drive->last_reference_until = expiry;
        }
    }
    return status;
}

nx_result_t example_motor_drive_start(example_motor_drive_t* drive,
                                      nx_time_us_t now) {
    if (drive == NULL || !drive->initialized) {
        return NX_ERROR_INVALID;
    }
    if (drive->borrowed || drive->stopping || drive->primary != NX_SUCCESS ||
        nx_atomic_u32_load_acquire(&drive->observations.published) !=
            nx_atomic_u32_load_acquire(&drive->observations.consumed) ||
        !drive->config.commissioned) {
        return NX_ERROR_STATE;
    }
    const example_motor_drive_config_t* config = &drive->config;
    nx_time_us_t startup, end;
    nx_result_t status =
        nx_deadline_finite_after(now, config->startup_budget_us, &startup);
    if (status == NX_SUCCESS) {
        status = nx_deadline_finite_after(now, config->run_duration_us, &end);
    }
    nx_power_stage_state_t* facts = &drive->task_scratch;
    if (status == NX_SUCCESS) {
        status = nx_power_stage_state(drive->port, facts);
    }
    if (status != NX_SUCCESS) {
        return status;
    }
    if (facts->running || facts->quarantined || facts->fault != NX_SUCCESS ||
        facts->clock_epoch == 0 ||
        (!facts->bus_available && config->bus == NULL) ||
        (config->motor.clock_epoch != 0 &&
         config->motor.clock_epoch != facts->clock_epoch) ||
        (config->axis.epoch != 0 && config->axis.epoch != facts->clock_epoch) ||
        (!facts->encoder_available && config->rotor == NULL) ||
        facts->period_ticks == 0 || facts->period_ticks > UINT16_MAX ||
        facts->tick_hz == 0 ||
        facts->minimum_duty_ticks >= facts->maximum_duty_ticks ||
        facts->maximum_duty_ticks >= facts->period_ticks ||
        facts->scan_span_us > config->maximum_scan_span_us ||
        (uint64_t)facts->period_ticks * 1000000 !=
            (uint64_t)facts->tick_hz * config->motor.nominal_period_us) {
        return NX_ERROR_STATE;
    }
    status = example_motor_path_validate(config, facts);
    if (status == NX_SUCCESS) {
        status = modulation_for(&drive->context, facts);
    }
    if (status != NX_SUCCESS) {
        return status;
    }
    nx_motor_config_t motor = config->motor;
    motor.clock_epoch = facts->clock_epoch;
    nx_axis_config_t axis = config->axis;
    axis.clock_domain = motor.clock_domain;
    axis.epoch = facts->clock_epoch;
    status = nx_drive_references_initialize(
        &drive->references, drive->reference_slots, 4, motor.clock_domain,
        facts->clock_epoch);
    if (status == NX_SUCCESS) {
        status = nx_drive_feedback_initialize(
            &drive->feedback, drive->feedback_slots, 4, motor.clock_domain,
            facts->clock_epoch);
    }
    if (status == NX_SUCCESS) {
        status =
            nx_drive_initialize(&drive->context.fast, &motor,
                                &drive->references, config->motor_revision);
    }
    if (status == NX_SUCCESS) {
        status =
            nx_axis_initialize(&drive->axis, &axis, &config->axis_parameters);
    }
    if (status == NX_SUCCESS) {
        status = nx_drive_feedback_sampler_initialize(
            &drive->context.feedback_sampler, motor.clock_domain,
            facts->clock_epoch, config->feedback_division,
            config->motor.maximum_gap_us);
    }
    if (status != NX_SUCCESS) {
        return status;
    }
    const uint64_t skew =
        ((uint64_t)config->maximum_scan_span_us * facts->tick_hz + 999999) /
        1000000;
    if (skew > UINT32_MAX) {
        return NX_ERROR_INVALID;
    }
    drive->context.calibration.maximum_skew_ticks = (uint32_t)skew;
    drive->context.run_until = end;
    drive->authorized_until = end;
    drive->context.startup_until = startup;
    drive->reference_generation = 0;
    status = publish(drive, now, 0, 0, now, true);
    nx_power_stage_plan_t initial = {0};
    if (status == NX_SUCCESS) {
        status = example_motor_path_initial(
            &drive->context, &drive->context.modulation,
            &drive->context.scratch.work.modulated, &initial);
    }
    if (status == NX_SUCCESS) {
        drive->context.cycle_start = now;
        expect_capture(&drive->context, &initial);
        status = nx_power_stage_prepare(&drive->session, &initial, compute,
                                        &drive->context, sizeof(drive->context),
                                        startup);
    }
    if (status == NX_SUCCESS) {
        status = nx_power_stage_start(drive->port, &drive->session);
    }
    if (status == NX_SUCCESS) {
        drive->borrowed = true;
        drive->run_until = end - config->motor.nominal_period_us;
    }
    return status;
}

/* A provider can latch an IRQ fault before its Task joins the loan. */
static nx_result_t active(example_motor_drive_t* drive, nx_time_us_t now) {
    if (!drive->borrowed || drive->stopping || drive->primary != NX_SUCCESS ||
        nx_request_state(&drive->session.base) != NX_REQUEST_ACTIVE) {
        return NX_ERROR_BUSY;
    }
    const nx_result_t inhibited =
        (nx_result_t)nx_atomic_u32_load_acquire(&drive->references.inhibited);
    if (inhibited != NX_SUCCESS) {
        return inhibited;
    }
    nx_power_stage_state_t* facts = &drive->task_scratch;
    const nx_result_t status = nx_power_stage_state(drive->port, facts);
    if (status == NX_SUCCESS && facts->fault != NX_SUCCESS) {
        return facts->fault;
    }
    if (now >= drive->run_until ||
        (drive->limits_active && now >= drive->limits.valid_until)) {
        return NX_ERROR_TIMEOUT;
    }
    if (status != NX_SUCCESS) {
        return status;
    }
    if (facts->clock_epoch != drive->references.epoch) {
        return NX_ERROR_STATE;
    }
    return facts->running && !facts->quarantined ? NX_SUCCESS : NX_ERROR_BUSY;
}

nx_result_t example_motor_drive_accept(example_motor_drive_t* drive,
                                       const nx_axis_command_t* command,
                                       nx_time_us_t now) {
    if (drive == NULL || command == NULL || !drive->initialized) {
        return NX_ERROR_INVALID;
    }
    if (drive->axis.state == NX_AXIS_DISABLED) {
        return NX_ERROR_BUSY;
    }
    nx_result_t status = active(drive, now);
    if (status != NX_SUCCESS) {
        return status;
    }
    return nx_axis_accept(&drive->axis, command, now);
}

nx_result_t
example_motor_drive_set_limits(example_motor_drive_t* drive,
                               const example_motor_drive_limits_t* limits,
                               nx_time_us_t now) {
    if (drive == NULL || limits == NULL || !drive->initialized ||
        !isfinite(limits->current.minimum_current_a) ||
        !isfinite(limits->current.maximum_current_a) ||
        limits->current.minimum_current_a > 0 ||
        limits->current.maximum_current_a < 0 || limits->revision == 0 ||
        limits->sampled_at > now || limits->valid_until == UINT64_MAX) {
        return NX_ERROR_INVALID;
    }
    if (limits->valid_until <= now) {
        return NX_ERROR_TIMEOUT;
    }
    nx_result_t status = active(drive, now);
    if (status != NX_SUCCESS) {
        return status;
    }
    if (limits->clock_domain != drive->references.clock_domain ||
        limits->epoch != drive->references.epoch) {
        return NX_ERROR_INVALID;
    }
    const float available =
        sqrtf(fmaxf(0, drive->config.motor.current_limit_a *
                               drive->config.motor.current_limit_a -
                           drive->config.id_a * drive->config.id_a));
    if (limits->current.minimum_current_a < -available ||
        limits->current.maximum_current_a > available ||
        (drive->limits_active &&
         (limits->revision <= drive->limits.revision ||
          limits->sampled_at < drive->limits.sampled_at))) {
        return NX_ERROR_INVALID;
    }
    if (!drive->have_feedback ||
        drive->last_feedback.reference_generation <= 1 ||
        limits->valid_until < drive->last_reference_until) {
        return NX_ERROR_BUSY;
    }
    drive->limits = *limits;
    drive->limits_active = true;
    return NX_SUCCESS;
}

static nx_result_t settled(example_motor_drive_t* drive) {
    nx_result_t final;
    size_t transferred;
    if (nx_request_result(&drive->session.base, &final, &transferred) !=
        NX_SUCCESS) {
        return NX_ERROR_BUSY;
    }
    (void)transferred;
    drive->borrowed = false;
    /* Only SETTLED releases Motor. Its independent latch preserves a
     * callback failure even when Task could not read the provider state.
     * A callback after Task withdrawal sees the published inhibit first. */
    const nx_result_t fast = drive->context.fast.motor.fault;
    if (fast != NX_SUCCESS && fast != NX_ERROR_CANCELLED) {
        drive->primary = fast;
    } else if (drive->primary == NX_SUCCESS) {
        const nx_result_t inhibited = (nx_result_t)nx_atomic_u32_load_acquire(
            &drive->references.inhibited);
        if (final != NX_SUCCESS && final != NX_ERROR_CANCELLED) {
            drive->primary = final;
        } else if (inhibited != NX_SUCCESS) {
            drive->primary = inhibited;
        } else {
            drive->primary = fast != NX_SUCCESS ? fast : final;
        }
    }
    return drive->primary;
}

nx_result_t example_motor_drive_stop(example_motor_drive_t* drive) {
    if (drive == NULL || !drive->initialized) {
        return NX_ERROR_INVALID;
    }
    if (!drive->borrowed) {
        return NX_ERROR_STATE;
    }
    if (nx_request_state(&drive->session.base) == NX_REQUEST_SETTLED) {
        return settled(drive);
    }
    drive->stopping = true;
    const nx_result_t status = nx_power_stage_stop(drive->port);
    if (status != NX_SUCCESS && status != NX_ERROR_BUSY &&
        drive->primary == NX_SUCCESS) {
        /* A failed withdrawal may follow an IRQ rejection. Only the
         * provider snapshot can expose that earlier cause during quarantine. */
        nx_power_stage_state_t* facts = &drive->task_scratch;
        if (nx_power_stage_state(drive->port, facts) == NX_SUCCESS &&
            facts->fault != NX_SUCCESS && facts->fault != NX_ERROR_CANCELLED) {
            drive->primary = facts->fault;
        } else if (nx_atomic_u32_load_acquire(&drive->references.inhibited) ==
                   NX_SUCCESS) {
            drive->primary = status;
        }
    }
    if (nx_request_state(&drive->session.base) == NX_REQUEST_SETTLED) {
        return settled(drive);
    }
    (void)nx_power_stage_service(drive->port);
    return nx_request_state(&drive->session.base) == NX_REQUEST_SETTLED
               ? settled(drive)
               : NX_ERROR_BUSY;
}

static nx_result_t outer_step(example_motor_drive_t* drive, nx_time_us_t now) {
    nx_result_t status =
        nx_drive_feedback_take(&drive->feedback, &drive->last_feedback);
    if (status == NX_ERROR_EMPTY) {
        return NX_SUCCESS;
    }
    if (status != NX_SUCCESS) {
        return status;
    }
    drive->have_feedback = true;
    if (drive->axis.state == NX_AXIS_DISABLED) {
        status =
            nx_axis_enable(&drive->axis, &drive->last_feedback.mechanical, now);
        if (status != NX_SUCCESS) {
            return status;
        }
        const example_motor_drive_config_t* config = &drive->config;
        const nx_axis_command_t initial = {
            .mode = config->initial_mode,
            .clock_domain = drive->axis.config.clock_domain,
            .epoch = drive->axis.config.epoch,
            .sequence = 1,
            .received_at = drive->axis.last_step,
            .valid_until = drive->authorized_until,
            .position_rad = config->initial_position_rad,
            .velocity_rad_s = config->initial_velocity_rad_s,
            .current_a = config->iq_a};
        status = nx_axis_accept(&drive->axis, &initial, now);
        if (status == NX_SUCCESS &&
            config->topology != NX_MODULATION_SINGLE_SHUNT) {
            status = publish(drive, now, 0, 0, now, false);
        }
        return status;
    }
    const uint64_t stop_guard = (uint64_t)drive->config.axis.maximum_step_us +
                                drive->config.motor.nominal_period_us;
    const nx_axis_command_t* authority = drive->axis.command_pending
                                             ? &drive->axis.pending_command
                                             : &drive->axis.command;
    if ((drive->axis.command_pending || drive->axis.command_live) &&
        (authority->valid_until <= now ||
         authority->valid_until - now <= stop_guard)) {
        status = nx_axis_request_stop(&drive->axis);
        if (status != NX_SUCCESS) {
            return status;
        }
    }
    const float current_limit =
        sqrtf(fmaxf(0, drive->config.motor.current_limit_a *
                               drive->config.motor.current_limit_a -
                           drive->config.id_a * drive->config.id_a));
    nx_axis_limits_t limits = {-current_limit, current_limit};
    if (drive->limits_active) {
        limits = drive->limits.current;
    }
    const float dt = (float)(now - drive->axis.last_step) * 0.000001F;
    status = nx_axis_step(&drive->axis, &drive->last_feedback.mechanical,
                          &limits, now, dt, &drive->axis_output);
    if (status != NX_SUCCESS) {
        return status;
    }
    if (drive->axis_output.state == NX_AXIS_READY) {
        drive->stopping = true;
        return NX_SUCCESS;
    }
    const bool local_stop = drive->axis_output.state == NX_AXIS_STOPPING ||
                            drive->axis_output.state == NX_AXIS_HOLDING;
    const nx_time_us_t receipt =
        local_stop ? now : drive->axis.command.received_at;
    return publish(drive, now, drive->axis_output.current_a,
                   drive->axis_output.command_sequence, receipt, false);
}

nx_result_t example_motor_drive_step(example_motor_drive_t* drive,
                                     nx_time_us_t now) {
    if (drive == NULL || !drive->initialized) {
        return NX_ERROR_INVALID;
    }
    if (!drive->borrowed) {
        return NX_ERROR_STATE;
    }
    if (nx_request_state(&drive->session.base) == NX_REQUEST_SETTLED) {
        return settled(drive);
    }
    if (drive->stopping || now >= drive->run_until) {
        return example_motor_drive_stop(drive);
    }
    nx_result_t status = nx_power_stage_service(drive->port);
    if (status == NX_SUCCESS || status == NX_ERROR_BUSY) {
        status = active(drive, now);
        if (status == NX_SUCCESS) {
            status = outer_step(drive, now);
        }
    }
    if (nx_request_state(&drive->session.base) == NX_REQUEST_SETTLED) {
        return settled(drive);
    }
    if (drive->stopping) {
        return example_motor_drive_stop(drive);
    }
    if (status != NX_SUCCESS && status != NX_ERROR_BUSY) {
        /* A published inhibit can follow a failed callback or submission.
         * Leave it in the queue for settled() to reconcile after return of
         * the loan. Only a new Task failure is latched here. */
        if (drive->primary == NX_SUCCESS &&
            nx_atomic_u32_load_acquire(&drive->references.inhibited) ==
                NX_SUCCESS) {
            drive->primary = status;
            (void)nx_drive_inhibit(&drive->references, status);
        }
        return example_motor_drive_stop(drive);
    }
    return NX_ERROR_BUSY;
}
