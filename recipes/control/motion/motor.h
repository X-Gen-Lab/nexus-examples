/**
 * \file            motor.h
 * \brief           Caller-owned sensored PMSM voltage calculation
 * \author          Nexus Team
 * \version         1.0.0
 * \date            2026-11-24
 * \copyright       Copyright (c) 2026 Nexus Team
 */
#ifndef EXAMPLE_MOTION_MOTOR_H
#define EXAMPLE_MOTION_MOTOR_H

#include "nexus/core/status.h"
#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

#ifdef __cplusplus
extern "C" {
#endif

/** \brief Amplitude-invariant stationary frame, with phase A on alpha. */
typedef struct {
    float alpha;
    float beta;
} mc_motor_ab_t;

/** \brief Rotating-frame values; q is positive beta at electrical angle zero.
 */
typedef struct {
    float d;
    float q;
} mc_motor_dq_t;

/**
 * \brief Immutable explicit profile; gains use A, V and seconds.
 * \note Kp is V/A and Ki is V/(A*s). Limits are inclusive. Modulation is
 *       (0,1]; Anti-windup is an inverse-second
 *       back-calculation rate. Initial dt uses nominal_period_us; later dt uses
 *       consecutive sample times. Domain/epoch must remain valid and nonzero.
 *       The caller proves phase current calibration, direction and actual
 *       sample/angle/apply timing. Mechanical angle is motor-shaft radians,
 *       already direction-normalized; pole pairs are applied exactly once.
 */
typedef struct {
    uint32_t pole_pairs;
    uint32_t clock_domain;
    uint64_t clock_epoch;
    uint32_t nominal_period_us;
    uint32_t maximum_gap_us;
    uint32_t maximum_angle_age_us;
    uint32_t maximum_prediction_us;
    float electrical_offset_rad;
    float kp_d;
    float ki_d;
    float kp_q;
    float ki_q;
    float current_limit_a;
    float phase_current_limit_a;
    float current_sum_tolerance_a;
    float integral_limit_v;
    float minimum_bus_voltage_v;
    float maximum_bus_voltage_v;
    float maximum_modulation;
    float anti_windup_per_s;
} mc_motor_config_t;

/**
 * \brief One complete calibrated sample and its planned output boundary.
 * \note Times are microseconds in one declared domain/epoch. sample_time_us
 *       is the declared measurement event, not an IRQ observation. A hardware
 *       bridge must separately identify a scheduled proxy and bound its error.
 *       observed_at_us states when these values became known to this executor;
 *       sample<=observed<=apply and angle<=observed must hold. Angle may be
 *       acquired after sampling, with bounded backward projection. Apply time
 *       is a plan, not proof of physical output. A separately validated
 *       mechanical velocity predicts angle for sampling and output. Sequence
 *       starts at any value, then increases by exactly one without wrap. No
 *       pointer is retained. Phase A/B/C currents use A, Vbus uses V, and motor
 *       shaft angle/velocity use rad/rad/s. A common event or a bounded-skew
 *       approximation must be established outside this numerical kernel.
 */
typedef struct {
    float phase_current_a[3];
    float bus_voltage_v;
    float mechanical_angle_rad;
    float mechanical_velocity_rad_s;
    uint64_t sample_time_us;
    uint64_t angle_time_us;
    uint64_t observed_at_us;
    uint64_t apply_time_us;
    uint64_t sequence;
    uint32_t clock_domain;
    uint64_t clock_epoch;
    bool valid;
} mc_motor_sample_t;

/** \brief Complete dq current target; equality with its expiry is expired. */
typedef struct {
    float id_a;
    float iq_a;
    uint64_t valid_until_us;
} mc_motor_reference_t;

/**
 * \brief Current-control voltage decision before any switching modulation.
 * \note Current uses sample-frame A, voltage uses output-frame V. There are
 *       no duty fields: a selected modulator must jointly plan switching,
 *       sampling and quantization, then track its final voltage once. This
 *       decision never proves that hardware staged or applied an output.
 */
typedef struct {
    mc_motor_dq_t measured_current;
    mc_motor_dq_t requested_voltage;
    mc_motor_dq_t planned_voltage;
    float sample_electrical_angle_rad;
    float output_electrical_angle_rad;
    uint64_t sequence;
    bool limited;
} mc_motor_voltage_t;

/**
 * \brief Independent serialized algorithm state; fields are not controls.
 * \note No hardware/OS/heap/clock access. One executor owns all operations.
 *       Task and IRQ must not concurrently access it. Failed steps preserve
 *       integrators and output, and latch fault. Success advances algorithm
 *       history before hardware commit; commit failure must close admission.
 */
typedef struct {
    mc_motor_config_t config;
    mc_motor_dq_t last_planned_voltage;
    float integral_d_v;
    float integral_q_v;
    float last_dt_s;
    uint64_t last_sample_time_us;
    uint64_t last_observed_at_us;
    uint64_t last_sequence;
    nx_result_t fault;
    bool initialized;
    bool have_sample;
    bool track_pending;
} mc_motor_t;

/**
 * \brief           Transform calibrated phase currents into alpha/beta.
 * \param[in]       phase_a: Three finite A/B/C values, distinct from out.
 * \param[out]      out: Separate result; unchanged on failure.
 * \return          SUCCESS, INVALID or EXHAUSTED; bounded pure Task/IRQ math.
 * \note            Uses alpha=(2A-B-C)/3 and beta=(B-C)/sqrt(3).
 */
nx_result_t mc_motor_clarke(const float phase_a[3], mc_motor_ab_t* out);

/**
 * \brief           Rotate stationary values into the electrical dq frame.
 * \param[in]       stationary: Finite alpha/beta in one common unit.
 * \param[in]       angle_rad: Finite electrical angle in radians.
 * \param[out]      out: Exclusive result; unchanged on failure.
 * \return          SUCCESS, INVALID or EXHAUSTED; pure Task/IRQ math.
 */
nx_result_t mc_motor_park(mc_motor_ab_t stationary, float angle_rad,
                          mc_motor_dq_t* out);

/**
 * \brief           Rotate dq values back to the stationary frame.
 * \param[in]       rotating: Finite d/q in one common unit.
 * \param[in]       angle_rad: Finite electrical angle in radians.
 * \param[out]      out: Exclusive result; unchanged on failure.
 * \return          SUCCESS, INVALID or EXHAUSTED; pure Task/IRQ math.
 */
nx_result_t mc_motor_inverse_park(mc_motor_dq_t rotating, float angle_rad,
                                  mc_motor_ab_t* out);

/**
 * \brief           Validate and copy a profile into unused zeroed storage.
 * \param[out]      motor: Fresh state, distinct from config; no live users.
 * \param[in]       config: Explicit finite profile, copied, never retained.
 * \return          SUCCESS, INVALID or STATE; rejection preserves motor.
 * \note            Pure initialization; no hardware effects or default profile.
 */
nx_result_t mc_motor_initialize(mc_motor_t* motor,
                                const mc_motor_config_t* config);

/**
 * \brief Calculate a voltage decision without choosing switching or samples.
 * \param[in,out] motor: Initialized single-executor current controller.
 * \param[in] sample: Complete calibrated, qualified same-epoch observation.
 * \param[in] reference: Complete target valid through the planned output.
 * \param[out] out: Separate result, unchanged on rejection or failure.
 * \return SUCCESS or exact latched validation or numerical error.
 * \note Bounded Task/IRQ math. The configured circular bound remains
 * conservative; final switching/window restrictions belong to the selected
 * modulator. The voltage bound is Vbus/sqrt(3)*maximum_modulation, avoiding a
 * second sampling reserve. Track final voltage once and close admission if
 * hardware commit fails.
 */
nx_result_t mc_motor_voltage_step(mc_motor_t* motor,
                                  const mc_motor_sample_t* sample,
                                  const mc_motor_reference_t* reference,
                                  mc_motor_voltage_t* out);

/**
 * \brief           Feed final quantization/actuator limitation back once.
 * \param[in,out]   motor: Same owner after the latest successful step.
 * \param[in]       sequence: Exact latest cycle, not yet tracked.
 * \param[in]       planned_voltage: Final implemented plan in output dq V.
 * \return          SUCCESS, STATE for stale or duplicate tracking, INVALID
 *                  for a missing owner or nonfinite plan, or EXHAUSTED on
 *                  numerical overflow.
 * \note            Correct once by final minus previous plan. Overflow
 *                  preserves both integrals and the last plan, latches the
 *                  fault and closes tracking. Hardware receipt is separate.
 */
nx_result_t mc_motor_track_voltage(mc_motor_t* motor, uint64_t sequence,
                                   mc_motor_dq_t planned_voltage);

/**
 * \brief           Retain the first hardware/outer-owner error in the kernel.
 * \param[in,out]   motor: Initialized serialized state.
 * \param[in]       reason: Non-success error describing the actual failure.
 * \return          SUCCESS, INVALID or STATE; never starts or stops hardware.
 * \note            Use after output commit failure, then withdraw via its
 * owner.
 */
nx_result_t mc_motor_latch_fault(mc_motor_t* motor, nx_result_t reason);

#ifdef __cplusplus
}
#endif
#endif
