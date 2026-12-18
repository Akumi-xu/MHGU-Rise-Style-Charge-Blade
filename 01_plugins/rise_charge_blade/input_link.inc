/* Ground links group mapped press edges, including a tap released before
 * its partner. Keep the original 90 ms input clock, independent of hitstop.
 * Each movement owns its link and resets it on bind. */
struct InputLink {
    struct CommandChord chord;
    unsigned provisional;
};

static unsigned link_keys(Word actor, struct InputLink *link, unsigned fresh, unsigned held_modifier)
{
    /* Only the input timer can expire the first edge. A held weapon button
     * is also a valid modifier even when its press has already expired. */
    unsigned first = recent_chord_press(actor, &link->chord, link->chord.first);
    if (!first) link->provisional = 0;
    if (!fresh) return 0;
    unsigned direct = fresh | held_modifier;
    if (direct & (direct - 1)) {
        /* A separate, complete chord must not consume an earlier single. */
        if (!(direct & first)) link->provisional = 0;
        return direct;
    }
    return first | fresh;
}

static void link_single(struct InputLink *link, unsigned fresh, unsigned added)
{
    /* Mashing one button must not extend the original grouping deadline. */
    if (fresh && fresh != link->chord.first) {
        *link = (struct InputLink){0};
        remember_chord_press(&link->chord, fresh);
    }
    if (link->chord.first) link->provisional |= added;
}

static bool link_waiting(Word actor, const struct InputLink *link, unsigned commands)
{
    /* A repeat at the exit frame cannot delay a previously settled tap. */
    return (link->provisional & commands) && waiting_for_chord(actor, &link->chord);
}

static void consume_link(struct InputLink *link, unsigned *commands)
{
    /* Remove only the single contributed by this group. Independently
     * buffered commands still compete in the source movement's order. */
    *commands &= ~link->provisional;
    *link = (struct InputLink){0};
}
