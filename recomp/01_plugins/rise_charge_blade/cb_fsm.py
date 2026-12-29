"""Derive ordered Charge Blade routes from the local Steam and Switch ChargeAxe graphs.

python cb_fsm.py --show 4068 4069 --cmd 4
python cb_fsm.py --show 245 278 277
python cb_fsm.py --write       # compare both decoded sources before generating
python cb_fsm.py --check       # also compare with the checked-in C table
"""
import argparse
from pathlib import Path
import struct
from typing import NamedTuple

from audit_weapon_armor import FSM, REASY, MotfsmFile, MotfsmGraph, motions

HEADER = Path(__file__).with_name("cb_fsm_data.h")
STEAM = motions.ROOT / ".tools/mhrs_pc/extracted/natives/stm" / FSM
SCHEMA = REASY / "source/resources/data/dumps/rszmhrise.json"
CMD, STICK, END, START, AUTO, OTHER = range(1, 7)
KINDS = ("", "CMD", "STICK", "END", "START", "AUTO", "OTHER")
COMMANDS = ("PlayerFsm2CommandChargeAxe", "PlayerFsm2Command")

# Keep all outgoing candidates of each source, including hand-offs to nodes
# outside the ground slice. Descend through the selected move's sub-states.
# Only the common idle itself is needed. Its unarmed idle specials are not
# part of these routes. Weapon branches include their motion sub-states.
WEAPON = (11, 12, 135)                        # sword, guard, axe
GROUND = (2, 3, 4, 5, 7, 22, 23, 24, 25, 33, 34, 35, *range(67,76),
          94, 111, 112, 117, 136, 137, 138)
AIR = (13, 15, 19, 20, 21, 26, 27, 28, 29, 30, 31, 38, 46, 47, 48, 49, 50, *range(76,82), 82)
REACTIONS = (*range(327,343), 345, *range(352,359), 360)  # directional hits, roar, wind, launch


class Edge(NamedTuple):
    source: int
    to: int
    cmd: int
    begin: int
    end: int
    pre: int
    cut: int
    entry: int
    blend: int
    kind: int
    turn: int
    limit: int
    flags: int
    condition: int
    common: int


def switch_source():
    # The audited patch_015 entry identifies the file. Check later overlays
    # by their stored directory key, without extracting a copy to disk.
    base = motions.RISE_PAK.with_name("re_chunk_000.pak.patch_015.pak")
    source, index = base, 62
    with base.open("rb") as stream:
        stream.seek(12 + 48 * index + 4)
        key = stream.read(8)
    for patch in sorted(base.parent.glob("re_chunk_000.pak.patch_*.pak")):
        if patch.name <= base.name:
            continue
        with patch.open("rb") as stream:
            magic, version, count = struct.unpack("<4sII", stream.read(12))
            if (magic, version) != (b"KPKA", 4):
                raise ValueError(patch)
            for i, (item,) in enumerate(struct.iter_unpack("<4x8s36x", stream.read(48 * count))):
                if item == key:
                    source, index = patch, i
    pak = motions.Pak(source)
    try:
        print(f"Switch: {source.name} #{index}")
        return pak.data(index)
    finally:
        pak.f.close()


def fields(obj):
    if obj is None:
        return "", {}
    name = obj.class_name.rsplit(".", 1)[-1]
    return name.removeprefix("PlayerFsm2Action").removeprefix("PlayerFsm2Condition"), {
        f.name: f.value for f in obj.fields if f.name not in ("v0_UID", "v0_ID", "v1_GUID", "v1_ID")
    }


def integer(x):
    if not 0 <= x <= 65535 or int(x) != x:
        raise ValueError(f"Not an unsigned frame or index: {x}")
    return int(x)


def node_info(doc, node):
    attrs = {}
    for ref in node.actions:
        name, data = fields(doc.references.action(ref.id_hash, ref.ex_id))
        if name in ("PlayerPlayMotion2", "PlayerPlayMotion2OverrideTransition", "MotionAngle",
                    "Angle", "PlayerFsm2HormDir", "AngleSpeed") and data["v0_Enabled"]:
            if name.startswith("PlayerPlayMotion2"):
                name = "play"
                # 1842 repeats the same clip with a transition override.
                data = {k: data[k] for k in ("v3_BankID", "v4_MotionID")}
            if name in attrs and attrs[name] != data:
                raise ValueError((node.name, name))
            attrs[name] = data
    motion = attrs.get("play", {})
    rotation = attrs.get("MotionAngle", {})
    base = integer(rotation.get("_BaseAngle", 0)) * (1 if rotation.get("_isRightRot") else -1)
    return (integer(motion.get("v4_MotionID", 0)), base, motion.get("v3_BankID", -1),
            attrs.get("Angle", {}).get("type", -1), attrs.get("PlayerFsm2HormDir", {}).get("mType", -1),
            attrs.get("AngleSpeed", {}).get("_Type", -1))


def decode_edge(doc, graph, e, timings, conditions):
    node = graph.nodes[e.source]
    if e.kind == "state":
        state = node.states[e.position]
        cut, entry, blend, flags = timings[state.TransitionMaps]
        events = state.mStates.values
    elif e.kind == "start":
        cut = entry = blend = flags = 0
        events = node.transitions[e.position].mStartTransitionEvent.values
    else:
        raise ValueError(e)
    angles = set()
    for ref in events:
        name, data = fields(doc.references.object_instance("transition_events", ref))
        if name == "PlayerFsm2EventStateInitOption" and data["v1_Enabled"]:
            angles.add((data["_AngleSetType"], data["_LimitAngle"]))
    if len(angles) > 1:
        raise ValueError((e, angles))
    turn, degrees = next(iter(angles), (0, 0))
    name, data = fields(doc.references.object_instance("conditions", e.condition))
    if not name and e.condition not in (-1, 0xffffffff):
        raise ValueError(f"Unresolved condition on {e}")
    cmd = data.pop("CmdType", data.pop("_stickInputType", -1))
    begin = data.pop("StartFrame", data.pop("CkFrame", data.pop("_StartFrame", 0)))
    end = data.pop("EndFrame", data.pop("_CkEndFrame", data.pop("_EndFrame", 0)))
    pre = data.pop("PreFrame", 0)
    common = data.pop("_ConditionCommonEnum", 0)
    # A conditional entry is not an unconditional START. Keep the raw test
    # for inspection and require an explicit handler before using it.
    if not name:
        kind = START if e.kind == "start" else AUTO
    elif e.kind == "start" or not data.get("v2_Condition"):
        kind = OTHER
    elif name in COMMANDS:
        kind = CMD
    elif name in ("Stick", "SuccessCommandStick"):
        kind = STICK
    elif name == "Fsm2ConditionMotionEnd":
        kind = END
    else:
        kind = OTHER
    descriptor = (e.kind, name, tuple(sorted(data.items()))) if name else ()
    condition = conditions.setdefault(descriptor, len(conditions))
    args = tuple(map(integer, (begin, end, pre, cut, entry, blend)))
    return Edge(e.source, e.target, cmd, *args, kind, turn, integer(round(degrees * 65536 / 360)),
                flags, condition, common)


def extract(raw, switch=False):
    doc = MotfsmFile()
    doc.set_rsz_type_info_path(SCHEMA)
    doc.read(raw)
    # REasy resolves RSZ types lazily. Change only this process's in-memory
    # enum schema while reading the Switch graph (same layout as Steam).
    flag = doc.type_registry.get_type_info(0x320b4a45)
    if not flag["name"].endswith("PlayerFsm2ActionSetPlBaseActionFlag"):
        raise ValueError("Unexpected base action type")
    original = flag["crc"]
    try:
        if switch:
            flag["crc"] = "15902356"
        return read_graph(doc, raw)
    finally:
        flag["crc"] = original


def read_graph(doc, raw):
    graph = MotfsmGraph(doc)
    start, table = struct.unpack_from("<QQ", raw, 24)
    count, size = struct.unpack_from("<II", raw, 48)
    if len(graph.nodes) != 4844 or table + 36 * size != len(raw):
        raise ValueError("Unexpected ChargeAxe graph or transition layout")
    timings = {}
    for key, index in struct.iter_unpack("<Ii", raw[start:start + 8 * count]):
        if not 0 <= index < size:
            raise ValueError((key, index))
        flags, cut, entry, blend = struct.unpack_from("<Ifff", raw, table + 36 * index + 4)
        timings[key] = cut, entry, blend, flags

    selected = {1}
    pending = [*WEAPON, *GROUND, *AIR, *REACTIONS]
    while pending:
        i = pending.pop()
        if i not in selected:
            selected.add(i)
            pending.extend(graph.children(i))
    nodes, paths, edges, conditions = {}, {}, [], {(): 0}
    for i in sorted(selected):
        if graph.issues[i]:
            raise ValueError((i, graph.issues[i]))
        paths[i] = graph.path(i)
        first = len(edges)
        for e in graph.outgoing[i]:
            if e.kind != "child":  # hierarchy is not an executable branch
                edges.append(decode_edge(doc, graph, e, timings, conditions))
        nodes[i] = (i, graph.parents[i], first, len(edges) - first, *node_info(doc, graph.nodes[i]))
    if len(conditions) > 256 or len(edges) > 65535:
        raise ValueError("C table index overflow")
    return nodes, paths, edges, tuple(conditions)


def verify(nodes, paths, edges, conditions):
    def select(source, kind, cmd=-1):
        first, n = nodes[source][2:4]
        return [(e.to, e.begin, e.end, e.pre, e.cut, e.entry, e.blend, e.turn, e.limit)
                for e in edges[first:first + n] if (e.kind, e.cmd) == (kind, cmd)]

    checks = {
        (1842, CMD, 2): [(1845, 4, 0, 4, 0, 0, 10, 3, 0)],
        (1843, END): [(1859, 0, 0, 0, 0, 26, 0, 0, 0)],
        (2409, CMD, 24): [(5, 96, 0, 4, 0, 0, 10, 3, 0)],
        (2409, STICK, 1): [(1859, 90, 999, 0, 0, 0, 20, 0, 0)],
        (458, CMD, 5): [(287, 40, 0, 10, 0, 0, 10, 0, 0)],
        (4375, CMD, 3): [(4376, 26, 30, 26, 0, 0, 10, 0, 0)],
        (4376, END): [(4003, 0, 0, 0, 0, 30, 0, 0, 0)],
        (669, CMD, 29): [(20, 10, 0, 10, 0, 0, 10, 0, 0)],
        (4074, END): [(4020, 0, 0, 0, 0, 66, 0, 0, 0)],
        (4077, STICK, 3): [(4084, 12, 999, 0, 0, 34, 10, 0, 0)],
        (4078, STICK, 3): [(4084, 12, 999, 0, 0, 68, 16, 0, 0)],
        (4080, STICK, 3): [(4084, 16, 999, 0, 0, 0, 10, 0, 0)],
        (4081, STICK, 3): [(4084, 16, 999, 0, 0, 60, 16, 0, 0)],
        (4073, END): [(4069, 0, 0, 0, 0, 30, 0, 0, 0)],
        (4068, CMD, 4): [(4070, 44, 80, 5, 0, 0, 10, 2, 5461)],
        (4069, CMD, 4): [(4070, 44, 80, 5, 0, 0, 4, 2, 5461)],
        (4070, END): [(288, 0, 0, 0, 0, 10, 0, 0, 0)],
        (4048, CMD, 81): [(290, 36, 66, 18, 0, 0, 10, 0, 0)],
        (4170, STICK, 15): [(4172, 42, 999, 0, 0, 0, 10, 0, 0)],
        (4170, END): [(4173, 0, 0, 0, 42, 0, 0, 0, 0)],
        (4175, AUTO): [(4168, 0, 0, 0, 0, 43, 0, 4, 10923)],
        (245, STICK, 3): [(278, 36, 36, 0, 0, 0, 10, 0, 0), (257, 54, 999, 0, 0, 4, 10, 1, 0)],
        (277, END): [(799, 0, 0, 0, 49, 2, 10, 0, 0)],
        (4243, CMD, 2): [(4248, 178, 198, 60, 0, 0, 6, 2, 5461),
                         (4247, 106, 132, 20, 0, 0, 6, 2, 5461)],
        (360, AUTO): [(345, 0, 0, 0, 0, 0, 10, 0, 0)],
        (581, END): [(360, 0, 0, 0, 56, 0, 10, 0, 0)],
        (1132, END): [(360, 0, 0, 0, 70, 0, 10, 0, 0)],
        (560, CMD, 4): [(283, 30, 0, 20, 0, 0, 10, 1, 0)],
        (1127, CMD, 2): [(1095, 0, 0, 0, 0, 0, 10, 0, 0)],
        (1073, CMD, 22): [(1071, 40, 0, 20, 0, 0, 10, 0, 0)],
        (1898, CMD, 22): [(1922, 20, 0, 20, 0, 0, 10, 3, 0)],
        (4295, END): [(4299, 0, 0, 0, 86, 88, 6, 0, 0)],
        (4325, STICK, 3): [(4084, 8, 999, 0, 0, 33, 5, 0, 0)],
        (4229, END): [(4371, 0, 0, 0, 0, 128, 0, 0, 0)],
        (4621, END): [(4622, 0, 0, 0, 26, 88, 10, 0, 0)],
    }
    for key, expected in checks.items():
        if select(*key) != expected:
            raise ValueError((paths[key[0]], key, select(*key), expected))
    # The neutral branches preserve the direction of the hit, then join
    # the same cast as the steered stick without a second turn.
    for first,neutral,group in ((76,78,49),(79,81,50)):
        for node in (first,first+1):
            if ([(x[0],x[7]) for x in select(node,STICK,4)] != [(neutral,16+node-first)] or
                [(x[0],x[7]) for x in select(node,AUTO)] != [(group,3)]):
                raise ValueError(f"Wirefall direction changed at {node}")
        if [x[0] for x in select(neutral,AUTO)] != [group]:
            raise ValueError(f"Wirefall cast lost at {neutral}")
    # These share the same motion, but wire commands move behind the regular
    # attacks on the draw path. A sort by key or by time would break this.
    for i, expected in ((4068, [24, 196, 37, 37, 38, 38, 6, 5, 31, 4]),
                        (4069, [24, 196, 6, 5, 31, 4])):
        first = nodes[i][2]
        if [e.cmd for e in edges[first:first + len(expected)]] != expected:
            raise ValueError(f"Wrong candidate order: {i}")
    for n in nodes.values():
        if not (-32768 <= n[5] <= 32767 and all(-128 <= x <= 127 for x in n[6:])):
            raise ValueError(("Node data out of range",n))
    for e in edges:
        if not (-32768 <= e.cmd <= 32767 and 0 <= e.turn <= 255 and 0 <= e.common <= 255):
            raise ValueError(("Edge data out of range",e))
        if e.kind in (AUTO, START) and e.condition:
            raise ValueError("Lost conditional selector")
        if e.kind == STICK and e.source in (246, 3993) and conditions[e.condition][1] != "SuccessCommandStick":
            raise ValueError("Escape selector lost its recorded stick")


def describe(test):
    if not test:
        return "unconditional"
    branch, name, attrs = test
    fields = [f"{key}={value}" for key, value in attrs
              if not (key == "v2_Condition" and value is True)]
    return " ".join([branch, name, *fields])


def show(table, selected, cmd):
    nodes, paths, edges, tests = table
    for i in selected:
        if i not in nodes:
            raise ValueError(f"Node {i} is outside the ground slice")
        _, parent, first, n, motion, base, bank, angle, homing, speed = nodes[i]
        print(f"{i} {paths[i]} parent={parent} motion={bank}/{motion} "
              f"base={base} angle={angle} homing={homing} speed={speed}")
        for j, e in enumerate(edges[first:first + n]):
            if cmd is not None and e.cmd != cmd:
                continue
            test = tests[e.condition]
            if e.kind == OTHER:
                label = describe(test)
            elif e.kind in (CMD, STICK):
                _, name, attrs = test
                # Only print the distinguishing options. The full condition
                # dictionary is at the top of the generated header.
                label = name.removeprefix("PlayerFsm2Command") or "Common"
                options = dict(attrs)
                if not options.get("_IsOptionDirectionType", True):
                    label += " optionDir=0"
                if options.get("_IsForMr"):
                    label += " MR"
                if options.get("atkType"):
                    label += f" atk={options['atkType']} replace={options['replaceType']} wire={options['_WireSkill']}"
            else:
                label = ""
            print(f"  {j:2} {KINDS[e.kind]:5} {e.cmd:3} -> {e.to:4}  F{e.begin}-{e.end} pre={e.pre}"
                  f" cut={e.cut} entry={e.entry} blend={e.blend} turn={e.turn}/{e.limit}"
                  f" common={e.common} flags={e.flags} #{e.condition} {label}".rstrip())


PROLOGUE = """/* Generated by cb_fsm.py --write. Source motion frames, 65536 angle units/turn.
 * end=0: no explicit upper bound. cut=0: no explicit motion cutoff.
 * A missing node is a hand-off. OTHER requires a dedicated condition check.
 * START only selects an unconditional child on entry. AUTO is a state edge.
 * STICK on 246/3993 reads SuccessCommandStick, not the current stick.
 */
#ifndef CB_FSM_DATA_H
#define CB_FSM_DATA_H
#include <stdint.h>
enum { CB_FSM_CMD=1, CB_FSM_STICK, CB_FSM_END, CB_FSM_START, CB_FSM_AUTO, CB_FSM_OTHER };
struct CbFsmEdge {
    uint16_t from, to;
    int16_t cmd;
    uint16_t begin, end, pre, cut, entry, blend;
    uint8_t kind, turn;
    uint16_t limit;
    uint32_t flags;
    uint8_t condition, common;
};
/* base_deg: MotionAngle (+right). -1 on the last four fields means absent.
 * speed is AngleSpeed._Type, not a motion playback multiplier. */
struct CbFsmNode {
    uint16_t id, parent, first, count, motion;
    int16_t base_deg;
    int8_t bank, angle, homing, speed;
};
/* condition index, with common (_ConditionCommonEnum) stored per edge:"""

LOOKUP = """
static inline const struct CbFsmNode *cb_fsm_node(uint16_t id)
{
    unsigned lo = 0, hi = sizeof(cb_fsm_nodes) / sizeof(cb_fsm_nodes[0]);
    while (lo < hi) {
        unsigned mid = lo + (hi - lo) / 2;
        const struct CbFsmNode *n = &cb_fsm_nodes[mid];
        if (n->id == id) return n;
        if (n->id < id) lo = mid + 1;
        else hi = mid;
    }
    return 0;
}

static inline const struct CbFsmEdge *cb_fsm_find(uint16_t from, unsigned *count)
{
    const struct CbFsmNode *n = cb_fsm_node(from);
    *count = n ? n->count : 0;
    return *count ? cb_fsm_edges + n->first : 0;
}
#endif
"""


def render(table):
    nodes, _, edges, tests = table
    lines = [PROLOGUE, *(f" * {i}: {describe(test)}" for i, test in enumerate(tests)), " */"]
    for name, decl, rows in (("edges", "Edge", edges), ("nodes", "Node", nodes.values())):
        lines.append(f"static const struct CbFsm{decl} cb_fsm_{name}[] = {{")
        lines.extend("{" + ",".join(map(str, row)) + "}," for row in rows)
        lines.append("};")
    return "\n".join([*lines, LOOKUP])


def main():
    parser = argparse.ArgumentParser(description=__doc__, formatter_class=argparse.RawDescriptionHelpFormatter)
    group = parser.add_mutually_exclusive_group(required=True)
    group.add_argument("--write", action="store_true")
    group.add_argument("--check", action="store_true")
    group.add_argument("--show", nargs="+", type=int, metavar="NODE", help="query the Steam graph")
    parser.add_argument("--cmd", type=int, help="filter --show by command or stick code")
    args = parser.parse_args()
    if args.cmd is not None and not args.show:
        parser.error("--cmd requires --show")
    table = extract(STEAM.read_bytes())
    if args.show:
        show(table, args.show, args.cmd)
        return
    verify(*table)
    other = extract(switch_source(), switch=True)
    for label, steam, switch in zip(("nodes", "paths", "edges", "conditions"), table, other):
        if steam != switch:
            raise ValueError(f"Steam/Switch mismatch in {label}")
    content = render(table)
    if args.write:
        if HEADER.exists() and not HEADER.read_text(encoding="utf8").startswith("/* Generated by cb_fsm.py"):
            raise ValueError(f"Unexpected header: {HEADER}")
        HEADER.write_text(content, encoding="utf8", newline="\n")
    elif HEADER.read_text(encoding="utf8") != content:
        raise ValueError(f"Stale table: {HEADER}")
    nodes, _, edges, tests = table
    print(f"Steam/Switch matched: {len(nodes)} nodes, {len(edges)} edges, {len(tests)} tests; "
          f"{'wrote' if args.write else 'verified'} {HEADER.name}")


if __name__ == "__main__":
    main()
