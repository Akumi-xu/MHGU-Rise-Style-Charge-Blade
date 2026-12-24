"""Pack only the expansion assets from an isolated, playtested ARC-Trimmed stage."""
import argparse
from pathlib import Path
from zipfile import ZIP_DEFLATED, ZipFile

from package_v015 import ROOT, PLUGIN, PRIVATE, WEAPON

OUT = ROOT / "02_build/成品MOD/凌光盾斧"
VERSION = "2.0.8"
NAME = f"Radiant-Ascension-Charge-Blade_v{VERSION}-Recomp-ARC-Trimmed.zip"
LANGUAGES = ("chS", "chT", "eng", "fre", "ger", "ita", "spa")
BANKS = ("attached_phial_audio", "audio", "contact_audio", "expansion_audio", "field_audio", "ground_audio",
         "guard_audio", "line", "phial_audio", "recorded_audio", "scroll_audio", "wire")


def quick_guide(full=False):
    edition = "完整版" if full else "裁剪版"
    label = "Full" if full else "ARC-Trimmed"
    zh = "无需运行时合并 ARC。" if full else "需要支持 ARC 差分合并。"
    en = "No runtime ARC merging required." if full else "Requires partial ARC merging."
    return f"""凌光盾斧 v{VERSION}-Recomp · {edition}

安装
MHGU 1.4.0 + Forge Recomp。{zh}两个版本只装一个。
1. 退出游戏，将旧版盾斧目录移出 mods。
2. 放入 romfs，确认路径为 mods/RiseChargeBlade/romfs/nativeNX。
3. 装备盾斧，在道具箱「更改风格・狩技」选凌光风格。
   按 A 配置替换技，按 X 进入设置。移动斩和装瓶后派生可分书设置。
图解　猎人笔记 → 武器操作指南 → 盾斧 → 凌光风格，按 L／R 翻页。

按键速查　武器键默认 R，分离操作为 ZR
蓄力　剑模式长按 A，剑身闪光时松开使出二连斩。剑能量变黄或红后装瓶。
完全充能反击　成功时装满瓶，已满瓶则增加 30 点剑能量（上限 100）。
装瓶　武器键+A 装瓶。剑、斧在 5 帧内按齐武器键+X+A 启动增幅，剑模式推方向可跳跃。
派生　剑模式装瓶时按住 X+A 到派生时机可直接大解或超解。选「盾突」或提前松手时，再按一次 X+A。
菠萝瓶　装瓶溢出时瓶口亮起金冠。优先消耗，瓶爆威力 1.6 倍，开盾每瓶 40 秒（普通瓶 25 秒）。
增幅　启动加 30 点剑能量，超解装填和全解准备提速 30 秒。金色双箭头最后 5 秒闪烁。
跳跃装瓶　起跳后可推摇杆修正方向，松杆定向。能扛小硬直，仍会受伤。
强化　装瓶后按住 X，蓄好松开，按当前书强化剑或开电锯。
变形　剑转斧按武器键+X，斧转剑按武器键。
红盾　有瓶时在斧模式按 X+A，大解起手按武器键。
虫技　拔刀时 ZL+X 或 ZL+A。疾替 ZL+X+A，受身 ZL+B。

进阶连招
追解　　大解后按 A，追解起手时按住武器键延迟挥砍，松开出招。
超高压　选高压属性斩，装瓶后按住 X。增幅中自动蓄力，平时再点 A。松 X 出斩。
　　　　红盾下每响一声，光刃延长一段。出斩消耗五瓶时加 30 点剑能量，增幅和十瓶上限持续 60 秒。
全解放　红盾转斧按 X+A 出超解，收招再按一次 X+A 接全解放。
　　　　增幅中红盾 GP 成功后，点按 X+A 反击超解，长按约 0.2 秒直接全解放。
　　　　地面超解点按只在零瓶时装填，长按约 0.2 秒装填或强化。
　　　　全解放未满瓶时自动补瓶。两招都需要黄色或红色剑能量才能装填。

卸载　先换回原版风格，退出游戏后移走 MOD 目录。

────────────────────────────

Radiant Ascension Charge Blade v{VERSION}-Recomp · {label}

Install
MHGU 1.4.0 + Forge Recomp. {en} Install one edition only.
1. Quit and move the old Charge Blade folder outside mods.
2. Copy romfs into mods/RiseChargeBlade/ so it contains romfs/nativeNX.
3. Equip a Charge Blade and choose Radiant Ascension at the Item Box.
   A opens Switch Skills. X opens settings. Set Sliding Slash and After Reload per scroll.
Guide   Hunter's Notes → Weapon Controls → Charge Blade → Radiant Ascension. Use L/R.

Controls · Weapon = R by default or ZR with split controls
Sword      Hold A, release at the flash for a double slash. Load at yellow or red.
Counter Peak Performance fills missing phials or grants 30 sword energy at full stock (max 100).
Load       Weapon+A loads. Press Weapon+X+A within 5 frames for Boost.
           Tilt in Sword mode to leap.
Follow-up  Hold X+A through the sword reload window for AED or SAED.
           If you release early or select Shield Thrust, press X+A again.
Phials     Overflow upgrades phials. Gold crowns are spent first. Bursts deal
           1.6x damage. Each grants 40s of shield charge instead of 25s.
Boost      Both entries give 30 energy and 30s of faster loading and Full Release.
           Gold chevrons flash during the last five seconds.
Leap       Steer early in the jump. Release the stick to hold your heading.
           Resists light flinches but still takes damage.
Charge     After loading, hold X and release for sword or spinning axe charge.
Morph      Weapon+X to axe. Weapon to sword.
Shield     With phials, press X+A in axe mode, then Weapon during AED startup.
Silkbind   ZL+X or ZL+A when drawn. Swap with ZL+X+A. Wirefall with ZL+B.

Combos
Follow-up AED   Press A after AED. Hold Weapon as the follow-up starts, then release to swing.
High pressure   Equip Condensed Element Slash. With charged shield and phials,
                load → hold X → tap A (skip in Boost) → release X.
                The blade grows with each phial cue. Spending five phials
                gives 30 energy, Boost and ten-phial capacity for 60 seconds.
Full Release    With a charged shield, press X+A in Axe mode for SAED.
                Press X+A again during recovery for Full Release.
                On a boosted guard point with a charged shield, tap X+A for SAED
                or hold for 0.2s to go straight to Full Release.
                Ground SAED loads on tap only when empty. Hold X+A for 0.2s
                to load or upgrade. Full Release loads if below capacity.
                Both require yellow or red sword energy to load.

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
    OUT.mkdir(parents=True, exist_ok=True)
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
