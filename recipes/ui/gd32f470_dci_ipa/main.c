/**
 * \file            main.c
 * \brief           One RGB565 snapshot copied through DCI and IPA in SRAM0
 * \author          Nexus Team
 * \version         1.0.0
 * \date            2026-12-02
 * \copyright       Copyright (c) 2026 Nexus Team
 */
#include "nexus/io/capture.h"
#include "nexus/io/image.h"
#include "nexus_bindings.h"
#include "nexus_factory_strong.h"
#include <string.h>

enum { WIDTH = 8U, HEIGHT = 8U, ROW_BYTES = WIDTH * 2U };

/* Static ownership survives deadlines and failed peripheral withdrawal. */
static _Alignas(4) uint8_t s_source[HEIGHT * ROW_BYTES];
static _Alignas(4) uint8_t s_copy[sizeof(s_source)];
static nx_stream_slot_t s_slot = {.data = s_source,
                                  .capacity = sizeof(s_source)};
static nx_stream_t s_stream;
static nx_frame_stream_t s_frames;
static nx_capture_request_t s_capture;
static nx_image_request_t s_image;
static nx_stream_block_t s_input;
static volatile nx_result_t s_result = NX_ERROR_STATE;
static volatile nx_result_t s_cleanup = NX_ERROR_STATE;

static nx_result_t frame_result(const nx_request_t* request) {
    nx_result_t final;
    size_t bytes;
    const nx_result_t observed = nx_request_result(request, &final, &bytes);
    if (observed != NX_SUCCESS)
        return observed;
    return final == NX_SUCCESS && bytes != sizeof(s_source) ? NX_ERROR_IO
                                                            : final;
}

static nx_result_t snapshot(const nx_capture_port_t* camera,
                            nx_time_us_t deadline) {
    const nx_frame_plane_t plane = {0U, ROW_BYTES, ROW_BYTES, HEIGHT};
    nx_frame_layout_t layout;
    nx_result_t result = nx_stream_initialize(&s_stream, &s_slot, 1U);
    if (result == NX_SUCCESS)
        result = nx_frame_layout_planar(&plane, 1U, &layout);
    if (result == NX_SUCCESS)
        result = nx_frame_stream_initialize(&s_frames, &s_stream, &layout);
    nx_request_initialize(&s_capture.base);
    if (result == NX_SUCCESS)
        result = nx_request_prepare(&s_capture.base, deadline);
    s_capture.destination = &s_stream;
    s_capture.raw_frame = &s_frames;
    s_capture.storage_bytes = sizeof(s_source);
    if (result == NX_SUCCESS)
        result = nx_capture_port_snapshot(camera, &s_capture);
    if (result != NX_SUCCESS)
        return result;
    for (;;) {
        const nx_request_state_t state = nx_request_state(&s_capture.base);
        if (state == NX_REQUEST_SETTLED)
            return frame_result(&s_capture.base);
        if (state == NX_REQUEST_QUARANTINED)
            return NX_ERROR_IO;
        if (nx_deadline_expired(deadline, nx_time_now_us())) {
            (void)nx_capture_port_cancel(camera, &s_capture);
            return NX_ERROR_TIMEOUT;
        }
        (void)nx_capture_port_service(camera);
    }
}

static nx_result_t copy_pixels(const nx_image_port_t* pixels,
                               nx_time_us_t deadline, bool* borrowed) {
    if (s_input.length != sizeof(s_source))
        return NX_ERROR_IO;
    const nx_image_operation_t operation = {
        .kind = NX_IMAGE_COPY,
        .foreground = {s_input.data, s_input.length, ROW_BYTES,
                       NX_IMAGE_RGB565},
        .destination = {s_copy, sizeof(s_copy), ROW_BYTES, NX_IMAGE_RGB565},
        .width = WIDTH,
        .height = HEIGHT};
    nx_request_initialize(&s_image.base);
    nx_result_t result = nx_image_prepare(&s_image, &operation, deadline);
    if (result == NX_SUCCESS)
        result = nx_image_port_submit(pixels, &s_image);
    if (result != NX_SUCCESS)
        return result;
    *borrowed = true;
    for (;;) {
        const nx_request_state_t state = nx_request_state(&s_image.base);
        if (state == NX_REQUEST_SETTLED)
            break;
        if (state == NX_REQUEST_QUARANTINED)
            return NX_ERROR_IO;
        if (nx_deadline_expired(deadline, nx_time_now_us())) {
            (void)nx_image_port_cancel(pixels, &s_image);
            return NX_ERROR_TIMEOUT;
        }
        (void)nx_image_port_service(pixels);
    }
    result = frame_result(&s_image.base);
    if (result == NX_SUCCESS && memcmp(s_input.data, s_copy, sizeof(s_copy)))
        return NX_ERROR_IO;
    return result;
}

int main(void) {
    const nx_platform_start_result_t start = nx_platform_start();
    if (start.primary != NX_SUCCESS || start.cleanup != NX_SUCCESS) {
        s_result = start.primary;
        s_cleanup = start.cleanup;
        return 1;
    }
    const nx_capture_port_t* camera =
        nx_factory_capture_ref(NX_CAPTURE_REF_CAMERA);
    const nx_image_port_t* pixels = nx_factory_image_ref(NX_IMAGE_REF_PIXELS);
    nx_time_us_t deadline;
    nx_result_t result =
        nx_deadline_finite_after(nx_time_now_us(), 1000000U, &deadline);
    if (result == NX_SUCCESS)
        result = snapshot(camera, deadline);
    if (result == NX_SUCCESS)
        result = nx_stream_acquire(&s_stream, &s_input);
    const bool have_input = result == NX_SUCCESS;
    bool borrowed = false;
    if (have_input)
        result = copy_pixels(pixels, deadline, &borrowed);
    s_result = result;

    if (borrowed && nx_request_state(&s_image.base) != NX_REQUEST_SETTLED) {
        const nx_result_t stopped = nx_image_port_stop(pixels);
        if (nx_request_state(&s_image.base) != NX_REQUEST_SETTLED) {
            s_cleanup = stopped == NX_SUCCESS ? NX_ERROR_STATE : stopped;
            return 2;
        }
    }
    if (have_input) {
        const nx_result_t released = nx_stream_release(&s_stream, &s_input);
        if (released != NX_SUCCESS) {
            s_cleanup = released;
            return 2;
        }
    }
    const nx_result_t stopped = nx_platform_stop();
    s_cleanup = stopped;
    return result == NX_SUCCESS && stopped == NX_SUCCESS ? 0 : 2;
}
