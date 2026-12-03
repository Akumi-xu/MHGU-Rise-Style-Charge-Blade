"""Additional one-shots resolved from the local Switch event and media banks."""
from build_local_rise_audio import AXE, COMMON, EVENTS

GROUND_IMPACT_TRIGGER = 2624061958
GROUND_IMPACT_EVENT = 1047427874
SWORD_READY_TRIGGER = 1410243370
SWORD_READY_EVENT = 1855369450
SWORD_READY_LOUD = 97
STEAM_B_REQUEST = 100

# Trigger, event, GU fallback request. This excludes positional footsteps,
# sustained effects and situation dialogue assigned to the engine.
WEAPON_TRIGGERS = {
    3240857868: (1389953835, 69),
    3812646009: (2470079132, 69),
    2357786517: (986671369, 69),
    3309912522: (456094511, 69),
    SWORD_READY_TRIGGER: (SWORD_READY_EVENT, 69),
    757822644: (3899135103, 65),
    3840723867: (2622706602, 65),
    GROUND_IMPACT_TRIGGER: (GROUND_IMPACT_EVENT, 76),
    3559096811: (1345659199, 74),
    2419300767: (2819735640, 69),
    2416077121: (1689732426, 76),
    2723399424: (424456379, 74),
    344119104: (1186626749, 65),
    3718389372: (972580300, 69),
    1534434346: (2650258821, 76),
}

SWAP_SWEEP = 1422435439
SWAP_ACCENT = 651073565
SLIDE_BRUSH_TRIGGER = 2370186077
SLIDE_BRUSH = 210270112
LONG_SWORD = "pl_wp_l_swd_com"
# Event, WEM bank, variants from the reference oneoff_110 branch or the
# common bank, short-body target, peak ceiling in dBFS.
EXTRA_EVENTS = (
    (1389953835, COMMON, (31910394,), -28., -16.),
    (2470079132, COMMON, (1006603356, 693195023, 308062980), -23., -11.),
    (986671369, AXE, (161412938, 834598919, 843221105), -21., -11.),
    (456094511, AXE, (1001307851, 205774183, 759877875), -22., -11.),
    (SWORD_READY_EVENT, AXE, (167466354, 976324684), -21., -10.),
    (3899135103, AXE, (712465974,), -20., -10.),
    (2622706602, AXE, (346016152, 300428332), -20., -10.),
    (GROUND_IMPACT_EVENT, COMMON, (985571195,), -21., -10.),
    (1345659199, COMMON, (86653067,), -20., -10.),
    (2819735640, AXE, (976324684,), -23., -12.),
    (1689732426, AXE, (195412125, 5219224), -19., -9.),
    (424456379, COMMON, (592401284, 781152706), -22., -11.),
    (1186626749, AXE, (361489896,), -19., -9.),
    (972580300, COMMON, (700819132, 357913101), -22., -11.),
    (2650258821, COMMON, (419185053,), -20., -10.),
    # Reuse the Switch Skill Swap accents already traced for the LS port.
    (SWAP_SWEEP, LONG_SWORD, (26685911, 619291442, 503901305, 1141096), -19., -9.),
    (SWAP_ACCENT, LONG_SWORD, (66093232, 492321984, 365143845), -17., -7.),
)

BASE_COUNT = sum(len(variants) for _, _, _, variants in EVENTS)
# The guard entrance uses existing shield and sweep samples with isolated
# gains. Keep other actions sharing those samples at their previous levels.
COUNTER_ALIASES = (
    ((244, 245), 3077569812, (0,), 2.5, -5.),
    ((244, 245), 1458032781, (1, 2), 2.0, -5.),
)

# Append after the original 54 requests. The sliding slashes use this
# shared player-prop cue behind the sword, body and ground sounds.
TRAVEL_EVENTS = (
    (SLIDE_BRUSH, "pl_prop", (374064495, 627266340, 37262121), -25., -13.),
)
TRAVEL_ALIASES = (
    ((69, 70), 1132506516, (17,), -3.5, -5.),
    ((244, 245), 1581932623, (16,), -2.5, -5.),
)
# Unconditional cloth, equipment movement and silk sounds from pl_prop /
# pl_wire_action. Keep the older request layout intact for existing installs.
PROP_TRIGGERS = {
    899205349: (1435167447, 79), 1578779220: (421813840, 79),
    2008494067: (1360205634, 79), 3607295004: (1820840108, 79),
    3346757899: (488190223, 79), 3716019589: (1242185858, 79),
    1774956292: (3069813070, 79), 4267442010: (288481827, 79),
    1129427997: (3777612407, 79), 2210577141: (2510500336, 79),
    3818782016: (3777612407, 79), 2329945277: (230348079, 79),
}
SOURCE_EVENTS = (
    (1435167447, "pl_prop", (588315271, 15957289)),
    (421813840, "pl_prop", (127894183, 1001420604)),
    (1360205634, "pl_wire_action", (600994906,)),
    (1820840108, "pl_wire_action", (937169497,)),
    (488190223, "pl_prop", (799660309, 622094443)),
    (1242185858, "pl_prop", (334975051,)),
    (3069813070, "pl_prop", (894404678, 396387210)),
    (288481827, "pl_prop", (248097555, 218012003)),
    (3777612407, "pl_prop", (835957737, 251214686, 730336253)),
    (2510500336, "pl_prop", (268967921, 139101521, 389809327)),
    (230348079, "pl_prop", (882628686, 384246465)),
    # Independent weapon animation (shield) tracks. The loop has its own
    # matched GU stop command immediately after the last playable request.
    (3965925914, COMMON, (732711105,)),
    (2534204683, COMMON, (766523265,)),
    (3459115293, COMMON, (500256621,)),
)
EXTENSIONS = ((EXTRA_EVENTS, COUNTER_ALIASES), (TRAVEL_EVENTS, TRAVEL_ALIASES))


def request_layout():
    requests, pos = {}, BASE_COUNT
    aliases = {}
    for events, group in EXTENSIONS:
        for event, _, variants, _, _ in events:
            requests[event] = (pos, len(variants))
            pos += len(variants)
        for slots, event, sources, _, _ in group:
            for slot in slots:
                aliases[slot, event] = (pos, len(sources))
            pos += len(sources)
    for event, _, variants in SOURCE_EVENTS:
        requests[event] = (pos, len(variants))
        pos += len(variants)
    return requests, aliases
