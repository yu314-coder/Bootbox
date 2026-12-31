// SPDX-License-Identifier: Apache-2.0
// Copyright (C) 2026 Bootbox contributors
//
// Android's sound on the virtual sound card. AOSP's default audio module (hardware/libhardware/modules/audio/audio_hw.c)
// throws the sound away; this takes it as it is and replaces what an output stream does with its data.
#include <hardware/hardware.h>
#undef HAL_MODULE_INFO_SYM
#define HAL_MODULE_INFO_SYM stub_module
#include "audio_hw.c"
#undef HAL_MODULE_INFO_SYM
#define HAL_MODULE_INFO_SYM HMI
#include <tinyalsa/asoundlib.h>

#define PERIOD 480                 /* 10 ms; the card takes 48 kHz only (the Dockerfile sets that in the policy) */
#define PERIODS 8

static pthread_mutex_t lock = PTHREAD_MUTEX_INITIALIZER;
static struct pcm *card;
static uint64_t written;

static void stop(void) { if (card) pcm_close(card); card = NULL; }

static ssize_t play(struct audio_stream_out *s, const void *data, size_t bytes) {
    const struct stub_stream_out *out = (const struct stub_stream_out *)s;
    int ok = 0;
    pthread_mutex_lock(&lock);
    if (!card) {
        struct pcm_config c = {.channels = 2, .rate = out->sample_rate, .period_size = PERIOD, .period_count = PERIODS,
                               .format = PCM_FORMAT_S16_LE, .start_threshold = PERIOD * 3};
        card = pcm_open(0, 0, PCM_OUT | PCM_MONOTONIC, &c);
        if (!card || !pcm_is_ready(card)) { ALOGE("no sound: %s", card ? pcm_get_error(card) : "memory"); stop(); }
    }
    if (card) {
        ok = pcm_write(card, data, (unsigned)bytes) == 0;
        if (ok) written += bytes / 4; else stop();
    }
    pthread_mutex_unlock(&lock);
    return ok ? (ssize_t)bytes : out_write(s, data, bytes);     /* without a card the time still passes */
}

static int standby(struct audio_stream *s) { (void)s; pthread_mutex_lock(&lock); stop(); pthread_mutex_unlock(&lock); return 0; }

static uint32_t latency(const struct audio_stream_out *s) {
    return PERIOD * PERIODS * 1000 / ((const struct stub_stream_out *)s)->sample_rate;
}

/* how much has been heard, and when: players keep the picture in step with it */
static int position(const struct audio_stream_out *s, uint64_t *frames, struct timespec *time) {
    unsigned room; int r = -EINVAL; (void)s;
    pthread_mutex_lock(&lock);
    if (card && pcm_get_htimestamp(card, &room, time) == 0) {
        uint64_t queued = room < PERIOD * PERIODS ? PERIOD * PERIODS - room : 0;
        if (written >= queued) { *frames = written - queued; r = 0; }
    }
    pthread_mutex_unlock(&lock);
    return r;
}

static int open_stream(struct audio_hw_device *d, audio_io_handle_t h, audio_devices_t devices, audio_output_flags_t flags,
                       struct audio_config *config, struct audio_stream_out **out, const char *address) {
    int r = adev_open_output_stream(d, h, devices, flags, config, out, address);
    if (r == 0) {
        (*out)->write = play; (*out)->common.standby = standby; (*out)->get_latency = latency; (*out)->get_presentation_position = position;
    }
    return r;
}

static int open_device(const hw_module_t *m, const char *name, hw_device_t **device) {
    int r = adev_open(m, name, device);
    if (r == 0) ((struct audio_hw_device *)*device)->open_output_stream = open_stream;
    return r;
}

static struct hw_module_methods_t methods = {.open = open_device};
struct audio_module HAL_MODULE_INFO_SYM = {.common = {.tag = HARDWARE_MODULE_TAG, .module_api_version = AUDIO_MODULE_API_VERSION_0_1,
    .hal_api_version = HARDWARE_HAL_API_VERSION, .id = AUDIO_HARDWARE_MODULE_ID, .name = "Bootbox sound", .author = "Bootbox", .methods = &methods}};
