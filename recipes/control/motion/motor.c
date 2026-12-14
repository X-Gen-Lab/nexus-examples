/**
 * \file            motor.c
 * \brief           Explicit-time f32 sensored current control calculations
 * \author          Nexus Team
 * \version         1.0.0
 * \date            2026-11-24
 * \copyright       Copyright (c) 2026 Nexus Team
 */
#include "motion/motor.h"
#include <math.h>

#define MC_MOTOR_PI        3.14159265358979323846f
#define MC_MOTOR_TWO_PI    6.28318530717958647692f
#define MC_MOTOR_INV_SQRT3 0.57735026918962576451f

static bool overlaps(const void* first, size_t first_size, const void* second,
                     size_t second_size) {
    const uintptr_t a = (uintptr_t)first;
    const uintptr_t b = (uintptr_t)second;
    if (first_size > UINTPTR_MAX - a || second_size > UINTPTR_MAX - b) {
        return true;
    }
    return a < b + second_size && b < a + first_size;
}

static float bounded(float value, float limit) {
    return fminf(fmaxf(value, -limit), limit);
}

static float wrap_angle(float angle) {
    float result = fmodf(angle, MC_MOTOR_TWO_PI);
    if (result >= MC_MOTOR_PI) {
        result -= MC_MOTOR_TWO_PI;
    } else if (result < -MC_MOTOR_PI) {
        result += MC_MOTOR_TWO_PI;
    }
    return result;
}

static bool finite_dq(mc_motor_dq_t value) {
    return isfinite(value.d) && isfinite(value.q);
}

static bool valid_config(const mc_motor_config_t* c) {
    return c != NULL && c->pole_pairs > 0 && c->pole_pairs <= 65535 &&
           c->clock_domain != 0 && c->clock_epoch != 0 &&
           c->nominal_period_us > 0 &&
           c->maximum_gap_us >= c->nominal_period_us &&
           isfinite(c->electrical_offset_rad) && isfinite(c->kp_d) &&
           c->kp_d >= 0 && isfinite(c->ki_d) && c->ki_d >= 0 &&
           isfinite(c->kp_q) && c->kp_q >= 0 && isfinite(c->ki_q) &&
           c->ki_q >= 0 && isfinite(c->current_limit_a) &&
           c->current_limit_a > 0 && isfinite(c->phase_current_limit_a) &&
           c->phase_current_limit_a > 0 &&
           isfinite(c->current_sum_tolerance_a) &&
           c->current_sum_tolerance_a >= 0 && isfinite(c->integral_limit_v) &&
           c->integral_limit_v > 0 && isfinite(c->minimum_bus_voltage_v) &&
           c->minimum_bus_voltage_v > 0 && isfinite(c->maximum_bus_voltage_v) &&
           c->maximum_bus_voltage_v > c->minimum_bus_voltage_v &&
           isfinite(c->maximum_modulation) && c->maximum_modulation > 0 &&
           c->maximum_modulation <= 1 && isfinite(c->anti_windup_per_s) &&
           c->anti_windup_per_s >= 0;
}

nx_result_t mc_motor_clarke(const float phase_a[3], mc_motor_ab_t* out) {
    if (phase_a == NULL || out == NULL ||
        overlaps(phase_a, 3 * sizeof(float), out, sizeof(*out)) ||
        !isfinite(phase_a[0]) || !isfinite(phase_a[1]) ||
        !isfinite(phase_a[2])) {
        return NX_ERROR_INVALID;
    }
    const mc_motor_ab_t next = {
        (2.0f / 3.0f) * phase_a[0] - phase_a[1] / 3.0f - phase_a[2] / 3.0f,
        phase_a[1] * MC_MOTOR_INV_SQRT3 - phase_a[2] * MC_MOTOR_INV_SQRT3};
    if (!isfinite(next.alpha) || !isfinite(next.beta)) {
        return NX_ERROR_EXHAUSTED;
    }
    *out = next;
    return NX_SUCCESS;
}

nx_result_t mc_motor_park(mc_motor_ab_t stationary, float angle_rad,
                          mc_motor_dq_t* out) {
    if (out == NULL || !isfinite(stationary.alpha) ||
        !isfinite(stationary.beta) || !isfinite(angle_rad)) {
        return NX_ERROR_INVALID;
    }
    const float sine = sinf(angle_rad);
    const float cosine = cosf(angle_rad);
    const mc_motor_dq_t next = {
        cosine * stationary.alpha + sine * stationary.beta,
        cosine * stationary.beta - sine * stationary.alpha};
    if (!finite_dq(next)) {
        return NX_ERROR_EXHAUSTED;
    }
    *out = next;
    return NX_SUCCESS;
}

nx_result_t mc_motor_inverse_park(mc_motor_dq_t rotating, float angle_rad,
                                  mc_motor_ab_t* out) {
    if (out == NULL || !finite_dq(rotating) || !isfinite(angle_rad)) {
        return NX_ERROR_INVALID;
    }
    const float sine = sinf(angle_rad);
    const float cosine = cosf(angle_rad);
    const mc_motor_ab_t next = {cosine * rotating.d - sine * rotating.q,
                                sine * rotating.d + cosine * rotating.q};
    if (!isfinite(next.alpha) || !isfinite(next.beta)) {
        return NX_ERROR_EXHAUSTED;
    }
    *out = next;
    return NX_SUCCESS;
}

nx_result_t mc_motor_initialize(mc_motor_t* motor,
                                const mc_motor_config_t* config) {
    if (motor == NULL || !valid_config(config) ||
        overlaps(motor, sizeof(*motor), config, sizeof(*config))) {
        return NX_ERROR_INVALID;
    }
    if (motor->initialized) {
        return NX_ERROR_STATE;
    }
    const mc_motor_t next = {.config = *config, .initialized = true};
    *motor = next;
    return NX_SUCCESS;
}

static nx_result_t fault(mc_motor_t* motor, nx_result_t error) {
    if (motor->fault == NX_SUCCESS) {
        motor->fault = error;
    }
    motor->track_pending = false;
    return error;
}

static nx_result_t validate_sample(const mc_motor_t* motor,
                                   const mc_motor_sample_t* s,
                                   const mc_motor_reference_t* r) {
    const mc_motor_config_t* c = &motor->config;
    const uint64_t angle_distance = s->sample_time_us >= s->angle_time_us
                                        ? s->sample_time_us - s->angle_time_us
                                        : s->angle_time_us - s->sample_time_us;
    if (!s->valid || s->clock_domain != c->clock_domain ||
        s->clock_epoch != c->clock_epoch || s->sample_time_us == UINT64_MAX ||
        s->apply_time_us == UINT64_MAX ||
        s->observed_at_us < s->sample_time_us ||
        s->observed_at_us > s->apply_time_us ||
        s->angle_time_us > s->observed_at_us ||
        angle_distance > c->maximum_angle_age_us ||
        s->apply_time_us - s->angle_time_us > c->maximum_prediction_us) {
        return NX_ERROR_STATE;
    }
    if (motor->have_sample &&
        (motor->last_sequence == UINT64_MAX ||
         s->sequence != motor->last_sequence + 1 ||
         s->sample_time_us <= motor->last_sample_time_us ||
         s->observed_at_us <= motor->last_observed_at_us)) {
        return NX_ERROR_STATE;
    }
    if (motor->have_sample &&
        s->sample_time_us - motor->last_sample_time_us > c->maximum_gap_us) {
        return NX_ERROR_TIMEOUT;
    }
    if (r->valid_until_us == UINT64_MAX ||
        r->valid_until_us <= s->apply_time_us) {
        return NX_ERROR_TIMEOUT;
    }
    if (!isfinite(s->mechanical_angle_rad) ||
        !isfinite(s->mechanical_velocity_rad_s) ||
        !isfinite(s->bus_voltage_v) ||
        s->bus_voltage_v < c->minimum_bus_voltage_v ||
        s->bus_voltage_v > c->maximum_bus_voltage_v || !isfinite(r->id_a) ||
        !isfinite(r->iq_a) || hypotf(r->id_a, r->iq_a) > c->current_limit_a) {
        return NX_ERROR_INVALID;
    }
    float sum = 0;
    for (size_t i = 0; i < 3; ++i) {
        if (!isfinite(s->phase_current_a[i]) ||
            fabsf(s->phase_current_a[i]) > c->phase_current_limit_a) {
            return NX_ERROR_INVALID;
        }
        sum += s->phase_current_a[i];
    }
    if (!isfinite(sum) || fabsf(sum) > c->current_sum_tolerance_a) {
        return NX_ERROR_INVALID;
    }
    return NX_SUCCESS;
}

static nx_result_t sample_angles(const mc_motor_config_t* c,
                                 const mc_motor_sample_t* s,
                                 mc_motor_voltage_t* out) {
    const float pairs = (float)c->pole_pairs;
    const float phase =
        pairs * wrap_angle(s->mechanical_angle_rad) + c->electrical_offset_rad;
    const float speed = pairs * s->mechanical_velocity_rad_s;
    const float input_dt =
        s->sample_time_us >= s->angle_time_us
            ? (float)(s->sample_time_us - s->angle_time_us) * 0.000001f
            : -(float)(s->angle_time_us - s->sample_time_us) * 0.000001f;
    const float output_dt =
        (float)(s->apply_time_us - s->angle_time_us) * 0.000001f;
    const float input_angle = phase + speed * input_dt;
    const float output_angle = phase + speed * output_dt;
    if (!isfinite(input_angle) || !isfinite(output_angle)) {
        return NX_ERROR_EXHAUSTED;
    }
    out->sample_electrical_angle_rad = wrap_angle(input_angle);
    out->output_electrical_angle_rad = wrap_angle(output_angle);
    return NX_SUCCESS;
}

static nx_result_t voltage_plan(const mc_motor_t* motor,
                                const mc_motor_sample_t* sample,
                                const mc_motor_reference_t* reference, float dt,
                                mc_motor_dq_t* integral,
                                mc_motor_voltage_t* out) {
    const mc_motor_config_t* c = &motor->config;
    const float error_d = reference->id_a - out->measured_current.d;
    const float error_q = reference->iq_a - out->measured_current.q;
    const float integral_d = motor->integral_d_v + c->ki_d * error_d * dt;
    const float integral_q = motor->integral_q_v + c->ki_q * error_q * dt;
    if (!isfinite(error_d) || !isfinite(error_q) || !isfinite(integral_d) ||
        !isfinite(integral_q)) {
        return NX_ERROR_EXHAUSTED;
    }
    const float limited_d = bounded(integral_d, c->integral_limit_v);
    const float limited_q = bounded(integral_q, c->integral_limit_v);
    out->requested_voltage.d = c->kp_d * error_d + limited_d;
    out->requested_voltage.q = c->kp_q * error_q + limited_q;
    const float norm =
        hypotf(out->requested_voltage.d, out->requested_voltage.q);
    if (!finite_dq(out->requested_voltage) || !isfinite(norm)) {
        return NX_ERROR_EXHAUSTED;
    }
    const float limit =
        sample->bus_voltage_v * MC_MOTOR_INV_SQRT3 * c->maximum_modulation;
    if (!isfinite(limit) || limit <= 0) {
        return NX_ERROR_EXHAUSTED;
    }
    const float scale = norm > limit ? limit / norm : 1;
    out->limited = scale < 1;
    out->planned_voltage.d = out->requested_voltage.d * scale;
    out->planned_voltage.q = out->requested_voltage.q * scale;
    const float correction = c->anti_windup_per_s * dt;
    const float corrected_d =
        limited_d +
        correction * (out->planned_voltage.d - out->requested_voltage.d);
    const float corrected_q =
        limited_q +
        correction * (out->planned_voltage.q - out->requested_voltage.q);
    if (!isfinite(correction) || !isfinite(corrected_d) ||
        !isfinite(corrected_q)) {
        return NX_ERROR_EXHAUSTED;
    }
    integral->d = bounded(corrected_d, c->integral_limit_v);
    integral->q = bounded(corrected_q, c->integral_limit_v);
    return NX_SUCCESS;
}

nx_result_t mc_motor_voltage_step(mc_motor_t* motor,
                                  const mc_motor_sample_t* sample,
                                  const mc_motor_reference_t* reference,
                                  mc_motor_voltage_t* out) {
    if (motor == NULL || sample == NULL || reference == NULL || out == NULL ||
        overlaps(motor, sizeof(*motor), sample, sizeof(*sample)) ||
        overlaps(motor, sizeof(*motor), reference, sizeof(*reference)) ||
        overlaps(motor, sizeof(*motor), out, sizeof(*out)) ||
        overlaps(sample, sizeof(*sample), out, sizeof(*out)) ||
        overlaps(reference, sizeof(*reference), out, sizeof(*out))) {
        return NX_ERROR_INVALID;
    }
    if (!motor->initialized || motor->fault != NX_SUCCESS) {
        return NX_ERROR_STATE;
    }
    nx_result_t result = validate_sample(motor, sample, reference);
    if (result != NX_SUCCESS) {
        return fault(motor, result);
    }
    const uint64_t elapsed =
        motor->have_sample ? sample->sample_time_us - motor->last_sample_time_us
                           : motor->config.nominal_period_us;
    const float dt = (float)elapsed * 0.000001f;
    mc_motor_voltage_t plan = {.sequence = sample->sequence};
    mc_motor_ab_t current;
    mc_motor_dq_t integral;
    result = sample_angles(&motor->config, sample, &plan);
    if (result == NX_SUCCESS) {
        result = mc_motor_clarke(sample->phase_current_a, &current);
    }
    if (result == NX_SUCCESS) {
        result = mc_motor_park(current, plan.sample_electrical_angle_rad,
                               &plan.measured_current);
    }
    if (result == NX_SUCCESS) {
        result = voltage_plan(motor, sample, reference, dt, &integral, &plan);
    }
    if (result != NX_SUCCESS) {
        return fault(motor, result);
    }
    /* Publish only after the complete voltage pair and correction are finite.
     * Configuration stays in place throughout the IRQ. */
    motor->integral_d_v = integral.d;
    motor->integral_q_v = integral.q;
    motor->last_dt_s = dt;
    motor->last_planned_voltage = plan.planned_voltage;
    motor->last_sample_time_us = sample->sample_time_us;
    motor->last_observed_at_us = sample->observed_at_us;
    motor->last_sequence = sample->sequence;
    motor->have_sample = true;
    motor->track_pending = true;
    *out = plan;
    return NX_SUCCESS;
}

nx_result_t mc_motor_track_voltage(mc_motor_t* motor, uint64_t sequence,
                                   mc_motor_dq_t planned_voltage) {
    if (motor == NULL || !finite_dq(planned_voltage)) {
        return NX_ERROR_INVALID;
    }
    if (!motor->initialized || motor->fault != NX_SUCCESS ||
        !motor->track_pending || sequence != motor->last_sequence) {
        return NX_ERROR_STATE;
    }
    const float rate = motor->config.anti_windup_per_s * motor->last_dt_s;
    const float integral_d =
        motor->integral_d_v +
        rate * (planned_voltage.d - motor->last_planned_voltage.d);
    const float integral_q =
        motor->integral_q_v +
        rate * (planned_voltage.q - motor->last_planned_voltage.q);
    if (!isfinite(integral_d) || !isfinite(integral_q)) {
        return fault(motor, NX_ERROR_EXHAUSTED);
    }
    motor->integral_d_v = bounded(integral_d, motor->config.integral_limit_v);
    motor->integral_q_v = bounded(integral_q, motor->config.integral_limit_v);
    motor->last_planned_voltage = planned_voltage;
    motor->track_pending = false;
    return NX_SUCCESS;
}

nx_result_t mc_motor_latch_fault(mc_motor_t* motor, nx_result_t reason) {
    if (motor == NULL || reason == NX_SUCCESS) {
        return NX_ERROR_INVALID;
    }
    if (!motor->initialized) {
        return NX_ERROR_STATE;
    }
    (void)fault(motor, reason);
    return NX_SUCCESS;
}
