"""Local-only Recomp runtime overlay, with private EFX and tested partial ARCs.

Use fresh marked tasks for dual outputs and the tested ship/romfs. The public
packer deliberately excludes EFX. Never publish this private variant.
"""
import argparse
from configparser import ConfigParser
from pathlib import Path
import sys

from package_expansion import BANKS,LANGUAGES,OUT,PRIVATE,ROOT,VERSION,WEAPON
from relink_native_pilot.standalone.package_runtime import guide
sys.path.insert(0,str(ROOT/'06_tools'))
from runtime_universal import package
from build_weapon_banks import require_inputs

MODULE=Path('runtime_mods/cb-combat')
EFX=tuple(f'{name}.efx.2818730' for name in
          ('charge','flash','pin','guard','tether','burst','element'))+(
          'textures.rxa','pin.epvcolors','burst.epvcolors','weapon.cbe','ascendance.cbl')
FILENAME=f'凌光盾斧_v{VERSION}-Relink.zip'

def task(folder):
    p=folder.resolve(strict=True)
    if (p.parent!=ROOT/'02_build/latest/runs' or
            Path((p/'.mhgu-task').read_text('utf-8-sig').splitlines()[1])!=p):
        raise ValueError('Use a project work.ps1 task')
    return p

def read(p):
    if p.resolve(strict=True)!=p or not p.is_file() or not p.stat().st_size:
        raise ValueError(p)
    return p.read_bytes()

def native(run,platform,library):
    folder=run/platform
    sources=[MODULE/'mod.ini',MODULE/library]+[MODULE/'efx'/n for n in EFX]
    files={p.as_posix():read(folder/p) for p in sources}
    config=ConfigParser(interpolation=None)
    config.read_string(files[(MODULE/'mod.ini').as_posix()].decode('utf-8-sig'))
    meta=config['mod']
    if (meta['native']!=library or meta['version']!=VERSION or meta['kind']!='native'
            or meta['game']!='1.4.0' or meta['native_abi_min']!='17' or meta['native_abi_max']!='17'):
        raise ValueError((platform,dict(meta)))
    # Keep the friendly menu label of the shared test manifest. The host
    # library keys are added exactly once by runtime_universal.package.
    if 'name' not in meta:
        ini=(MODULE/'mod.ini').as_posix()
        token=b'id = cb-combat'
        if files[ini].count(token)!=1:
            raise ValueError(ini)
        files[ini]=files[ini].replace(token,token+b'\nname = Radiant Ascension Charge Blade')
    return files

def instructions(stage=7):
    note=guide(False,universal=True).decode('utf-8-sig').replace('\r\n','\n')
    if stage!=7:raise ValueError("The local overlay requires P7, CBE5 and CBL1 together")
    # The generic HUD section repeats the platform caveat below.
    note=note.replace('。安卓实机和联机未验证。','。').replace(
        '. Android devices and multiplayer are untested.','.')
    zh="""请先备份 mods/RadiantCB 和 runtime_mods/cb-combat，再将包内两个目录一起合并覆盖。回退时请同时恢复两份备份。
剑斧充能、锯刃、开盾、攻击守势、瓶爆和铁虫丝技使用曙光资源。盾突 F24、成功装瓶 F41 各弹出一枚弹壳。
增幅护臂、跳跃增幅、超高压、全解放和移动全解放读取配套 efx/ascendance.cbl。缺失时跳过这些追加层。
收刀静蹲或蹲行解除裂伤。疾替后先驱和空中回避按整滚扣减异常，持剑攻击后的左右侧步与持斧短步按短步扣减。
超解与全解放的独立砸地沿用末段斧刃的会心率和判定数，弱点特效按砸地实际部位生效。瓶爆另行结算。
飞燕适用于空中起判的跳跃斩击。落地后新开的攻击、独立砸地和地面锯齿按地面命中处理。
需要防御强化的攻击仍须发动 GU 对应技能。书页里的解放防御强化提供防御窗口，不替代装备技能。
体术影响手动先驱、空中回避和翔虫受身的耐力消耗，合气触发的自动先驱免费。
火、雷、龙属性瓶按各自的材质渐变发光。空中冲刺的烟尘独立显示，贴近镜头时按原作距离淡出。
红盾、蓄力剑身和护臂沿实际装备表面按原作材质曲线发光。支持对应着色的宿主按像素计算，兼容宿主逐顶点计算。无法读取的模型跳过这一层。
完全充能反击和水瓶只保留已有的折射。通用翻滚、扬尘和独立命中反馈沿用 GU。
需要 Relink 原生 ABI v17、平台自动选库、场景与图集接口（#23、#24）。本包不含宿主。
efx 须与两端库配套。缺少资源或场景拒收时跳过相应层。仅有第七阶段文件时仍可显示完全充能反击和撞针。
单采样宿主有 #29 时可进一步柔化引爆边缘，#28 沿用原过滤。多重采样和更早宿主按支持能力回退。
瓶爆叠加、护臂和全解放按各自的材质和镜头距离收光。保留十瓶、冲击波、排壳、火花和宿主柔边。
近景移动全解放仅在光层密集时简化辅涡流和离地副环的暗部，保留主环和贴地边缘。
建议使用包含 #58 的 Relink。旧宿主拒绝中心深度请求时会按原材质参数重试，密集场面可能掉帧。
可独立安装。移动用药需要另装对应模块。
确认凌光风格或应用凌光套装时，会把旧太刀选择保存在太刀专用位置。若写入会覆盖未知数据，凌光选项会隐藏，套装也不会强制改写标记。
本版在 Windows x64 隔离存档以 60 FPS 实测了两段斧增幅、提前和后段解放、GP 装瓶与追解、双书和十瓶。任务内直接关窗偶有异常退出，建议先保存并返回标题画面。本版 Android ARM64 仅编译，联机和实体手柄未测。
"""
    en="""Back up mods/RadiantCB and runtime_mods/cb-combat. Merge both folders together and restore both backups to roll back.
Charging, spinning axe, shield activation, Offensive Guard, phial bursts and Silkbinds use Sunbreak assets.
Shield Thrust at F24 and a successful charge at F41 each eject one casing.
Boost, its jumping entry, high-pressure charging and both full discharges use efx/ascendance.cbl. Missing effects are skipped.
Crouching or crouch-walking heals bleeding. Swap Evade and airborne evasion count as rolls. Lateral sword steps after attacks and axe steps count as short evades.
The separate slam in Super Amped Element Discharge and Full Release uses the last axe hit's affinity and roll. Weakness Exploit checks the part struck by the slam. Phials resolve separately.
Airborne applies to jumping slashes that start hitting in the air. New hits after landing, separate ground slams and grounded saw teeth count as ground attacks.
Attacks that require Guard Up still need the GU equipment skill. The scroll's discharge guard option adds guard windows without granting Guard Up.
Constitution reduces the stamina cost of manual Swap Evade, airborne evasion and Wirefall. Automatic Swap Evade from Redirection costs no stamina.
Fire, thunder and dragon bursts use separate material ramps. Air Dash dust retains its own color and fades near the camera.
The shield, charging sword and gauntlets follow the original material curves on the equipped meshes. Supported hosts evaluate it per pixel.
Compatible hosts use vertex shading. Unsupported meshes skip the material pass.
Only Counter Peak Performance and water retain their existing refraction. GU handles rolls, dust and independent hit effects.
Requires native ABI v17, platform library selection, scene drawing and texture atlas support (#23, #24). No host is bundled.
Keep efx beside both native libraries. Missing or rejected layers are skipped. Stage 7 alone still supports CPP and Firing Pin.
Single-sample hosts with #29 soften burst edges further. Hosts with #28 keep their filter. MSAA and older hosts use available depth support.
Overlapping phials, gauntlets and discharges adjust to the individual material and camera. All ten phials, wave fronts, casings, sparks and host soft edges remain.
At close range, dense Moving Full Release effects simplify dim areas of secondary swirls and airborne rings. Primary rings and ground edges remain.
Relink with #58 is recommended. If the host rejects center depth, the original material settings are retried. Dense effects may run more slowly.
Works independently. Moving while drinking requires the separate Mobile Medicine module.
Confirming Radiant or applying a Radiant equipment set preserves a legacy Long Sword selection in its own slot. The Radiant option stays hidden and set recall leaves markers alone if writing would overwrite unknown data.
Windows x64 testing at 60 FPS with an isolated save covered both Axe Boost swings, early and late discharges, guard-point loading and follow-ups, both scrolls and ten-phial capacity. Closing during a quest can occasionally cause an abnormal exit. Save and return to the title screen before closing. Android ARM64 was compiled only. Multiplayer and physical controllers are untested.
"""
    for anchor,extra in (('\n安装\n',zh),('\nInstall\n',en)):
        if note.count(anchor)!=1:raise ValueError(anchor)
        note=note.replace(anchor,'\n'+extra+anchor)
    return note.replace('\n','\r\n')

def inputs(run,case,stage=7):
    if stage!=7:
        raise ValueError('Unsupported player stage')
    run,case=task(run),task(case)
    if VERSION!='4.1':
        raise ValueError('Recheck asset and EFX layout against the new game module')
    for folder in {run,case}:
        require_inputs(folder)
        mounts = read(folder/'headers/draw_mount_data.h')
        if b'#define CB_ROLL_LINKS 3' not in mounts or b'#define CB_AXE_BOOST 479' not in mounts:
            raise ValueError('Use matched exit and EX40 staging from build_roll_links.py')
    private={PRIVATE/'rise_shared_wire.arc'}|{PRIVATE/f'rise_cb_{k}.arc' for k in BANKS}
    # arc/forge holds legacy-named sound and effect banks, never executables.
    delta={WEAPON,Path('romfs/nativeNX/arc/player/quest/w14.arc'),Path('romfs/nativeNX/arc/shell/pl/w14.arc')}
    delta.update(Path(f'romfs/nativeNX/{lang}/arc/village/common_{lang}.arc') for lang in LANGUAGES)
    extras={(Path('mods/RadiantCB')/p).as_posix():read(case/'ship'/p) for p in sorted(private|delta)}
    return native(run,'Windows','combat.dll'),native(run,'Android','libcb_combat.so'),extras


def stage_for_mix(run,case):
    """Make an uncompressed local handoff from the same inputs, before packaging."""
    win,android,extras=inputs(run,case)
    dest=task(run)/'deliver'
    dest.mkdir()
    ini=(MODULE/'mod.ini').as_posix()
    manifest=win[ini].decode('utf-8-sig').replace('\r','').rstrip()
    win[ini]=(manifest+'\nnative_windows_x86_64 = combat.dll\nnative_android_aarch64 = libcb_combat.so\n').encode()
    arm=(MODULE/'libcb_combat.so').as_posix()
    for name,data in {**win,arm:android[arm],**extras}.items():
        p=dest/name
        p.parent.mkdir(parents=True,exist_ok=True)
        with p.open('xb') as f:f.write(data)
    print(dest)


def build(run,case,stage=7):
    windows,android,extras=inputs(run,case,stage)
    dest=OUT/f'v{VERSION}-Relink'/FILENAME
    if dest.parent.resolve()!=dest.parent or dest.exists():
        raise FileExistsError(dest)
    package(dest,'cb-combat',windows,android,instructions(stage),extras)
    print('Local only',dest)

if __name__=='__main__':
    parser=argparse.ArgumentParser(description=__doc__)
    parser.add_argument('dual',type=Path)
    parser.add_argument('trial',type=Path)
    parser.add_argument('--stage',type=int,choices=[7],default=7,help='Select the matching private build generation')
    args=parser.parse_args()
    build(args.dual,args.trial,args.stage)
