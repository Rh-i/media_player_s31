/*
 * codec_lhdc_stub.c — link stubs when CONFIG_USBPODS_ENABLE_LHDC=n.
 *
 * The real codec_lhdc.c (and the Rust lhdcv5 staticlib in components/lhdc)
 * is excluded from the build in that configuration, freeing its ~24.6 KiB
 * internal-IRAM hot path.  Keep the small call surface linkable so shared
 * transport/console code needs no per-call #ifdefs.
 */
#ifndef HAVE_LHDC

#include <stddef.h>
#include <stdint.h>

#include "codec.h"
#include "../a2dp_engine.h"

bool codec_lhdc_matches(uint32_t vendor_id, uint16_t codec_id)
{
    (void)vendor_id;
    (void)codec_id;
    return false;
}

void codec_lhdc_note_capability(bool present, const uint8_t *caps11, uint8_t remote_seid)
{
    (void)present;
    (void)caps11;
    (void)remote_seid;
}

void codec_lhdc_on_configuration(const uint8_t *packet)
{
    (void)packet;
}

void codec_lhdc_on_media_open(void)
{
}

int codec_lhdc_live_kbps(void)
{
    return 0;
}

void codec_lhdc_get_encode_stats(uint32_t *calls, uint32_t *avg_us,
                                 uint32_t *max_us, uint32_t *over_4500,
                                 uint32_t *over_5000)
{
    if (calls != NULL) *calls = 0U;
    if (avg_us != NULL) *avg_us = 0U;
    if (max_us != NULL) *max_us = 0U;
    if (over_4500 != NULL) *over_4500 = 0U;
    if (over_5000 != NULL) *over_5000 = 0U;
}

int codec_lhdc_setting_kbps(void)
{
    return 0;
}

int codec_lhdc_setting_mode_kbps(void)
{
    return 0;
}

void codec_lhdc_request_rate(uint8_t r)
{
    (void)r;
}

void codec_lhdc_tick(void)
{
}

bool codec_lhdc_bench(uint32_t rate, uint8_t bits, uint8_t bitrate_inx)
{
    (void)rate;
    (void)bits;
    (void)bitrate_inx;
    return false;
}

void codec_lhdc_lock_init(void)
{
}

void codec_lhdc_wake(void)
{
}

void codec_lhdc_resync_now(void)
{
}

uint16_t codec_lhdc_pktq_depth(void)
{
    return 0U;
}

#endif /* !HAVE_LHDC */
