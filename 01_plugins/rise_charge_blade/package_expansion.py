"""Pack only the expansion assets from an isolated, playtested ARC-Trimmed stage."""
import argparse
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

from package_v015 import ROOT, OUT, PLUGIN, PRIVATE, WEAPON

VERSION = "1.7.0"
NAME = f"Rise-Style-Charge-Blade_v{VERSION}-Recomp-ARC-Trimmed.zip"
LANGUAGES = ("chS", "chT", "eng", "fre", "ger", "ita", "spa")
BANKS = ("attached_phial_audio", "audio", "contact_audio", "expansion_audio", "field_audio", "ground_audio",
         "guard_audio", "line", "phial_audio", "recorded_audio", "scroll_audio", "wire")


def quick_guide(full=False):
    edition = "完整版" if full else "裁剪版"
    label = "Full" if full else "ARC-Trimmed"
    zh = "无需运行时合并 ARC。" if full else "需要支持 ARC 差分合并。"
    en = "No runtime ARC merging required." if full else "Requires partial ARC merging."
    return f"""崛起风格盾斧 v{VERSION}-Recomp · {edition}

安装
MHGU 1.4.0 + Forge Recomp。{zh}两个版本只装一个。
1. 退出游戏，将旧版盾斧目录移出 mods。
2. 放入 romfs，确认路径为 mods/RiseChargeBlade/romfs/nativeNX。
3. 装备盾斧，在道具箱「更改风格・狩技」选崛起风格。
   按 A 配置替换技，按 X 进入设置。移动斩按红蓝书分别开关。

按键速查　武器键默认 R，分离操作为 ZR
装瓶　剑击积能至黄或红，点按武器键+A。长按进入 Boost。
强化　装瓶后按住 X，蓄好松开，按当前书强化剑或开电锯。
变形　剑转斧按武器键+X，斧转剑按武器键。
红盾　有瓶时在斧模式按 X+A，大解起手按武器键。
虫技　拔刀时 ZL+X 或 ZL+A。疾替 ZL+X+A，受身 ZL+B。

进阶连招
超高压　选高压属性斩。红盾有瓶时装瓶 → 按住 X → 点 A → 松 X。
　　　　消耗五瓶后，60 秒内最多可装十瓶。
全解放　红盾下先装瓶，再用剑攒到黄色。转斧按 X+A 出超解，
　　　　收招再按 X+A 接全解放。剑能量不足时不补瓶。

卸载　先换回原版风格，退出游戏后移走 MOD 目录。

────────────────────────────

Rise Style Charge Blade v{VERSION}-Recomp · {label}

Install
MHGU 1.4.0 + Forge Recomp. {en} Install one edition only.
1. Quit and move the old Charge Blade folder outside mods.
2. Place romfs at mods/RiseChargeBlade/romfs/nativeNX.
3. Equip a Charge Blade and choose Rise Style at the Item Box.
   A opens Switch Skills. X opens settings. Toggle Sliding Slash per scroll.

Controls · Weapon = R by default or ZR with split controls
Load       Build yellow or red sword energy. Tap Weapon+A, or hold for Boost.
Charge     After loading, hold X and release for sword or spinning axe charge.
Morph      Weapon+X to axe. Weapon to sword.
Shield     With phials, press X+A in axe mode, then Weapon during AED startup.
Silkbind   ZL+X or ZL+A when drawn. Swap with ZL+X+A. Wirefall with ZL+B.

Combos
High pressure   Equip Condensed Element Slash. With charged shield and phials,
                load → hold X → tap A → release X. Spending five phials
                raises capacity to ten for 60 seconds.
Full Release    Charge the shield, load, then rebuild yellow sword energy.
                Morph to axe, press X+A for SAED, then X+A during recovery.
                Below yellow, no phials reload.

Uninstall   Select a stock style, quit and remove the mod folder.
"""


def check_audio_build(stage):
    from stage_cb_audio_balance import REQUEST_TYPE, entries, request_rows
    from stage_cb_recorded_audio import LIVE_CUES, RECORDED_CUES, RESOURCE
    nro = (stage / PLUGIN).read_bytes()
    if f"equipment style ready / {VERSION} expansion + recorded audio".encode("ascii") not in nro or any(
            marker in nro for marker in (b"cbclock", b"pose join slot=", b"Expansion hit MOT", b"lens view %x")):
        raise ValueError(f"Build v{VERSION} with expansion mounts, recorded audio and without diagnostics")
    # The extra request stops the spinning axe loop. Without it, the game
    # rejects the extended bank even when the recorded ARC is present.
    bank = entries((stage / PRIVATE / "rise_cb_recorded_audio.arc").read_bytes())
    table = bank[RESOURCE.replace(chr(92), "/"), REQUEST_TYPE][1]
    expected = sum(len(c.wems) for c in RECORDED_CUES) + len(LIVE_CUES) + 1
    rows = request_rows(table)
    if set(rows) != set(range(expected)) or table[rows[expected-1]+8] != 2:
        raise ValueError("Invalid recorded Charge Blade sound bank or missing loop stop")


def pack(run):
    run = run.resolve(strict=True)
    if run.parent != ROOT / "02_build/latest/runs" or not (run / ".mhgu-task").is_file():
        raise ValueError("Use a marked work.ps1 run")
    stage = run / "ship"
    expected = {PLUGIN, WEAPON, PRIVATE / "rise_shared_wire.arc",
                Path("romfs/nativeNX/arc/player/quest/w14.arc"),
                Path("romfs/nativeNX/arc/shell/pl/w14.arc")}
    expected.update(PRIVATE / f"rise_cb_{bank}.arc" for bank in BANKS)
    expected.update(Path(f"romfs/nativeNX/{lang}/arc/village/common_{lang}.arc") for lang in LANGUAGES)
    for rel in expected:
        src = stage / rel
        if src.resolve(strict=True) != src or not src.is_file() or not src.stat().st_size:
            raise ValueError(f"Invalid staging input {src}")
    check_audio_build(stage)
    notes = quick_guide()
    if notes.count(f"v{VERSION}-Recomp") != 2:
        raise ValueError("Update both language headings to match the build")
    dest = OUT / NAME
    with ZipFile(dest, "x", ZIP_DEFLATED, compresslevel=8) as z:
        z.writestr("说明.txt", notes.replace("\n", "\r\n").encode("utf-8-sig"))
        for rel in sorted(expected):
            z.write(stage / rel, rel.as_posix())
    print(dest, dest.stat().st_size, "bytes")


if __name__ == "__main__":
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument("run", type=Path, help="work.ps1 run containing ship/romfs")
    pack(parser.parse_args().run)
