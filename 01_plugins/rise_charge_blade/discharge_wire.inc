/* Optional discharge guard. Two wrist-to-rim threads on the shared LS
   bank. No bug, gauge debit, extra hit or independent gameplay timer. */
enum { DG_WIRE_POINTS = 13 };
_Static_assert(SW_N_FLIGHT == 9 && SW_N_RETRACT == 5 && SW_N_RETRACT_GLOW == 5, "Discharge silk geometry");
static struct {
    Word actor, manager;
    unsigned area;
    float age, fade, spread, reach;
    bool thin;
    float paths[4][DG_WIRE_POINTS][3];
} discharge_wire;

static void stop_discharge_wire(Word actor)
{
    for (unsigned i = WIRE_LINE_DISCHARGE; i < WIRE_LINE_COUNT; ++i)
        clear_wire_line((enum WireLineSlot)i, actor);
    discharge_wire.actor = 0;
}

/* Sample at draw time too. The shield crosses wrists during recovery and
   spins during the slam. Keep the tethers on its stationary housing. */
static bool refresh_discharge_wire(Word actor, unsigned slot, unsigned count)
{
    unsigned index = slot - WIRE_LINE_DISCHARGE, side = index & 1u;
    Word model = FIELD(Word, actor, 0x23a4);
    if (actor != discharge_wire.actor || !model || FIELD(Word, model, 0x30) != actor ||
        !(FIELD(uint8_t, actor, DRAWN) & 1) || (count != 5 && count != 9 && count != DG_WIRE_POINTS)) return false;
    Word wrist = pin_joint_matrix(actor, side ? 12 : 8);
    Word center = shield_effect_joint(model, 0);
    if (!wrist || !center) return false;
    float sign = side ? 1.f : -1.f, open = discharge_wire.spread;
    float start[3], tip[3], arc[3], span = 0.f;
    float pulse = hopper_sine((uint16_t)(unsigned)(discharge_wire.age * 1820.f));
    for (unsigned i = 0; i < 3; ++i) {
        float across = sign * FIELD(float, model, 0xb0 + 4*i);
        float normal = FIELD(float, model, 0xc0 + 4*i);
        start[i] = FIELD(float, wrist, 48 + 4*i);
        tip[i] = FIELD(float, center, 48 + 4*i) + (33.f + 18.f * open) * across +
            14.f * normal - 14.f * FIELD(float, model, 0xd0 + 4*i);
        /* Spread across the hunter's silhouette too. A pair spread
           only across the axe disappears when the shield turns edge on. */
        uint16_t facing = FIELD(uint16_t, actor, HEADING);
        float side_axis = i == 1 ? 0.f : i == 0 ? hopper_sine(facing+16384u) : -hopper_sine(facing);
        arc[i] = (23.f + (34.f + 5.f * pulse) * open) * across +
            (14.f + 17.f * open) * normal + (i == 1 ? 12.f + 19.f * open : 0.f) +
            sign * side_axis * open * 31.f;
        float d = tip[i] - start[i];
        span += d*d;
    }
    /* Reject a stale palette on a model swap or area change. */
    if (!(span > 4.f && span < 400.f * 400.f)) return false;
    charge_camera_offset(actor, 26.f, tip);
    for (unsigned v = 0; v < count; ++v) {
        float t = discharge_wire.reach * (float)v / (float)(count - 1);
        for (unsigned i = 0; i < 3; ++i)
            discharge_wire.paths[index][v][i] = start[i] + (tip[i] - start[i]) * t +
                arc[i] * 4.f*t*(1.f-t);
    }
    return true;
}

static void update_discharge_wire(Word actor)
{
    Word manager = actor ? FIELD(Word, base, 0x18509e8) : 0;
    unsigned area = actor ? FIELD(uint8_t, actor, ROLL_AREA) : 0;
    if (discharge_wire.actor && (actor != discharge_wire.actor || manager != discharge_wire.manager ||
        area != discharge_wire.area)) stop_discharge_wire(actor);
    if (!actor || !manager) return;
    enum CbDischargePhase phase = discharge_phase(actor);
    bool fading = phase == CB_DG_NONE;
    float step = FIELD(float, actor, 0x1c);
    if (fading) {
        if (!discharge_wire.actor) return;
        discharge_wire.fade += step;
        if (discharge_wire.fade >= 9.f || !cb_skill_level(CB_DISCHARGE_GUARD)) {
            stop_discharge_wire(actor);
            return;
        }
    } else {
        if (!discharge_wire.actor || discharge_wire.fade > 0.f) {
            discharge_wire.actor = actor;
            discharge_wire.manager = manager;
            discharge_wire.area = area;
            discharge_wire.age = discharge_wire.fade = 0.f;
            discharge_wire.spread = phase == CB_DG_ARMOR ? 0.f : 1.f;
        }
        discharge_wire.thin = phase == CB_DG_ARMOR;
    }
    discharge_wire.age += step;
    float spread = discharge_wire.spread + (discharge_wire.thin ? -step : step) / 6.f;
    discharge_wire.spread = spread > 1.f ? 1.f : spread < 0.f ? 0.f : spread;
    float t = discharge_wire.age < 6.f ? discharge_wire.age / 6.f : 1.f;
    discharge_wire.reach = t * (2.f-t) * (1.f - discharge_wire.fade / 9.f);
    for (unsigned i = 0; i < 4; ++i) {
        enum WireLineSlot slot = (enum WireLineSlot)(WIRE_LINE_DISCHARGE + i);
        /* Only one fine core during the swing, leaving the red rotor clear. */
        if (discharge_wire.thin && i != 0) {
            if (wire_lines[slot].actor) clear_wire_line(slot, actor);
            continue;
        }
        enum WireLineVariant variant = fading ? (i < 2 ? SILK_RETRACT : SILK_RETRACT_GLOW) :
            discharge_wire.thin ? SILK_FLIGHT : i < 2 ? BRUSH_DISCHARGE_CORE : BRUSH_DISCHARGE_AURA;
        if (refresh_discharge_wire(actor, slot, silk_variants[variant].vertices))
            set_wire_path(slot, actor, discharge_wire.paths[i], variant);
        else if (wire_lines[slot].actor) clear_wire_line(slot, actor);
    }
}
