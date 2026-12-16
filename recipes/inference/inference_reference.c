/**
 * \file            inference_reference.c
 * \brief           Fixed numerical graph over actual CMSIS-NN dense kernels
 * \author          Nexus Team
 * \version         1.0.0
 * \date            2026-11-22
 * \copyright       Copyright (c) 2026 Nexus Team
 */
#include "inference_reference.h"
#include <arm_nnfunctions.h>
#include <limits.h>

/** \brief Explicit row-major model tensors, with accumulator-unit biases. */
static const int8_t hidden_weights[12] = {1, 0, 0, -1, 0,  0,
                                          0, 1, 1, 0,  -1, -1};
static const int32_t hidden_bias[4] = {0, 0, -4, 4};
static const int8_t output_weights[8] = {1, 1, -1, -1, -1, -1, 1, 1};
static const int32_t output_bias[2] = {0, 0};

_Static_assert(sizeof(hidden_weights) == 3U * 4U, "hidden shape");
_Static_assert(sizeof(output_weights) == 4U * 2U, "output shape");

/** \brief Both fixed layers use zero offsets and unit requantization. */
static nx_result_t dense(const int8_t* input, int32_t columns,
                         const int8_t* weights, const int32_t* bias,
                         int32_t rows, int32_t minimum, int8_t* output) {
    const cmsis_nn_context context = {0};
    const cmsis_nn_fc_params params = {
        .activation = {.min = minimum, .max = INT8_MAX}};
    const cmsis_nn_per_tensor_quant_params scale = {.multiplier = INT32_MAX};
    const cmsis_nn_dims sample = {.n = 1, .c = columns};
    const cmsis_nn_dims matrix = {.n = columns, .c = rows};
    const cmsis_nn_dims vector = {.n = 1, .c = rows};
    const arm_cmsis_nn_status status = arm_fully_connected_s8(
        &context, &params, &scale, &sample, input, &matrix, weights, &vector,
        bias, &vector, output);
    return status == ARM_CMSIS_NN_SUCCESS ? NX_SUCCESS : NX_ERROR_IO;
}

nx_result_t example_inference_classify(const int8_t input[3],
                                       example_inference_result_t* result) {
    if (input == NULL || result == NULL) {
        return NX_ERROR_INVALID;
    }
    int8_t hidden[4];
    example_inference_result_t next = {0};
    nx_result_t status =
        dense(input, 3, hidden_weights, hidden_bias, 4, 0, hidden);
    if (status == NX_SUCCESS) {
        status = dense(hidden, 4, output_weights, output_bias, 2, INT8_MIN,
                       next.logits);
    }
    if (status == NX_SUCCESS) {
        next.class_index = next.logits[1] > next.logits[0] ? 1U : 0U;
        *result = next;
    }
    return status;
}
