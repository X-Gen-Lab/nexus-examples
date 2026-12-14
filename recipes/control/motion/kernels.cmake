# Product-owned numerical control. Each consumer selects its observation path.
# Author: Nexus Team
include_guard(GLOBAL)

add_library(
    motion_axis
    STATIC
    EXCLUDE_FROM_ALL
    "${CMAKE_CURRENT_LIST_DIR}/axis.c"
)
target_include_directories(motion_axis PUBLIC "${CMAKE_CURRENT_LIST_DIR}/..")
target_link_libraries(
    motion_axis
    PUBLIC Nexus::AlgorithmsMotion
    PRIVATE nexus_build_options nexus_owned_warnings
)
nexus_apply_target_policy(motion_axis)

add_library(
    motion_drive
    STATIC
    EXCLUDE_FROM_ALL
    "${CMAKE_CURRENT_LIST_DIR}/motor.c"
    "${CMAKE_CURRENT_LIST_DIR}/drive.c"
    "${CMAKE_CURRENT_LIST_DIR}/current.c"
    "${CMAKE_CURRENT_LIST_DIR}/modulation.c"
)
target_link_libraries(
    motion_drive
    PUBLIC motion_axis
    PRIVATE Nexus::Arch nexus_build_options nexus_owned_warnings
)
nexus_apply_target_policy(motion_drive)
if(NOT MSVC)
    target_link_libraries(motion_axis PRIVATE m)
    target_link_libraries(motion_drive PRIVATE m)
endif()
