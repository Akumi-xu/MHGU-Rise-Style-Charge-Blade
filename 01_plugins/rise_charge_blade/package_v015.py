"""Build from the retained v0.21.0 stock deltas and the current plugin and private effects."""
import argparse
from pathlib import Path
import shutil
from zipfile import ZIP_DEFLATED, ZipFile

ROOT = Path(__file__).resolve().parents[2]
OUT = ROOT/'02_build/成品MOD/盾斧崛起风格'
NAME = '崛起风格盾斧_v1.5.6-Recomp.zip'
PLUGIN = Path('romfs/nativeNX/plugins/rise_charge_blade.nro')
WEAPON = Path('romfs/nativeNX/arc/weapon/w14/g00.arc')
PRIVATE = Path('romfs/nativeNX/arc/forge')
EFFECTS = ('rise_cb_guard_audio.arc', 'rise_cb_recorded_audio.arc', 'rise_cb_line.arc', 'rise_cb_wire.arc', 'rise_shared_wire.arc')
README = """崛起风格盾斧 v1.5.6-Recomp

红剑、翔虫、守势、撞针、延迟瓶爆和强化图标动画忽略异常模拟帧增量，避免计时倒退或提前结束。红剑到期清零。菜单和翔虫悬停仍暂停虫槽回复，红盾沿用游戏计时。
Windows Recomp 单人训练使用诊断副本预设红剑和第一虫槽，871 次采样覆盖倒地、起身和再次受击。两项计时连续，未见重复扣时。ARM 模拟覆盖异常增量和到期。交付插件通过编译和重定位检查，未单独实机复跑。其他计时项目未逐项实测，Android 和联机未测。

功能
电锯模式下，地面斧击和空中冲刺共用回瓶计数。每 5 次追加锯击实际命中回复 1 瓶，主斧和挥空不计。回剑或收刀解除电锯后重新累计。空中冲刺从起手至落地或派生前过滤怪物身体的水平推挤。
斩味条下从左到右显示剑、盾和斧。强化时对应图标闪亮并变红，红剑和红盾在最后 5 秒闪烁。电锯停止后斧图标恢复。图标独立于按键提示。
选择撞针后，红盾盾突或红剑命中会在受击部位留下标记。榴弹瓶为红色，强属性瓶为蓝色。标记随部位移动，叠层时逐渐变大，用斧击命中附近即可引爆。
大击飞后可翔虫受身。ZL 和 B 任意顺序均可，支持 7 帧预输入和受身追击转向。
在任一替换技书按 X，进入「盾斧设置 → 显示按键提示」。关闭后保留疾替之书和翔虫槽。两书共用设置。动态提示松开 ZL 后计时，战斗引导支持中英文。
拔刀突进斩或持剑突进斩后，松开 X、摇杆回中并按住 A，看到蓄力闪光后松开 A 接二连斩。
高压回填斧斩开启电锯后，用 ZL+X 发动空中冲刺并持续按住 X。两斧命中时均可追加锯击，ZL 可按住或松开。松开 X 停止锯击。
空中冲刺可派生空中超解。拔刀状态按 ZL+X 发动，红盾下松开 ZL，在空中按 X+A。起跳后可提前输入，第二斧挥完再转超解。单按 A 仍会消耗一瓶后撤，后撤腾空时可再按 X+A 用剩余瓶超解。派生不额外耗翔虫。
超解榴弹瓶使用 GU 原生雷电与青电主电龙的分叉电光。电光从各自的爆点升起后在原地回落。
攻击守势生效或刷新时，猎人身上会亮起红光并播放一次提示音。技能关闭、过早举盾或持续防御的后续命中不会重复播放。完全充能反击的蓝光和回瓶音效独立保留。
在任意替换技书按 X → 盾斧设置 → 盾斧技能。每个角色的红蓝书共用，最多同时开启三项。满三项可以调整等级，换技能请先关闭一项。保留每个角色的技能等级与各书操作。
高速变形、强化持续、攻击守势可选关闭或 Lv1～3。防御打磨术可选关闭、Lv1（防御成功免耗锋利度）、Lv2（免耗并回复 1 点，不超过上限）。
解放防御强化沿用旧版「拆盾自动 GP」的开关，新角色默认关闭。大解、超解起手和收招自动向正面防御。挥斧下砸时有霸体，受到的普通攻击伤害减半，仍可能力尽。蓝青紫虫丝在防御时亮起双股光晕，下砸时收成一股细丝，不耗翔虫。轻、中反震后可以按 X+A 接反击解放。起手防住不扣瓶，砸地后的瓶爆照常继续。没挡到沿用原收招，起手转红盾和后方向加 X 降为大解保留。
常驻翔虫使 Lv3 和合气 Lv2，不占名额。三只翔虫常驻，受身消耗的虫冷却时间缩短，着地时回虫加快。疾替合气成功自动回避，并回复一条翔虫槽的一半。
兼容 Build_MOD3.2.0（MHGU-DE）的瓶弹处理。超解有瓶时先砸地爆发，再按实际瓶数逐瓶引爆。
首次确认崛起风格直接打开红书。L/R 切换两书，A 选择和确认，B 返回。按 X 进入盾斧设置，选择「冲刺与武器键」。默认原生模式下，收刀按 R 不拔斧，方向加 R 冲刺，R+X+A 拔斧，持剑 R 防御。分离模式下 R 冲刺或收刀，ZR 拔斧或防御。两书共用操作，移动斩按书设置。盾斧与太刀各自在替换技菜单设置操作，无需改 Recomp。其他风格沿用原有配置。电锯一解、二解与对应过渡跟随锯片播放旋转声。
高压属性斩按红盾、蓄满和释放状态播放音效，反击特化变形斩防御成功进入反震，二解按前招衔接。盾斧可选崛起风格。支持剑斧连段、滑步斩、装瓶、红剑、电锯、属性解放、铁虫丝技和疾替。红剑、红盾、充能、变形与电锯使用红色电光，瓶爆跟随实际落点。翔虫和铁虫丝技共用崛起太刀的蓝青紫素材，完全充能反击成功时盾面闪蓝光，疾翔、受身、悬挂、疾替和合气使用太刀普通版的资源。使用《曙光》的部分招式音效。超解时两道亮光随盾缘旋转。有瓶时砸地先爆发，榴弹瓶从下一次更新开始依次向前炸开，前几瓶的余光和分叉闪电留在各自的落点。强属性瓶按武器属性呈现火、水、雷、龙或冰的扇形爆点。红剑拔出时剑身亮起，电锯使用《曙光》独立旋转和减速动作。可在前滚起身前再次短按 B 接下一滚。

安装
使用 MHGU 1.4.0 和支持 ARC 差分合并的 Recomp，已在 Windows Recomp 0.22.2 和 Forge 2.0.0 上试玩。关闭游戏，移走旧版盾斧 MOD，把 romfs 文件夹放到 mods/崛起风格盾斧/ 下。确保路径是 mods/崛起风格盾斧/romfs/nativeNX。「崛起风格猎人动作」可选。包内已含共享翔虫资源 rise_shared_wire.arc，单装即可。与崛起太刀共装时保留两边的文件。
装备盾斧后，在道具箱的「更改风格・狩技」选择「崛起风格」，按 A 设置红蓝书替换技。要停用时先换回原版风格，关闭游戏后移走本 MOD 文件夹。

Rise Style Charge Blade v1.5.6-Recomp

Charged Sword, Wirebugs, Offensive Guard, Firing Pin, delayed phial bursts and buff icon animations now ignore invalid simulation steps to prevent reversed or premature countdowns. Sword charge clears at expiry. Menus and midair hangs still pause Wirebug recovery. Shield charge uses the game timer.
A Windows Recomp single-player diagnostic build preset sword charge and the first Wirebug cooldown. Across 871 samples covering knockdown, recovery and another hit, both timers advanced without double ticks. ARM simulation covered invalid steps and expiry. The shipping plugin passed compilation and relocation checks but was not separately playtested. Other timers were not individually playtested. Android and multiplayer remain untested.

Features
Every five extra spinning axe hits restore one phial. Ground attacks and Air Dash share the count. Primary swings and misses do not count. Returning to sword mode or sheathing resets the count. Air Dash ignores horizontal monster body push from startup until landing or a follow-up.
The sword, shield and axe icons below sharpness light up red when powered. Sword and shield blink during the last five seconds. The axe returns to normal when the spinning axe deactivates. Hiding button hints keeps these icons visible.
With Firing Pin equipped, a charged shield thrust or a charged sword hit leaves a red impact or blue element mark. It follows the struck part and grows with each stack. Hit nearby with the axe to detonate it.
Wirefall works after heavy knockdowns. Press ZL and B in either order. Inputs are buffered for seven frames, and you can steer follow-up attacks.
Press X on either scroll and open Charge Blade Settings > Button Hints. Hiding hints keeps the scroll and Wirebug gauges visible. Timed hints count down after ZL is released. Combat guides support Chinese and English.
After a moving sword draw or Forward Slash, release X, center the stick and hold A. Release A at the charge flash for Charged Double Slash.
With Condensed Spinning Slash active, use ZL+X for Air Dash and keep holding X. Either swing can trigger extra hits on contact. You can hold or release ZL. Release X to stop cutting.
Air Dash leads into an aerial SAED. With a charged shield, start Air Dash with ZL+X, release ZL and press X+A in the air. You can buffer it during ascent for a discharge after the second swing. A alone still spends one phial to recoil. Press X+A during recoil to discharge the remaining phials. The follow-up costs no extra Wirebug.
SAED impact phials use GU lightning and Boltreaver Astalos forks. The afterglow recedes at each impact point.
Offensive Guard plays a single cue and a red flash on activation or refresh. No cue plays when the skill is off, the guard is too early or the same guard absorbs another hit. Counter Peak Performance retains its blue flash and phial refill sound.
Press X on either scroll, then choose Charge Blade Settings → CB Skills. Each hunter can enable up to three of five skills across both scrolls. Levels can be adjusted when full. Turn a skill off to make room. Existing choices are retained.
Rapid Morph, Power Prolonger and Offensive Guard offer Off and Lv1–3. Defense Grinder offers Off, Lv1 (no sharpness loss on guard) and Lv2 (also restores one point, up to maximum).
Discharge Guard replaces Auto Recovery GP and keeps the same setting. It starts off for new hunters. AED and SAED guard frontal attacks automatically during startup and recovery. The swing grants hyper armor and halves normal incoming damage. Lethal damage can still cart you. Two glowing blue, cyan and violet threads open during guard and narrow to a single strand during the swing without spending a Wirebug. Use X+A after light or medium recoil for a counter discharge. Guarding early preserves phials. Guarding after the slam leaves the remaining blasts intact. The normal finish, early shield charge and back + X downgrade remain available.
Wirebug Whisperer Lv3 and Redirection Lv2 are always active and take no slots. Wirefall recharges faster, grounded recovery accelerates, and successful Redirection evades automatically and restores half a Wirebug gauge.
Supports the Build_MOD3.2.0 (MHGU-DE) shell handler. A loaded SAED creates one ground slam followed by a burst for each phial spent.
The first Rise Style confirmation opens the Red Scroll. Use L/R to switch scrolls, A to choose and B to return. Press X for Charge Blade settings. By default, R sprints while moving, R+X+A draws the axe, and R guards in Sword Mode. In split mode R sprints or sheathes and ZR draws the axe or guards. Both scrolls share this setting. Sliding Slash is set per scroll. Charge Blade and Long Sword use their own menus independently. Other styles retain their original controls. The spinning axe plays its rotation sound during ED I, ED II and their transitions.
Condensed Element Slash cues depend on shield charge, buildup and release. Guarding with Counter Morph Slash triggers recoil. The previous move determines the entry into ED II.
Adds a selectable Rise style for Charge Blade, with sword and axe combos, Sliding Slash, phial charging, sword and spinning axe power-ups, discharges, Silkbind attacks and Switch Skill Swap. Red energy marks sword and shield power-ups, charging, morphs and the spinning axe. Phial blasts follow actual impacts. Wirebugs and Silkbind moves share the cyan, blue and violet assets of Rise Long Sword. A blue flash confirms successful Counter Peak Performance. Wiredash, Wirefall, hanging, Switch Skill Swap and Redirection use the Long Sword effects. Two lights follow the spinning shield rim during SAED. Loaded SAEDs open with a single large slam. Impact phials erupt in sequence starting on the next update, leaving fading light and forked lightning at each ground contact. Element phials fan out with distinct fire, water, thunder, dragon or ice effects. The charged sword lights up on release, and the powered axe uses the Sunbreak spin and spin-down animations. Selected moves use Sunbreak audio. Tap B again as you recover from a forward roll to chain another roll.

Installation
Use MHGU 1.4.0 with a Recomp build that merges partial ARC files. Tested on Windows Recomp 0.22.2 and Forge 2.0.0. Close the game, move the old Charge Blade mod outside mods, and place romfs under mods/RiseChargeBlade/ so that mods/RiseChargeBlade/romfs/nativeNX exists. MHRS-Style Hunter Movement is optional. The included rise_shared_wire.arc works without Long Sword installed. Keep both mods intact if using them together.
Equip a Charge Blade. Choose Rise Style from the style and Hunter Arts menu at the Item Box, then press A to configure both Switch Skill scrolls. To disable the mod, select a stock style first, close the game and move this mod folder outside mods.
"""


def legacy_meter(rel):
    # v1.5.5 embeds the icons. Do not reintroduce the seven older hud14 overrides.
    return (rel.as_posix() == "romfs/nativeNX/GUI/99_texture/RiseChargeBlade.tex" or
            rel.match("romfs/nativeNX/*/arc/quest_*.arc"))


def stage(run, source):
    """Retain all original-game deltas, including the v0.16.2 rotor clips."""
    trim=run/'trim'
    trim.mkdir()
    with ZipFile(source) as z:
        for info in z.infolist():
            if not info.filename.startswith('romfs/nativeNX/') or info.is_dir():
                continue
            rel=Path(info.filename)
            if legacy_meter(rel) or rel == PLUGIN or (rel.parent==PRIVATE and rel.name in EFFECTS):
                continue
            dest=(trim/rel).resolve()
            if not dest.is_relative_to(trim/'romfs/nativeNX'):
                raise ValueError(rel)
            dest.parent.mkdir(exist_ok=True,parents=True)
            with z.open(info) as f, dest.open('xb') as dst:
                shutil.copyfileobj(f,dst)


def combine(run, build, target):
    if not (run/'trim'/WEAPON).is_file():
        raise FileNotFoundError('Missing prior weapon bank with the dedicated rotor clips')
    shutil.copytree(run/'trim/romfs',target/'romfs')
    for rel in (PLUGIN, *(PRIVATE/name for name in EFFECTS)):
        shutil.copyfile(build/rel,target/rel)
    print('Test the staged build before packing',target)


def pack(run, dest, stage_name='release', notes=README):
    src = run/stage_name
    nro = (src/PLUGIN).read_bytes()
    if b'equipment style ready / 1.5.5' not in nro or b'cbclock' in nro or b'pose join slot=' in nro:
        raise ValueError('Expected v1.5.5 without diagnostic tracing')
    files = sorted(p for p in (src/'romfs').rglob('*') if p.is_file())
    if len(files)!=24 or any(legacy_meter(f.relative_to(src)) for f in files) or not (src/WEAPON).is_file() or not all((src/PRIVATE/name).is_file() for name in EFFECTS):
        raise ValueError('Expected the isolated flat stage')
    dest.parent.mkdir(exist_ok=True,parents=True)
    with ZipFile(dest,'x',ZIP_DEFLATED,compresslevel=8) as z:
        z.writestr('说明.txt',notes.replace('\n','\r\n').encode('utf-8-sig'))
        for path in files:
            z.write(path,path.relative_to(src).as_posix())
    print(dest, dest.stat().st_size, 'bytes')


if __name__=='__main__':
    parser = argparse.ArgumentParser(description=__doc__)
    parser.add_argument('run',type=Path)
    parser.add_argument('--base',type=Path,default=OUT/'崛起风格盾斧_v0.21.0-Recomp.zip')
    parser.add_argument('--dest',type=Path,default=OUT/NAME)
    parser.add_argument('--pack',action='store_true')
    parser.add_argument('--stage',choices=('release','final','ship','candidate'),default='release')
    args = parser.parse_args()
    run = args.run.resolve()
    if run.parent!=ROOT/'02_build/latest/runs' or not (run/'.mhgu-task').is_file():
        parser.error('Expected a work.ps1 run')
    if args.pack:
        pack(run,args.dest,args.stage)
    else:
        stage(run,args.base)
        combine(run,run/'build',run/'release')
