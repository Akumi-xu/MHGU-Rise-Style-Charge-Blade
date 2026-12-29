struct MedicineDose {
    unsigned item, immediate, gradual;
    bool single_drink, take, sprinkle;
    uint8_t mushroom_effect;
};

enum {
    MEDICINE_NUTRIENTS = 11, MEDICINE_MEGA_NUTRIENTS = 12, MEDICINE_MEGA_DASH_JUICE = 16,
    MEDICINE_MIGHT_PILL = 19, MEDICINE_ADAMANT_PILL = 22,
    MEDICINE_COOL_DRINK = 23, MEDICINE_HOT_DRINK = 24, MEDICINE_PSYCHOSERUM = 26,
    MEDICINE_HUNTER_ART_DRINK = 33, MEDICINE_SUPPLY_HUNTER_ART_DRINK = 1729,
};

static const struct MedicineDose medicine_doses[] = {
    /* PlayerUserDataItemParameter and ItemUserData action types 11/12.
       IDs 1716/1717 are GU's quest supplies for Rise I_0501/I_0502. */
    {.item=9, .immediate=30, .gradual=20}, {.item=1716, .immediate=30, .gradual=20},
    {.item=10, .immediate=30, .gradual=70}, {.item=1717, .immediate=30, .gradual=70},
    /* Single drinks of types 13 and 14 settle in MOT 107. */
    {.item=MEDICINE_ANTIDOTE, .single_drink=true},
    {.item=14, .single_drink=true},
    {.item=MEDICINE_DASH_JUICE, .single_drink=true},
    {.item=17, .single_drink=true}, {.item=18, .single_drink=true},
    {.item=20, .single_drink=true}, {.item=21, .single_drink=true},
    {.item=MEDICINE_ENERGY_DRINK, .single_drink=true},
    /* GU-only consumables use the matching drink or swallow pose while
       the original item ID still selects the native buff and stock cost. */
    {.item=MEDICINE_NUTRIENTS, .single_drink=true}, {.item=MEDICINE_MEGA_NUTRIENTS, .single_drink=true},
    {.item=MEDICINE_MEGA_DASH_JUICE, .single_drink=true},
    {.item=MEDICINE_COOL_DRINK, .single_drink=true}, {.item=MEDICINE_HOT_DRINK, .single_drink=true},
    {.item=MEDICINE_PSYCHOSERUM, .single_drink=true},
    {.item=MEDICINE_HUNTER_ART_DRINK, .single_drink=true},
    {.item=MEDICINE_SUPPLY_HUNTER_ART_DRINK, .single_drink=true},
    /* Take, item action 22. Healing is specified only for curative items. */
    {.item=MEDICINE_HERBAL, .immediate=35, .take=true},
    {.item=MEDICINE_MAX_POTION, .immediate=MEDICINE_FULL_REFILL, .take=true},
    {.item=MEDICINE_ANCIENT, .immediate=MEDICINE_FULL_REFILL, .take=true},
    {.item=MEDICINE_SUPPLY_MAX, .immediate=MEDICINE_FULL_REFILL, .take=true},
    {.item=MEDICINE_MIGHT_PILL, .take=true}, {.item=MEDICINE_ADAMANT_PILL, .take=true},
    {.item=MEDICINE_MIGHT_SEED, .take=true}, {.item=MEDICINE_ADAMANT_SEED, .take=true},
    {.item=MEDICINE_NULBERRY, .take=true},
    {.item=292, .take=true, .mushroom_effect=9, .immediate=30, .gradual=20},
    {.item=293, .take=true, .mushroom_effect=17}, {.item=294, .take=true, .mushroom_effect=20},
    {.item=295, .take=true, .mushroom_effect=14}, {.item=297, .take=true, .mushroom_effect=MEDICINE_DASH_JUICE},
    {.item=298, .take=true, .mushroom_effect=MEDICINE_MAX_POTION, .immediate=MEDICINE_FULL_REFILL},
    /* I_0009/I_0468 and their quest-supply counterparts I_0504/I_0505. */
    {.item=31, .immediate=50, .sprinkle=true}, {.item=1725, .immediate=50, .sprinkle=true},
    {.item=32, .immediate=100, .sprinkle=true}, {.item=1726, .immediate=100, .sprinkle=true},
};

static const struct MedicineDose *medicine_dose(unsigned item)
{
    for (unsigned i = 0; i < sizeof(medicine_doses) / sizeof(*medicine_doses); ++i)
        if (medicine_doses[i].item == item) return &medicine_doses[i];
    return 0;
}

/* These three pills restore the GU health cap through the item dispatcher. */
static bool raises_max_potion_cap(unsigned item)
{
    return item == MEDICINE_MAX_POTION || item == MEDICINE_ANCIENT || item == MEDICINE_SUPPLY_MAX;
}

static bool medicine_can_share(Word actor)
{
    Call status = (Call)(uintptr_t)FIELD(Word, FIELD(Word, actor, 0), 0x1b0);
    return call(0x2864c4, actor, 0xdc, 0, 0) || call(0x2864c4, actor, 0xdb, 0, 0) ||
        call(0x2864c4, actor, 0x10e, 0, 0) || call(0x2864c4, actor, 0x120, 0, 0) ||
        status(actor, 0, 0, 0x800000);
}

static bool single_drink_unneeded(Word actor, unsigned item)
{
    bool unneeded;
    switch (item) {
    case MEDICINE_ANTIDOTE: unneeded = FIELD(int16_t, actor, POISON_REMAINING_TICKS) <= 0; break;
    case 17: unneeded = FIELD(int8_t, actor, 0x2800) >= 5; break;
    case 18: unneeded = FIELD(int8_t, actor, 0x2800) >= 7; break;
    case 20: unneeded = FIELD(int8_t, actor, 0x2801) >= 15; break;
    case 21: unneeded = FIELD(int8_t, actor, 0x2801) >= 25; break;
    default: return false;
    }
    return unneeded && !medicine_can_share(actor);
}

/* GU counterparts of Rise's poison, fireblight and damaging floor. */
static bool medicine_slip_damage(Word actor)
{
    return FIELD(int16_t, actor, POISON_REMAINING_TICKS) > 0 ||
        FIELD(float, actor, FIREBLIGHT_REMAINING) > 0.f ||
        (FIELD(Word, actor, HUNTER_TERRAIN_STATUS) & BURNING_TERRAIN);
}

static bool take_unneeded(Word actor, unsigned item)
{
    const struct MedicineDose *dose = medicine_dose(item);
    if (dose && dose->mushroom_effect) {
        if (dose->mushroom_effect == 9 && medicine_can_share(actor)) return false;
        if (dose->mushroom_effect != 9 && dose->mushroom_effect != MEDICINE_MAX_POTION)
            return single_drink_unneeded(actor, dose->mushroom_effect);
    }
    if (item == MEDICINE_NULBERRY) {
        /* GU's five elemental timers, resistance down and Frenzy buildup. */
        return FIELD(float, actor, FIREBLIGHT_REMAINING) <= 0.f &&
            FIELD(float, actor, 0x28f4) <= 0.f && FIELD(float, actor, 0x28f8) <= 0.f &&
            FIELD(float, actor, 0x28fc) <= 0.f && FIELD(float, actor, 0x2900) <= 0.f &&
            FIELD(float, actor, 0x28c0) <= 0.f && FIELD(float, actor, 0x28c4) <= 0.f &&
            FIELD(int16_t, actor, 0x2984) <= 0 &&
            !medicine_can_share(actor);
    }
    if (!dose || !dose->immediate || item == MEDICINE_ANCIENT) return false;
    if (raises_max_potion_cap(item) && FIELD(int16_t, actor, MEDICINE_MAX_HP) < 150) return false;
    if (FIELD(int16_t, actor, MEDICINE_HP) < FIELD(int16_t, actor, MEDICINE_MAX_HP)) return false;
    if (medicine_slip_damage(actor) ||
        (FIELD(int8_t, actor, BLEEDING_LEVEL) > 0 &&
         !(FIELD(Word, actor, HUNTER_ITEM_STATUS) & BLEEDING_DAMAGE_BLOCKED))) return false;
    Call heat_damage = (Call)(uintptr_t)FIELD(Word, FIELD(Word, actor, 0), 0x1a8);
    Word heat = heat_damage(actor, 0, 0, 0);
    if (heat >= 4 && heat <= 7) return false;
    return item != MEDICINE_HERBAL || !medicine_can_share(actor);
}
