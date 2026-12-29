/* Native jumps keep their lip test, flight, steering and collision.
 * Observe one uninterrupted 4:0/1/14 before reusing the Field land clips.
 * No silk cost, launch or synthetic floor contact is involved. */
static struct {
    Word actor;
    unsigned area, action;
    float air;
} cb_fall;

static void cb_field_contact(Word actor)
{
    unsigned area = FIELD(uint8_t,actor,ROLL_AREA);
    unsigned action = FIELD(uint16_t,actor,ACTION_NO);
    bool current = cb_fall.actor == actor && cb_fall.area == area;
    if (area == 0xff || !hopper_ready || !combat_active(actor) ||
        (FIELD(uint8_t,actor,DRAWN)&1) || FIELD(uint8_t,actor,0x31e0) ||
        (FIELD(Word,actor,0x2514)&0x400)) {
        cb_fall.actor = 0;
        return;
    }
    if (FIELD(uint16_t,actor,ACTION_GROUP) == 4 && FIELD(uint8_t,actor,PHYSICS_MODE) == 2 &&
        (action == LEDGE_NATIVE_JUMP || action == LEDGE_NATIVE_DROP || action == LEDGE_NATIVE_ROLL_JUMP)) {
        if (!current) cb_fall.air = 0.f;
        cb_fall.actor = actor;
        cb_fall.area = area;
        cb_fall.action = action;
        cb_fall.air += cb_passive_step(actor);
        return;
    }
    cb_fall.actor = 0;
    /* 30237: running land 2:23 MOT16, neutral/light 4:3 MOT62,
     * neutral/high 4:2 MOT19. Unknown contacts stay with GU. */
    unsigned motion_id = FIELD(uint16_t,actor,MAIN_MOTION);
    bool landed = (is_action(actor,2,23) && motion_id == 16) ||
                  (is_action(actor,4,3) && motion_id == 62) ||
                  (is_action(actor,4,2) && motion_id == 19);
    if (!current || !landed ||
        FIELD(uint16_t,actor,PREVIOUS_ACTION_GROUP) != 4 ||
        FIELD(uint16_t,actor,PREVIOUS_ACTION_NO) != cb_fall.action ||
        !field_safe_ground(actor) || radial_owns_input(actor) || dash_bound(actor)) return;
    bool moving = FIELD(uint16_t,actor,STICK_MAGNITUDE) >= FIELD_STICK_MIN;
    const struct CbFsmEdge *e = cb_fall_land(cb_fall.air,moving);
    if (!e) return;
    enum WireLanding landing = WIRE_LIGHT_WAIT;
    while (landing <= WIRE_LARGE_RUN && cb_wire_land_node(landing,0) != e->to) ++landing;
    if (landing > WIRE_LARGE_RUN) return;
    const struct WireLandMotion *motion = &wire_land_motions[landing];
    unsigned slot = motion->slot;
    if (!contains_motion_set(actor,&slot,1)) return;
    request_action(actor,16,SCROLL_ACTION);
    if (!is_action(actor,16,SCROLL_ACTION)) return;
    wiredash.actor = actor;
    wiredash.gravity = FIELD(float,actor,GRAVITY);
    wiredash.land_basis = wiredash.land_heading = FIELD(uint16_t,actor,HEADING);
    wiredash.natural_land = true;
    if (!stage_wire_landing(actor,landing,slot,motion->length,e->blend)) {
        wiredash.actor = 0;
        request_action(actor,1,0);
        return;
    }
    if (cb_ground_sample_valid(actor)) update_wire_landing(actor,0.f,cb_sample.new_physical,cb_sample.physical);
}
