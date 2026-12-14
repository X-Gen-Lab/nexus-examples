/**
 * \file            storage_private.h
 * \brief           Separate live controller storage from its inputs
 * \author          Nexus Team
 * \version         1.0.0
 * \date            2026-12-14
 * \copyright       Copyright (c) 2026 Nexus Team
 */
#ifndef EXAMPLE_MOTION_STORAGE_PRIVATE_H
#define EXAMPLE_MOTION_STORAGE_PRIVATE_H

#include <stdbool.h>
#include <stddef.h>
#include <stdint.h>

/** \brief Reject empty, wrapping or overlapping object ranges. */
static inline bool mc_storage_disjoint(const void* first, size_t first_size,
                                       const void* second, size_t second_size) {
    const uintptr_t a = (uintptr_t)first;
    const uintptr_t b = (uintptr_t)second;
    if (first == NULL || second == NULL || first_size == 0 ||
        second_size == 0 || first_size - 1U > UINTPTR_MAX - a ||
        second_size - 1U > UINTPTR_MAX - b) {
        return false;
    }
    return a > b ? a - b >= second_size : b - a >= first_size;
}

#endif
