"""Compare explicit armor, damage reduction and guard actions in the two local Sunbreak FSMs."""
import argparse
from collections import defaultdict
import csv
import json
from pathlib import Path
import sys
from tempfile import TemporaryDirectory

import build_motions as motions

REASY = motions.ROOT / ".tools/reasy-8c35b7c"
sys.path[:0] = [str(REASY / "source"), str(REASY / "python")]
from file_handlers.motfsm.graph_model import MotfsmGraph
from file_handlers.motfsm.motfsm_file import MotfsmFile
from file_handlers.motion.mhr.codec import MHR_MOTION_FORMAT_CODEC

FSM = "player/fsm/chargeaxe/chargeaxe.motfsm2.43"
ARMOR = {
    "PlayerFsm2ActionSuperArmorSetTimer": "SuperArmor",
    "PlayerFsm2ActionHyperArmorSetTimer": "HyperArmor",
    "PlayerFsm2ActionDamageReduce": "DamageReduce",
}
GUARD = {"PlayerFsm2ActionChargeAxeGuardPoint": "GP", "PlayerFsm2ActionDamageSetGuardFrame": "Guard"}
GU_ARMOR = {
    167: "成功蓄力二连 F45 起轻抗，本段内上限 80 帧",
    207: "前冲斩 F0 起轻抗，本段内上限 180 帧",
    284: "拔斧 F0 起轻抗 44 帧",
    236: "变形前进起手强抗 30 模拟帧，正常扣血",
    237: "变形前进起手强抗 30 模拟帧，正常扣血",
    70: "起手 F0 起强抗与 50% 减伤，54 帧",
    69: "起手 F0 起强抗与 50% 减伤，54 帧",
    68: "起跳 F0 起强抗与 50% 减伤，50 帧跨段",
    67: "沿用起跳剩余时段，F0 通常余 34 动作帧",
    66: "沿用第二斧剩余时段，完整挥完通常余 15 动作帧",
    65: "第二斧直接引爆刷新 31 帧，普通下落补按沿用余量",
    64: "扣除引爆起手 14 帧后的余量，直接引爆通常余 17 帧",
}
CARRY = {67: "承接节点4641", 66: "承接节点4641", 65: "节点4656晚引爆只继承", 64: "承接引爆入口余量"}


def common_trees():
    pak = motions.Pak(motions.RISE_PAK)
    try:
        tree = MHR_MOTION_FORMAT_CODEC.parse(pak.data(111517), label="plc_common_tree_50.motlist.528")
    finally:
        pak.f.close()
    parents = defaultdict(set)
    for slot in tree.slots:
        if slot.payload:
            for leaf in slot.payload.value.motion_references:
                parents[leaf.bank_id, leaf.motion_id].add((50, slot.motion_id))
    return parents


def fsm_index(data, schema, trees):
    doc = MotfsmFile()
    doc.set_rsz_type_info_path(schema)
    doc.read(data)
    graph = MotfsmGraph(doc)
    owners, records = defaultdict(list), defaultdict(list)
    for index, node in enumerate(graph.nodes):
        for ref in node.actions:
            a = doc.references.action(ref.id_hash, ref.ex_id)
            if not a:
                raise ValueError(f"Missing action on node {index}")
            cls = a.class_name.rsplit(".", 1)[-1]
            play = cls in ("PlayerPlayMotion2", "PlayerPlayMotion2OverrideTransition")
            if cls not in ARMOR and cls not in GUARD and not play:
                continue
            f = {field.name: field.value for field in a.fields}
            if not f["v0_Enabled"]:
                continue
            if play:
                owners[f["v3_BankID"], f["v4_MotionID"]].append(index)
            elif cls in ARMOR:
                rate = f" {f['_ReduceRate']}%" if cls.endswith("DamageReduce") else ""
                records[index].append(("armor", f"{index} {ARMOR[cls]} F{f['_AddFrame']:g} +{f['_AddTime']:g}{rate}"))
            else:
                records[index].append(("guard", f"{index} {GUARD[cls]} F{f['_StartFrame']:g}–{f['_EndFrame']:g}"))
    rows = []
    for bank, mot, slot in sorted(motions.motion_sources(100, 0, 4), key=lambda r: r[2]):
        keys = {(bank, mot)}
        if slot in motions.FIELD_DIRECTIONAL_STARTS:
            a, _, weight, _ = motions.FIELD_DIRECTIONAL_STARTS[slot]
            if weight != 1:
                keys.add((bank, a))
        tree_keys = {parent for key in keys for parent in trees[key]}
        active = sorted({n for key in keys | tree_keys for n in owners[key]})
        relevant = set(active)
        for n in active:
            parent = graph.parents[n]
            while parent is not None:
                relevant.add(parent)
                parent = graph.parents[parent]
            # Ready Stance embeds mutually exclusive guard phases under the
            # same move. Keep each child's identity and window separate.
            relevant.update(graph.children(n))
        armor, guards = [], []
        for n in sorted(relevant):
            for kind, text in records[n]:
                (armor if kind == "armor" else guards).append(text)
        if slot in CARRY:
            armor.append(CARRY[slot])
        rows.append((bank, mot, slot, ",".join(map(str, active)) or "—",
                     " | ".join(armor) or ("未见专用霸体动作" if active else "无直接播放节点"),
                     GU_ARMOR.get(slot, "无该槽专用霸体；原生受击路径"),
                     " | ".join(guards) or "—",
                     " | ".join(dict.fromkeys(graph.path(n) for n in active)) or "—"))
    return len(graph.nodes), rows


def main():
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("output", type=Path)
    args = parser.parse_args()
    schema = REASY / "source/resources/data/dumps/rszmhrise.json"
    steam = motions.ROOT / ".tools/mhrs_pc/extracted/natives/stm" / FSM
    trees = common_trees()
    steam_count, steam_rows = fsm_index(steam.read_bytes(), schema, trees)
    pak = motions.Pak(motions.RISE_PAK.with_name("re_chunk_000.pak.patch_015.pak"))
    try:
        switch = pak.data(62)
    finally:
        pak.f.close()
    # Steam and Switch use a different CRC for the base-action flag enum.
    # Give REasy a private copy for Switch and compare the decoded rows.
    with TemporaryDirectory() as tmp:
        types = json.loads(schema.read_text(encoding="utf-8-sig"))
        flag = types["320b4a45"]
        if not flag["name"].endswith("PlayerFsm2ActionSetPlBaseActionFlag"):
            raise ValueError("Unexpected platform flag schema")
        flag["crc"] = "15902356"
        ns_schema = Path(tmp) / "rsz_switch.json"
        ns_schema.write_text(json.dumps(types, separators=(",", ":")), encoding="utf-8")
        count, rows = fsm_index(switch, ns_schema, trees)
    if (count, rows) != (steam_count, steam_rows) or len({row[2] for row in rows}) != len(rows):
        raise ValueError("Platform results differ or a body slot maps twice")
    with args.output.open("w", encoding="utf-8", newline="") as stream:
        writer = csv.writer(stream, delimiter="\t", lineterminator="\n")
        writer.writerow(("Rise_bank", "Rise_MOT", "GU_slot", "FSM_nodes", "Source_armor", "GU_armor", "Source_guard", "FSM_paths"))
        writer.writerows(rows)
    print(f"{count} FSM nodes per platform, {len(rows)} matching slot rows")


if __name__ == "__main__":
    main()
