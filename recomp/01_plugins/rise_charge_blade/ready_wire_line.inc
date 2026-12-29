/* Ready Stance calls two EPV 600 connectors and one EPV 601 support effect. */
enum { READY_CONNECT_SIDES = 2, READY_CONNECT_POINTS = 9 };
static struct {
    Word actor, manager;
    unsigned area;
    unsigned seed;
    float age, release;
    float connector_amount;
    float connectors[READY_CONNECT_SIDES][READY_CONNECT_POINTS][3];
    unsigned connector_points;
    bool active, connecting;
} ready_wire;
static void clear_ready_wire(Word actor)
{
    (void)actor;
    ready_wire.actor = 0;
    ready_wire.active = false;
}

static void refresh_ready_wire_path(Word actor, unsigned index)
{
    Word shield = FIELD(Word, actor, 0x23a4), blade = FIELD(Word, actor, 0x23a0);
    if (!shield || !blade || FIELD(Word, shield, 0x30) != actor || FIELD(Word, blade, 0x30) != actor)
        return;
    float side = index % READY_CONNECT_SIDES ? 1.f : -1.f;
    float face = side; /* Keep each halo on its filament. */
    float (*points)[3] = ready_wire.connectors[index];
    uint16_t twist = (uint16_t)((unsigned)(ready_wire.age * 12014.f) & 0xffffu);
    float bend = ready_wire.connector_points == READY_CONNECT_POINTS ? 3.f * hopper_sine(twist) : 0.f;
    float sword_grip[3], shield_tip[3], clearance[3];
    for (unsigned axis = 0; axis < 3; ++axis) {
        float across = side * FIELD(float, shield, 0xb0 + axis * 4);
        float outward = FIELD(float, shield, 0xc0 + axis * 4);
        shield_tip[axis] = FIELD(float, shield, 0xe0 + axis * 4) +
            80.f * FIELD(float, shield, 0xd0 + axis * 4) + 28.f * across;
        sword_grip[axis] = FIELD(float, blade, 0xe0 + axis * 4) +
            20.f * FIELD(float, blade, 0xd0 + axis * 4) + 4.f * across;
        /* GU joins both weapon matrices in this pose. Bow out around the
           shield, keeping the two crossed strips on opposite shield faces. */
        clearance[axis] = 48.f * across + (39.f * face + bend) * outward;
    }
    for (unsigned vertex = 0; vertex < ready_wire.connector_points; ++vertex) {
        float t = ready_wire.connector_amount * (float)vertex / (float)(ready_wire.connector_points - 1);
        float arch = 4.f * t * (1.f - t);
        for (unsigned axis = 0; axis < 3; ++axis)
            points[vertex][axis] = sword_grip[axis] + t * (shield_tip[axis] - sword_grip[axis]) + arch * clearance[axis];
    }
}
static bool cb_ready_scene(Word actor,float amount)
{
    if(ready_wire.age<10.f)return false;
    CbWeaponRequest p=cb_at(CB_SCENE_STANCE,0,0,ready_wire.seed,ready_wire.age);
    if(!weapon_basis(actor,&p,false,3))return false;
    for(unsigned i=0;i<3;i++){
        p.scene.center[i]+=80.f*p.axis[2][i];
        p.scene.attach[i]+=50.f*p.axis[2][i];
    }
    p.scene.scale=amount;
    if(ready_wire.age>=20.f){
        ready_wire.connector_points=READY_CONNECT_POINTS;
        ready_wire.connector_amount=amount;
        for(unsigned i=0;i<READY_CONNECT_SIDES;i++)refresh_ready_wire_path(actor,i);
        p.scene.variant=(Word)(uintptr_t)ready_wire.connectors;
    }
    return cb_weapon_request(actor,&p);
}

static void update_ready_wire_line(Word actor)
{
    unsigned area = actor ? FIELD(uint8_t, actor, ROLL_AREA) : 0;
    Word manager = FIELD(Word, base, 0x18509e8);
    if (ready_wire.actor && (ready_wire.actor != actor || ready_wire.manager != manager || ready_wire.area != area))
        clear_ready_wire(actor);
    if (!actor) return;
    /* The native light/medium response hands off to MOT 183 on its next
       update. Preserve the current effects during this transient phase. */
    if (ready_actor == actor && ready_phase == READY_HIT) return;

    float frame = FIELD(float, actor, MAIN_FRAME);
    bool holding = ready_bound(actor) && frame >= 0.f && frame < 110.f &&
        ready_phase != READY_ED1 && ready_phase != READY_ED2;
    float step = FIELD(float, actor, 0x1c);
    if (!holding) {
        if (!ready_wire.actor) return;
        ready_wire.active = false;
        if (!ready_wire.connecting || (ready_wire.release += step) >= 10.f)
            clear_ready_wire(actor);
        else if (!cb_ready_scene(actor,1.f-ready_wire.release/10.f)) clear_ready_wire(actor);
        return;
    }

    /* The source gate is local to each motion. The emission clock begins
       only when that gate opens, and survives transitions while it stays on. */
    if (!ready_wire.active) {
        if (ready_wire.actor) clear_ready_wire(actor);
        ready_wire.actor = actor;
        ready_wire.manager = manager;
        ready_wire.area = area;
        ready_wire.age = 0.f;
        ready_wire.release = 0.f;
        ready_wire.active = true;
        ready_wire.seed=next_effect_seed();
        ready_wire.connecting=false;
    } else {
        ready_wire.age += step;
    }
    Word shield = FIELD(Word, actor, 0x23a4), blade = FIELD(Word, actor, 0x23a0);
    if (!shield || !blade || FIELD(Word, shield, 0x30) != actor || FIELD(Word, blade, 0x30) != actor) {
        clear_ready_wire(actor);
        return;
    }
    float age = ready_wire.age;
    ready_wire.connecting = cb_ready_scene(actor,1.f) && age>=20.f;
}
