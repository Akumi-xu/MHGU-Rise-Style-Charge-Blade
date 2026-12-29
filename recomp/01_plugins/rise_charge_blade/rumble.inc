#ifdef RISE_LS_ITEMS
#define play_blade_rumble(actor, waveform) ((void)0)
#else
#include "rumble_data.h"

static void play_blade_rumble(Word actor, const uint32_t *waveform)
{
    if (!combat_active(actor)) return;
    Word sound = FIELD(Word, base, 0x1896f5c);
    if (!sound || !FIELD(uint8_t, sound, 0x1c20)) return;
    Word pad_address = FIELD(Word, base, 0x183cbfc);
    Word pad = pad_address ? FIELD(Word, pad_address, 0) : 0;
    if (!pad) return;

    /* GU's SDK consumes the same 200 Hz two-band samples as Switch Rise. */
    const float gain[2] = {1.f, 1.f};
    call(0xbac628, pad, 0, (Word)(uintptr_t)waveform, (Word)(uintptr_t)gain);
    call(0xbac764, pad, 0, 0, 0);
#ifdef RISE_CB_TRACE_RUMBLE
    unsigned ident = waveform == rumble_windup ? 25 : waveform == rumble_discharge ? 19 :
        waveform == rumble_phial_burst ? 21 : waveform == rumble_airdash_burst ? 15 :
        waveform == rumble_condensed ? 7 : waveform == rumble_charge_confirm ? 14 : 10;
    forge_log(1, "[rise-cb] rumble %u motion %u frame %.1f", ident,
        (unsigned)FIELD(uint16_t, actor, MAIN_MOTION), (double)FIELD(float, actor, MAIN_FRAME));
#endif
}
#endif
