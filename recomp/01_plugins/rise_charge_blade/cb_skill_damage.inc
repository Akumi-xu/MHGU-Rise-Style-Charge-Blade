/* GU 1.4 raw multipliers. Preserve both the chained LS scale and
 * the stock artillery/food calculation. Never change an armor skill,
 * elemental value, motion value, knock-out, exhaust or sharpness. */
typedef float (__attribute__((pcs("aapcs-vfp"))) *CbRawScale)(Word);
static CbRawScale cb_native_scale;
static ImpactPhialPower cb_native_impact;

static unsigned cb_guard_raw(Word actor, unsigned raw)
{
    if (cb_guard.actor != actor || !cb_guard.level || !combat_active(actor)) return raw;
    unsigned value = (unsigned)(raw * cb_guard_power[cb_guard.level] + .5f);
    return value < INT16_MAX ? value : INT16_MAX;
}

static bool cb_slam_collider(Word actor, Word contact)
{
    for (unsigned i = 0; i < sizeof(area_hits) / sizeof(*area_hits); ++i) {
        const struct PhialHit *hit = &area_hits[i];
        if (hit->shell && hit->shell + PHIAL_CONTACT == contact &&
            (hit->row == SAED_SLAM_ROW || hit->row == SAED_COUNTER_SLAM_ROW) &&
            FIELD(Word, contact, 0x70) == actor && find_area_hit(hit->shell) == hit) return true;
    }
    return false;
}

static float __attribute__((pcs("aapcs-vfp"))) cb_raw_scale(Word contact)
{
    float raw = cb_native_scale(contact);
    Word actor = cb_guard.actor;
    if (!actor || (!cb_guard.level && !cb_fast.actor)) return raw;
    bool blade = contact == actor + 0x3020;
    bool teeth = contact == actor + 0x3020 + SAW_HIT_STRIDE;
    if (!blade && !teeth && !(cb_guard.level && cb_slam_collider(actor, contact))) return raw;
    if (!combat_active(actor)) return raw;
    uint16_t id = FIELD(uint16_t, contact, 0x34);
    bool transform = cb_transform_active(actor) && cb_fast.armed &&
        ((blade && cb_fast.id == id) || (teeth && actor == saw_attack_actor && saw_extra_live &&
          saw_extra_hit == id && saw_parent_hit == cb_fast.id));
    float factor = cb_guard_power[cb_guard.level];
    if (transform) factor *= cb_fast_power[cb_fast.level];
#ifdef RISE_CB_TRACE_FEEDBACK
    forge_log(1, "[rise-cb] skill physical mv %u guard %u morph %u scale %.4f -> %.4f",
        FIELD(uint16_t, contact, 0x38), cb_guard.level, transform ? cb_fast.level : 0,
        (double)raw, (double)(raw * factor));
#endif
    return raw * factor;
}

static void cb_impact_power(Word actor, Word mode, Word hit, uint16_t *power, uint8_t *ko, uint8_t *exhaust)
{
    /* This leaf reads the live raw once, truncates, then applies GU's own
       artillery and food. Supply the adjusted input only for that call.
       No mutation remains on return, including the 100-MV inquiry used
       by AED/Pin. Do not multiply the resulting phial damage again. */
    static bool in_impact;
    Word equip = !in_impact && actor && actor == cb_guard.actor && (cb_guard.level || cb_impact_morph > 1)
        && combat_active(actor) ? FIELD(Word, actor, EQUIP_RECORD) : 0;
    unsigned raw = equip ? FIELD(uint16_t, equip, 0x320) : 0;
    unsigned adjusted = (unsigned)(raw * cb_guard_power[cb_guard.level] * cb_fast_power[cb_impact_morph] + .5f);
    if (adjusted > INT16_MAX) adjusted = INT16_MAX;
    if (adjusted != raw) {
        in_impact = true;
        FIELD(uint16_t, equip, 0x320) = adjusted;
    }
    cb_native_impact(actor, mode, hit, power, ko, exhaust);
    if (adjusted != raw) {
        FIELD(uint16_t, equip, 0x320) = raw;
        in_impact = false;
#ifdef RISE_CB_TRACE_FEEDBACK
        forge_log(1, "[rise-cb] impact raw %u -> %u power %u guard %u morph %u", raw, adjusted, *power, cb_guard.level, cb_impact_morph);
#endif
    }
}

static void install_cb_damage_skills(void)
{
    Word raw = base + 0x169548, impact = base + 0x11e01a0;
    Word op = FIELD(Word, raw, 0), target = FIELD(Word, raw, 4);
    bool chained = op == 0xe51ff004 && target && !(target & 3) &&
        FIELD(Word, raw, 8) == 0xeeb70a00 && FIELD(Word, raw, 12) == 0xe5d40010;
    if (chained || (op == 0xe92d4830 && target == 0xe1a04000))
        forge_hook_create((void *)(uintptr_t)raw, (void *)cb_raw_scale, (void **)&cb_native_scale);
    if (FIELD(Word, impact, 0) == 0xe92d4bf0 && FIELD(Word, impact, 4) == 0xed2d8b02)
        forge_hook_create((void *)(uintptr_t)impact, (void *)cb_impact_power, (void **)&cb_native_impact);
    forge_log(cb_native_scale && cb_native_impact ? 1 : 3,
        "[rise-cb] skill damage melee %u impact %u chain %u", !!cb_native_scale, !!cb_native_impact, chained);
}
