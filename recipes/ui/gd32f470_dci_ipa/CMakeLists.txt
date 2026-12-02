cmake_minimum_required(VERSION 3.31)
project(gd32f470_dci_ipa LANGUAGES C ASM)
find_package(Nexus 0.2.1 EXACT CONFIG REQUIRED)

nexus_add_platform(ASSEMBLY "${CMAKE_CURRENT_LIST_DIR}/assembly.toml")
nexus_add_firmware(gd32f470_dci_ipa SOURCES main.c)
nexus_target_warnings(gd32f470_dci_ipa STRICT)
