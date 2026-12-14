# Explicit DC-link leaf; the default phase library never references this path.
# Author: Nexus Team
include("${CMAKE_CURRENT_LIST_DIR}/../motion/kernels.cmake")
include_guard(GLOBAL)
include("${CMAKE_CURRENT_LIST_DIR}/rotor.cmake")
include("${CMAKE_CURRENT_LIST_DIR}/bus.cmake")
add_library(
    example_motor_drive_single
    STATIC
    EXCLUDE_FROM_ALL
    "${CMAKE_CURRENT_LIST_DIR}/control.c"
    "${CMAKE_CURRENT_LIST_DIR}/../motion/single_shunt.c"
    "${CMAKE_CURRENT_LIST_DIR}/single_shunt.c"
    "${CMAKE_CURRENT_LIST_DIR}/observation.c"
    "${CMAKE_CURRENT_LIST_DIR}/telemetry.c"
)
target_include_directories(
    example_motor_drive_single
    PUBLIC "${CMAKE_CURRENT_LIST_DIR}"
)
target_compile_definitions(
    example_motor_drive_single
    PUBLIC EXAMPLE_MOTOR_DC_OBSERVATION=1
)
set_property(
    TARGET example_motor_drive_single
    PROPERTY INTERFACE_EXAMPLE_MOTOR_CURRENT_PATH single
)
set_property(
    TARGET example_motor_drive_single
    APPEND
    PROPERTY COMPATIBLE_INTERFACE_STRING EXAMPLE_MOTOR_CURRENT_PATH
)
target_link_libraries(
    example_motor_drive_single
    PUBLIC
        motion_drive
        Nexus::IOPowerStage
        Nexus::AlgorithmsMotion
        Nexus::CoreTime
        example_motor_rotor
        example_motor_bus
    PRIVATE Nexus::Arch nexus_owned_warnings nexus_build_options
)
nexus_apply_target_policy(example_motor_drive_single)
