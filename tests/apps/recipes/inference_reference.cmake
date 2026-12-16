# Only this host-side numerical graph needs the two upstream kernels.
# Author: Nexus Team
execute_process(
    COMMAND
        "${Python3_EXECUTABLE}" -B
        "${PROJECT_SOURCE_DIR}/scripts/inference_lock.py"
    OUTPUT_VARIABLE inference_inputs
    OUTPUT_STRIP_TRAILING_WHITESPACE
    COMMAND_ERROR_IS_FATAL ANY
)
set_property(
    DIRECTORY
    APPEND
    PROPERTY CMAKE_CONFIGURE_DEPENDS ${inference_inputs}
)
set(inference_root "${PROJECT_SOURCE_DIR}/external/cmsis-nn")
add_library(
    example_inference_kernels
    STATIC
    "${inference_root}/Source/FullyConnectedFunctions/arm_fully_connected_s8.c"
    "${inference_root}/Source/NNSupportFunctions/arm_nn_vec_mat_mult_t_s8.c"
)
nexus_apply_target_policy(example_inference_kernels)
target_include_directories(
    example_inference_kernels
    SYSTEM
    PUBLIC "${inference_root}/Include"
)
target_link_libraries(example_inference_kernels PRIVATE nexus_build_options)
add_executable(
    inference_reference_test
    "${CMAKE_CURRENT_LIST_DIR}/inference_reference_test.cpp"
    "${PROJECT_SOURCE_DIR}/recipes/inference/inference_reference.c"
)
target_include_directories(
    inference_reference_test
    PRIVATE "${PROJECT_SOURCE_DIR}/recipes/inference"
)
target_compile_features(inference_reference_test PRIVATE cxx_std_17)
set_target_properties(inference_reference_test PROPERTIES CXX_EXTENSIONS OFF)
target_link_libraries(
    inference_reference_test
    PRIVATE
        Nexus::CoreTypes
        example_inference_kernels
        GTest::gmock_main
        nexus_owned_warnings
        nexus_build_options
)
target_link_options(
    inference_reference_test
    PRIVATE "LINKER:--wrap=arm_fully_connected_s8"
)
add_test(
    NAME inference_reference_google
    COMMAND
        "${Python3_EXECUTABLE}" -B "${PROJECT_SOURCE_DIR}/scripts/run_google.py"
        --nexus-source "${NEXUS_SOURCE}" --binary
        "$<TARGET_FILE:inference_reference_test>" --output
        "${CMAKE_CURRENT_BINARY_DIR}/inference-reference-google-execution"
)
set_tests_properties(
    inference_reference_google
    PROPERTIES TIMEOUT 30 LABELS "native;example;GoogleTest"
)
