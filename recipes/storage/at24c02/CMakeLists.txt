# Read the same page with one product-selected assembly.
# Author: Nexus Team
cmake_minimum_required(VERSION 3.31)
project(cross_vendor_eeprom LANGUAGES C ASM)
find_package(Nexus 1.0.0 EXACT CONFIG REQUIRED)
if(NOT NEXUS_ASSEMBLY_FILE)
    message(FATAL_ERROR "Select one AT24C02 assembly in NEXUS_ASSEMBLY_FILE")
endif()
nexus_add_platform(ASSEMBLY "${NEXUS_ASSEMBLY_FILE}")
nexus_add_firmware(eeprom_read SOURCES eeprom_read.c LIBRARIES Nexus::AT24C02)
nexus_target_warnings(eeprom_read STRICT)
