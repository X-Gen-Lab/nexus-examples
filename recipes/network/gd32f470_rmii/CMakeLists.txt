cmake_minimum_required(VERSION 3.31)
project(gd32f470_rmii_link LANGUAGES C ASM)
find_package(Nexus 0.2.1 EXACT CONFIG REQUIRED)

set(rmii_assembly
    "${Nexus_SOURCE_DIR}/tests/integration/assemblies/gd32f470_rmii/assembly.toml"
)
if(NOT EXISTS "${rmii_assembly}")
    message(
        FATAL_ERROR
        "The selected Nexus SDK is missing ${rmii_assembly}. Use the pinned SDK with the gd32f4xx package."
    )
endif()
nexus_add_platform(ASSEMBLY "${rmii_assembly}")
nexus_add_firmware(gd32f470_rmii_link SOURCES main.c LIBRARIES Nexus::DP83848)
nexus_target_warnings(gd32f470_rmii_link STRICT)
