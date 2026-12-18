/* Counter Peak Performance 9102. The four emitters share the right weapon mount
   at birth and keep their particles in world space for the source lifetime. */
static struct CounterBurstParticle {
    float origin[3], rotation[3];
    float path[CPP_RING_POINTS][3];
    bool born, live;
} counter_burst_particles[CPP_RING_PARTICLES];

static struct {
    Word actor, manager;
    unsigned area, random;
    float frame;
    bool casting;
} counter_bursts;

static void clear_counter_bursts(Word actor)
{
    for (unsigned particle = 0; particle < CPP_RING_PARTICLES; ++particle) {
        for (unsigned strand = 0; strand < 2; ++strand)
            clear_wire_line(WIRE_LINE_COUNTER_BURST0 + 2 * particle + strand, actor);
        counter_burst_particles[particle].born = false;
        counter_burst_particles[particle].live = false;
    }
}

static float counter_burst_random(void)
{
    counter_bursts.random = 1664525u * counter_bursts.random + 1013904223u;
    return (float)(counter_bursts.random >> 16) / 65536.f;
}

static void seed_counter_burst(struct CounterBurstParticle *particle, unsigned emitter, const float mount[3])
{
    const float *ellipse = cpp_ring_emitters[emitter].ellipse;
    const float *local = cpp_ring_emitters[emitter].position;
    uint16_t direction = (uint16_t)(counter_burst_random() * 65536.f);
    particle->origin[0] = mount[0] + local[0] + ellipse[0] * hopper_sine(direction);
    particle->origin[1] = mount[1] + local[1] + ellipse[1] + (ellipse[2] - ellipse[1]) * counter_burst_random();
    particle->origin[2] = mount[2] + local[2] + ellipse[3] * hopper_sine(direction + 16384u);
    for (unsigned axis = 0; axis < 3; ++axis) {
        const float *rotation = cpp_ring_emitters[emitter].rotation[axis];
        particle->rotation[axis] = rotation[0] + rotation[1] * (2.f * counter_burst_random() - 1.f);
    }
    particle->born = particle->live = true;
}

static void pose_counter_burst(struct CounterBurstParticle *particle, unsigned emitter, float age)
{
    /* Expose a moving section of the source mesh. It grows from the
       leading tip, then the trailing tip catches up as GU fades the light. */
    float t=age/(float)cpp_ring_emitters[emitter].life;
    float grow=t<.28f ? t/.28f : 1.f;
    float tail=t>.36f ? (t-.36f)/.64f : 0.f;
    float extent=(.44f+.09f*(emitter&1))*(.13f+.87f*grow)*(1.f-.85f*tail*tail);
    float head=.55f+.445f*t;
    float yaw_step = cpp_ring_emitters[emitter].yaw_step;
    float damping = cpp_ring_emitters[emitter].yaw_damping;
    float yaw = particle->rotation[1];
    for (; age >= 1.f; age -= 1.f) {
        yaw += yaw_step;
        yaw_step *= damping;
    }
    yaw += age * yaw_step;
    uint16_t xangle = (uint16_t)(int)(particle->rotation[0] * 10430.37835f);
    uint16_t yangle = (uint16_t)(int)(yaw * 10430.37835f);
    uint16_t zangle = (uint16_t)(int)(particle->rotation[2] * 10430.37835f);
    float sx = hopper_sine(xangle), cx = hopper_sine(xangle + 16384u);
    float sy = hopper_sine(yangle), cy = hopper_sine(yangle + 16384u);
    float sz = hopper_sine(zangle), cz = hopper_sine(zangle + 16384u);
    float scale = cpp_ring_emitters[emitter].scale;
    unsigned mesh = cpp_ring_emitters[emitter].mesh;
    unsigned strand=emitter&1;
    for (unsigned i = 0; i < CPP_RING_POINTS; ++i) {
        float sample=(head-extent)*(CPP_RING_POINTS-1)+extent*i;
        unsigned a=(unsigned)sample;
        const float (*src)[3]=cpp_ring_strands[mesh][strand];
        float v[3];
        for (unsigned k=0;k<3;++k)
            v[k]=src[a][k]+(sample-a)*(src[a+1][k]-src[a][k]);
        /* Apply the two randomized tilts before the world-space spin. */
        float x = cz * v[0] - sz * v[1], y = sz * v[0] + cz * v[1];
        float z = sx * y + cx * v[2];
        particle->path[i][0] = particle->origin[0] + scale * (cy * x + sy * z);
        particle->path[i][1] = particle->origin[1] + scale * (cx * y - sx * v[2]);
        particle->path[i][2] = particle->origin[2] + scale * (cy * z - sy * x);
    }
}

static void update_counter_bursts(Word actor)
{
    Word manager = actor ? FIELD(Word, base, 0x18509e8) : 0;
    unsigned area = actor ? FIELD(uint8_t, actor, ROLL_AREA) : 0;
    bool casting = actor && counter_wire_guard(actor);
    float frame = actor ? FIELD(float, actor, MAIN_FRAME) : 0.f;
    if (!counter_bursts.actor && (!casting || frame >= CPP_RING_END)) return;
    if (counter_bursts.actor != actor || counter_bursts.manager != manager || counter_bursts.area != area ||
        (casting && (!counter_bursts.casting || frame + 1.f < counter_bursts.frame))) {
        clear_counter_bursts(actor);
        counter_bursts.actor = casting ? actor : 0;
        counter_bursts.manager = manager;
        counter_bursts.area = area;
        counter_bursts.random ^= (unsigned)(actor + 1);
    }
    counter_bursts.casting = casting;
    if (!counter_bursts.actor) return;
    float previous = counter_bursts.frame;
    counter_bursts.frame = casting ? frame : previous + FIELD(float, actor, 0x1c);
    if (counter_bursts.frame >= CPP_RING_END) {
        if (previous < CPP_RING_END) clear_counter_bursts(actor);
        if (!casting) counter_bursts.actor = 0;
        return;
    }
    float mount[3];
    bool have_mount = casting && counter_wire_mount(actor, mount);
    unsigned slot = 0;
    for (unsigned emitter = 0; emitter < sizeof(cpp_ring_emitters) / sizeof(cpp_ring_emitters[0]); ++emitter) {
        for (unsigned i = 0; i < cpp_ring_emitters[emitter].particles; ++i, ++slot) {
            /* The source pairs two rings on every overlapping beat.
               Keep one moving filament per four frames. */
            if (emitter && i<2) continue;
            unsigned birth = cpp_ring_emitters[emitter].delay + i * cpp_ring_emitters[emitter].interval;
            float age = counter_bursts.frame - (float)birth;
            if (age < 0.f) continue;
            struct CounterBurstParticle *particle = &counter_burst_particles[slot];
            unsigned line_slot = WIRE_LINE_COUNTER_BURST0 + 2 * slot;
            if (age >= (float)cpp_ring_emitters[emitter].life) {
                if (particle->live) {
                    clear_wire_line(line_slot, actor);
                    clear_wire_line(line_slot + 1, actor);
                }
                particle->live = false;
                continue;
            }
            if (!particle->born && have_mount) {
                seed_counter_burst(particle, emitter, mount);
                forge_log(1, "[rise-cb] counter ring %u/%u at %.1f (source F%u)",
                    emitter + 1, i + 1, (double)counter_bursts.frame, birth);
            }
            if (!particle->live) continue;
            pose_counter_burst(particle, emitter, age);
            enum WireLineVariant variant = SILK_RING_4 + 4 - (unsigned)cpp_ring_emitters[emitter].scale;
            /* The GU strip faces the camera. Use one of the two original
               crossed planes so the same core is not drawn twice. */
            set_wire_path(line_slot+1, actor, particle->path, SILK_RING_GLOW);
            set_wire_path(line_slot, actor, particle->path, variant);
        }
    }
}
