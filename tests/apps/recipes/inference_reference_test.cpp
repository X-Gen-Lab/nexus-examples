/**
 * \file            inference_reference_test.cpp
 * \brief           Fixed quantized graph consumes the selected real kernels
 * \author          Nexus Team
 * \version         1.0.0
 * \date            2026-11-22
 * \copyright       Copyright (c) 2026 Nexus Team
 */
#include "inference_reference.h"
#include <arm_nnfunctions.h>
#include <array>
#include <gtest/gtest.h>

/* Delegate ordinary calls to the real kernels. Only tests select a failure. */
static unsigned fail_on_layer;
extern "C" decltype(arm_fully_connected_s8) __real_arm_fully_connected_s8;
extern "C" arm_cmsis_nn_status __wrap_arm_fully_connected_s8(
    const cmsis_nn_context* context, const cmsis_nn_fc_params* params,
    const cmsis_nn_per_tensor_quant_params* scale, const cmsis_nn_dims* sample,
    const int8_t* input, const cmsis_nn_dims* matrix, const int8_t* weights,
    const cmsis_nn_dims* bias_dims, const int32_t* bias,
    const cmsis_nn_dims* output_dims, int8_t* output) {
    if (fail_on_layer != 0U && --fail_on_layer == 0U) {
        output[0] = 0;
        return ARM_CMSIS_NN_ARG_ERROR;
    }
    return __real_arm_fully_connected_s8(context, params, scale, sample, input,
                                         matrix, weights, bias_dims, bias,
                                         output_dims, output);
}

TEST(InferenceReference, NeitherFailedLayerPublishesPartialOutput) {
    const std::array<int8_t, 3> input{10, 0, 0};
    for (unsigned layer = 1U; layer <= 2U; ++layer) {
        example_inference_result_t result{{99, 98}, 7U};
        fail_on_layer = layer;
        EXPECT_EQ(example_inference_classify(input.data(), &result),
                  NX_ERROR_IO);
        EXPECT_EQ(fail_on_layer, 0U);
        fail_on_layer = 0U;
        EXPECT_EQ(result.logits[0], 99);
        EXPECT_EQ(result.logits[1], 98);
        EXPECT_EQ(result.class_index, 7U);
    }
}

TEST(InferenceReference, EvaluatesBothLayersWithExplicitInputScale) {
    const std::array<int8_t, 3> first{10, 0, 0};
    example_inference_result_t result{};
    ASSERT_EQ(example_inference_classify(first.data(), &result), NX_SUCCESS);
    EXPECT_EQ(result.class_index, 0U);
    EXPECT_EQ(result.logits[0], 6);
    EXPECT_EQ(result.logits[1], -6);
    const std::array<int8_t, 3> second{0, 10, 10};
    ASSERT_EQ(example_inference_classify(second.data(), &result), NX_SUCCESS);
    EXPECT_EQ(result.class_index, 1U);
    EXPECT_EQ(result.logits[0], -16);
    EXPECT_EQ(result.logits[1], 16);
}

TEST(InferenceReference, RejectionAndRepeatedCallsHaveNoHiddenState) {
    const std::array<int8_t, 3> zero{};
    example_inference_result_t result{{99, 98}, 7U};
    EXPECT_EQ(example_inference_classify(nullptr, &result), NX_ERROR_INVALID);
    EXPECT_EQ(result.class_index, 7U);
    ASSERT_EQ(example_inference_classify(zero.data(), &result), NX_SUCCESS);
    EXPECT_EQ(result.class_index, 1U);
    const auto first = result;
    ASSERT_EQ(example_inference_classify(zero.data(), &result), NX_SUCCESS);
    EXPECT_EQ(result.logits[0], first.logits[0]);
    EXPECT_EQ(result.logits[1], first.logits[1]);
}
