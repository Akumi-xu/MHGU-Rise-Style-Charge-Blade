from pathlib import Path
from configparser import ConfigParser
from zipfile import ZipFile, ZIP_DEFLATED
from modpack import staged_zips

def overlay(folder, key):
    base = folder/'runtime_mods'/key
    return {p.relative_to(folder).as_posix():p.read_bytes()
            for p in base.rglob('*') if p.is_file()}

def package(dest, key, windows, android, note, extras=None):
    base = f'runtime_mods/{key}/'
    ini = base+'mod.ini'
    def parse(files, suffix):
        cfg = ConfigParser(interpolation=None)
        cfg.read_string(files[ini].decode('utf-8-sig').replace('\r',''))
        m = cfg['mod']
        lib = m.pop('native')
        if (m['id'] != key or not lib.endswith(suffix) or Path(lib).name != lib
                or not files[base+lib] or f"v{m['version']}-" not in dest.name):
            raise ValueError((key,lib))
        return dict(m), lib
    meta,dll = parse(windows,'.dll')
    other,so = parse(android,'.so')
    if meta != other:
        raise ValueError((meta,other))
    def common(files, lib):
        return {k:v for k,v in files.items() if k not in (ini,base+lib)}
    payload = common(windows,dll)
    if payload != common(android,so):
        raise ValueError(f'{key} has platform-specific resources')
    manifest = windows[ini].decode('utf-8-sig').replace('\r','').rstrip()
    payload[ini] = (manifest+f'\nnative_windows_x86_64 = {dll}\nnative_android_aarch64 = {so}\n').encode()
    payload[base+dll] = windows[base+dll]
    payload[base+so] = android[base+so]
    for name,data in (extras or {}).items():
        if name in payload:
            raise ValueError(name)
        payload[name] = data
    for name in payload:
        if (not name.startswith((base,'mods/','Optional/engine_modules/'))
            or '..' in Path(name).parts or '\\' in name or ':' in name
            or name.lower().endswith(('.nro','/enabled.txt','/load_order.txt'))):
            raise ValueError(name)
    with staged_zips([dest]) as streams:
        with ZipFile(streams[0],'w',ZIP_DEFLATED) as z:
            for name,data in payload.items():
                z.writestr(name,data)
            z.writestr(key+'-说明.txt',note.encode('utf-8-sig'))
    print(dest.name)

tips={
'native-menu':'原版菜单第 3 页。只装这一个菜单，移出旧 native_mod_menu.nro。可识别本批提供控制接口的插件。Windows 可选金手指和旧插件发现功能需启用与宿主匹配的 gu_native_cheat_menu 引擎模块。随包 Optional 为 a342dce 版，已有同版可直接复用。Android 无此 Windows 扩展。',
'monster-teleport':'离线单人任务地面待机时按 L + R + 方向键上。热键可在 monster_teleport.ini 修改。',
'monster-hide':'L + 方向键左或右切换对应大怪的显隐。热键可在 monster_hide.ini 修改。',
'quest-batch-clear':'会修改任务进度和奖励。先备份存档。在柜台按 Y 勾选，A 确认，B 清空。仅建议离线使用。',
'free-transmog':'保留原角色外观设置和 84 个可选模型。卸载前先解除本 MOD 合成的原生幻化。',
'three-palicos':'本地测试版。单人使用。第三只须是待机随从，组合键见 three_palicos.ini。第三只不结算采集物。',
'guild-medal':'在 Relink 的 Mods 设置中打开 guild-medal 面板。',
'bow-spread':'默认散射宽度 50%。角色设置优先于 bow_spread.ini。可配合 native-menu 调节。',
'rathian-ride':'保留 test35 参数与资源。参数在 romfs/nativeNX/plugins/rathian_ride.ini，忽略原配置中关于 NRO 的旧注释。',
'no-area-move':'保留原存档目录中的 no_area_move.ini。',
'quest-slowmo':'沿用 quest_slowmo.ini 和已保存选项。可配合 native-menu 调节。',
}

tips.update({'rise-sharpness':'使用崛起风格斩味条、剑框和光效。请停用其他斩味条。','rise-mobile-medicine':'使用药品时可移动。','monster-corpses':'保留狩猎后的怪物尸体。'})
english={
'native-menu':'Open page 3 of the original menu for supported mod controls. For optional Windows cheats and legacy discovery on a342dce, merge Optional/engine_modules into engine_modules and append gu_native_cheat_menu to its enabled.txt. Skip this on Android.',
'monster-teleport':'Teleport to a large monster in solo quests while idle on the ground with L + R + Up. See monster_teleport.ini.',
'monster-hide':'Toggle large monster visibility with L + Left or Right. See monster_hide.ini.',
'quest-batch-clear':'Changes quest progress and rewards. Use offline. At the counter Y selects, A confirms and B clears the selection.',
'free-transmog':'Customize appearance with 84 optional models. Undo mod-created transmog before removal.',
'three-palicos':'Solo third Palico test. Use a standby Palico. No gathering rewards for the third. See three_palicos.ini for controls.',
'guild-medal':'Open the guild-medal panel in Relink Mods settings for guild awards.',
'bow-spread':'Bow spread defaults to 50%. Character settings override bow_spread.ini. Supports native-menu.',
'rathian-ride':'Ride Rathian with test35 settings in romfs/nativeNX/plugins/rathian_ride.ini. Ignore old NRO comments.',
'no-area-move':'Disable area transitions at boundaries. Reuses no_area_move.ini in the save directory.',
'quest-slowmo':'Quest completion slow motion uses quest_slowmo.ini and saved settings. Supports native-menu.',
'progressive-sharpen':'Sharpen progressively and roll to cancel.',
'palico-no-aggro':'Prevent Palicoes from drawing aggro.',
'rise-sharpness':'Rise-style sharpness bar, frame and effects. Disable competing sharpness displays.',
'rise-mobile-medicine':'Move while using medicine.',
'monster-corpses':'Keep monster corpses after kills.'}

def guide(key,category,version):
    extra = '将 Optional/engine_modules 合并到 engine_modules，在其 enabled.txt 追加 gu_native_cheat_menu。' if key=='native-menu' else ''
    return f"""{category} {version} · {key}
功能
{tips.get(key,category)}{extra}
安装
适用 MHGU 1.4.0、Relink 原生 ABI 17，需支持对应模块服务，安卓需支持按平台选库。退出游戏，备份存档与配置，停用同功能旧版。将 runtime_mods 合并至当前 Relink 数据目录，保留自定义配置。启用 {key} 后重启。卸载时停用并移出 runtime_mods/{key}，按需恢复备份。通用包未在双端实测。

Features
{english[key]}
Installation
Requires MHGU 1.4.0 and Relink native ABI 17 with the relevant module services. Android requires platform-specific library selection. Exit, back up saves and settings and disable earlier versions. Merge runtime_mods into the active Relink data directory, preserving custom settings. Enable {key} and restart. To remove, disable it and move runtime_mods/{key} out. Restore backups as needed. This universal package has not been playtested on both platforms.
"""
