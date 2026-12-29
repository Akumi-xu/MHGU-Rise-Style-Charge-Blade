"""Runtime guide template for package_re_efx.py."""
from package_expansion import quick_guide


def guide(full, dual=False, universal=False):
    text = quick_guide(full)
    zh = '无需运行时合并 ARC。完整资源可能覆盖其他 MOD 对同一 ARC 的修改。' if full else '需要支持 ARC 差分合并。'
    en = ('No runtime ARC merging required. Full archives may override other edits to the same files.'
          if full else 'Requires partial ARC merging.')
    def section(start, end, replacement):
        nonlocal text
        a = text.index(start)
        text = text[:a] + replacement + text[text.index(end, a):]
    section('MHGU 1.4.0 + Forge', '3. 装备盾斧', f"""仅适用于 MHGU 1.4.0 和支持原生 Runtime Mods 的 Windows MHGUXX-Relink。
宿主须包含 PR #5 至 #11 和 #13 的接口，建议同时包含 #12。只装一个版本。{zh}
1. 换回原版风格并退出游戏。将旧版盾斧、配对试点和单独补丁移出加载目录，保留存档。
2. 将包内 mods 和 runtime_mods 两个目录复制到 mhguxx-relink.exe 所在目录。
   确认资源在 mods/RadiantCB/romfs/nativeNX，插件在 runtime_mods/cb-combat/combat.dll。
   在 Mods 中启用 RadiantCB。在 runtime_mods/enabled.txt 中单独一行写 cb-combat。
   文件不存在时新建，保留其他条目并避免重复。重新启动游戏。无需 Forge 插件。
""")
    section('卸载　', '──', """HUD 设置　F1 → Mods → Radiant Charge Blade HUD。安卓、联机及混装未验证。
卸载　换回原版风格并退出游戏。从 enabled.txt 移除 cb-combat，移走以上两个 MOD 子目录，保留存档。

""")
    section('MHGU 1.4.0 + Forge', '3. Equip a Charge Blade', f"""Requires MHGU 1.4.0 and Windows MHGUXX-Relink with native Runtime Mods.
Requires the APIs from PRs #5 through #11 and #13. #12 is recommended. Install one edition only. {en}
1. Select a stock style and quit. Move previous Charge Blade builds, paired pilots and separate patches
   outside the active mod directories. Keep your saves.
2. Copy mods and runtime_mods next to mhguxx-relink.exe. Assets go in mods/RadiantCB/romfs/nativeNX
   and the plugin in runtime_mods/cb-combat/combat.dll. Enable RadiantCB in Mods.
   Add cb-combat on its own line to runtime_mods/enabled.txt. Create the file if absent.
   Keep other entries and avoid duplicates. Restart the game. No Forge plugin required.
""")
    text = text.split('Uninstall   ')[0] + """HUD settings   F1 → Mods → Radiant Charge Blade HUD. Android, multiplayer and mod combinations are untested.
Uninstall   Select a stock style and quit. Remove cb-combat from enabled.txt and move both mod subfolders
            outside the active directories. Keep your saves.
"""
    if universal:
        section("仅适用于 MHGU", "3. 装备盾斧", f"""适用 MHGU 1.4.0，Windows x64 或 Android ARM64（API 29+）。使用包含 #18 的 Relink 0.25.0-preview 或兼容构建。
仅选一个版本。{zh}
1. 换回原版风格后退出，移走旧盾斧 NRO、试点插件和单独补丁。保留存档和其他 MOD。
2. 将包根的 mods 和 runtime_mods 一起合并到 Windows 的 EXE 所在目录，或安卓 Relink 设置的文件夹（与 mhguxx-relink.ini 同级）。
   保留 runtime_mods/cb-combat 中的 mod.ini、combat.dll 和 libcb_combat.so，宿主自动选库。无需 Forge 插件。
   启用 RadiantCB。Windows 在 runtime_mods/enabled.txt 单独一行追加 cb-combat，文件不存在时新建，保留其他条目并避免重复。
   安卓含 #20 的版本默认自动加载。若曾停用，请在「模组 → 运行时模组」重新启用。重启游戏。
""")
        section("HUD 设置　", "──", """HUD 设置　模组 → Radiant Charge Blade HUD。安卓实机和联机未验证。
卸载　换回原版风格后退出，移走 mods/RadiantCB 和 runtime_mods/cb-combat。从启用列表中移除相应条目，保留存档。

""")
        section("Requires MHGU", "3. Equip a Charge Blade", f"""MHGU 1.4.0 on Windows x64 or Android ARM64 (API 29+). Use Relink 0.25.0-preview with #18 or a compatible build.
Choose one edition. {en}
1. Switch to a stock style and quit. Remove old Charge Blade NROs, pilot plugins and standalone patches. Keep saves and other mods.
2. Merge both mods and runtime_mods into the Windows EXE folder or the configured Android Files folder beside mhguxx-relink.ini.
   Keep mod.ini, combat.dll and libcb_combat.so together in runtime_mods/cb-combat. Relink selects the library. No Forge plugin required.
   Enable RadiantCB. On Windows add cb-combat once on its own line to runtime_mods/enabled.txt. Create it if absent and keep other entries.
   Android builds with #20 load automatically. If disabled, re-enable it in Mods → Runtime Mods. Restart the game.
""")
        text = text.split("HUD settings   ")[0] + """HUD settings   Mods → Radiant Charge Blade HUD. Android devices and multiplayer are untested.
Uninstall   Switch to a stock style and quit. Move mods/RadiantCB and runtime_mods/cb-combat out of the mod folders.
            Remove their enablement entries if present. Keep your saves.
"""
    elif dual:
        section("仅适用于 MHGU", "3. 装备盾斧", f"""适用 MHGU 1.4.0 与 MHGUXX-Relink，Windows x64 或 Android ARM64（API 29+）。
需要原生 ABI v17 及 #5–11、#13 接口。Android 还需要支持从应用私有目录加载原生 MOD 的宿主。
旧版 13b5aec 不支持。仅选一个版本。{zh}
1. 换回原版风格后退出。移走旧盾斧、试点插件和单独补丁，保留存档。
2. Windows 目标为 EXE 所在目录。安卓目标为 Relink 设置中的文件夹（与 mhguxx-relink.ini 同级）。
   先复制包根目录的 mods，再从 Windows 或 Android 文件夹中复制 runtime_mods 到同一目标。
   不复制外层平台目录，不混用两份 mod.ini。无需 Forge 插件。
   启用 mods/RadiantCB，在 runtime_mods/enabled.txt 中另起一行写 cb-combat，没有文件就新建。
   保留其他条目并避免重复。重启后查看 log.txt，确认 loaded cb-combat 和 standalone hooks=67。
""")
        section("HUD 设置　", "卸载　", "HUD 设置　Mods → Radiant Charge Blade HUD。联机及混装未验证。\n")
        section("Requires MHGU", "3. Equip a Charge Blade", f"""MHGU 1.4.0 with MHGUXX-Relink on Windows x64 or Android arm64-v8a (API 29+).
Requires native ABI v17 and exports from #5–11 and #13. Android also requires a host that stages
native mods in app-private storage. Build 13b5aec is incompatible. Choose one edition. {en}
1. Switch to a stock style and quit. Move older builds, pilots and patches outside the mod folders.
   Keep your saves.
2. Target the EXE folder on Windows or the configured Files folder on Android (beside mhguxx-relink.ini).
   Copy the top-level mods folder, then copy runtime_mods from Windows OR Android to the same target.
   Do not copy the enclosing platform folder or mix manifests. No Forge plugin required.
   Enable mods/RadiantCB. Add cb-combat once on its own line to runtime_mods/enabled.txt.
   Create it if absent and keep other entries. Restart and check log.txt for loaded cb-combat and standalone hooks=67.
""")
        section("HUD settings   ", "Uninstall   ", "HUD settings   Mods → Radiant Charge Blade HUD. Multiplayer and mod combinations untested.\n")
    return text.replace('-Recomp ·', '-Recomp · Runtime Mods ·').replace('\n','\r\n').encode('utf-8-sig')
