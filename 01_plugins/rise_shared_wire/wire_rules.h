#ifndef RISE_WIRE_RULES_H
#define RISE_WIRE_RULES_H

/* One request can survive the GU damage action's landing transition.
 * The caller owns the hunter, area and menu lifetime. Time is in 60 Hz ticks. */
struct RiseWireRequest { unsigned action; float remaining; };

static inline unsigned rise_recovery_edge(unsigned held, unsigned pressed, unsigned chord)
{
    return (held & chord) == chord && (pressed & chord);
}

static inline unsigned rise_request_ready(struct RiseWireRequest *r, unsigned action, unsigned edge, float step)
{
    if (edge) {
        r->action = action;
        r->remaining = 7.f;
    }
    if (r->remaining <= 0.f || !(r->action == action ||
        (r->action == 4 && action == 119) || (r->action == 5 && action == 120))) {
        r->remaining = 0.f;
        return 0;
    }
    r->remaining -= step > 0.f && step <= 6.f ? step : 1.f;
    return 1;
}

static inline unsigned rise_tumble_window(unsigned physics, unsigned phase, unsigned motion)
{
    return physics == 4 && ((phase == 2 && motion == 0x11c) || (phase == 3 && motion == 0x11d));
}

/* Wirebug Whisperer 3. Wind Mantle is applied by the weapon separately. */
static inline float rise_wire_speed(unsigned grounded, unsigned wirefall)
{
    return (grounded ? 1.2f : 1.f) * (wirefall ? 1.25f : 1.f);
}
#endif
