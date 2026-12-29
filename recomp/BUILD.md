# 凌光盾斧 / Radiant Ascension Charge Blade v4.1-Relink

## 中文

此源码快照保留 MHGU 1.4.0 的盾斧逻辑、共用翔虫与绘制代码、双端适配器、配置模板和部分资源生成工具。模块为 `cb-combat`，资源目录为 `mods/RadiantCB`。版本来自 `01_plugins/rise_charge_blade/package_expansion.py`。构建时会替换 `combat.ini` 中的占位版本。公开副本提取了当前使用的打包函数和常量，省去旧打包入口。配置 `CB_WILDS_DEMO` 指向自己的素材目录。

**单独检出无法生成完整成品。** 私有暂存器、原版及转换后的游戏音画、动作、ARC、生成表、测试数据和第三方 MOD 素材均未附带。需要有权使用的 MHGU、Rise/Sunbreak、Wilds Demo 和 Ascendance Backport 输入。原工程的私有暂存步骤会准备带 `.mhgu-task` 标记的 `02_build/latest/runs/<run>` 目录，包含 `headers/`、`ship/romfs/` 和第七阶段 `efx/`。其中包括 EX51 动作差分、音效时间表、共享道具和 HUD 头文件。动作派生表 `cb_fsm_data.h` 由 `cb_fsm.py --write` 比对本机 Steam 和 Switch 数据后生成。不得将这些生成输入放入公开仓库。

需另备下方所列工具、SDK 及项目辅助模块。命令展示私有输入齐全后的顺序，运行目录为 `01_plugins/rise_charge_blade`。变量分别为已暂存任务、含 runtime 目录的 SDK 和 NDK 的绝对路径。每步成功才继续。最后一步生成含本机素材的通用包，只供本机使用。此公开快照未独立重建或实机验证。

## English

This MHGU 1.4.0 source snapshot covers Charge Blade logic, shared Wirebug and rendering code, both native adapters, configuration templates and selected asset tools. The module ID is `cb-combat` and the overlay is `mods/RadiantCB`. The builder replaces the placeholder in `combat.ini` with the version from `01_plugins/rise_charge_blade/package_expansion.py`. The public copy retains the active packaging functions and constants and omits legacy packers. Set `CB_WILDS_DEMO` to your own asset directory.

**A checkout alone cannot reproduce the complete build.** The private staging tool, original and converted game assets, audio, motions, ARCs, generated tables, test data and third-party mod assets are excluded. Supply authorized MHGU, Rise/Sunbreak, Wilds Demo and Ascendance Backport inputs locally. Private staging prepares a marked `02_build/latest/runs/<run>` directory with `.mhgu-task`, `headers/`, `ship/romfs/` and stage 7 `efx/`, including the EX51 motion delta, audio timeline, shared item and HUD headers. Generate `cb_fsm_data.h` using `cb_fsm.py --write` with matching Steam and Switch sources. Keep generated inputs private.

Supply the tools, SDK and project helpers below separately. The commands show the sequence after private staging, from `01_plugins/rise_charge_blade`. Use absolute paths for the prepared run, SDK containing the runtime directory and NDK. Stop on any failure. The final universal package contains local assets and is for local use only. This public snapshot has not been independently rebuilt or tested in game.

## 外部依赖 / External dependencies

- Windows x64, Python 3, pyelftools, NumPy, Pillow, ARM GNU Toolchain (`arm-none-eabi-gcc`), MSYS2 UCRT64 Clang, Android NDK r27c (ARM64 API 29), Relink SDK ABI 17/992.
- REasy 8c35b7c, RE-Mesh-Editor GDeflateWrapper, .NET 10, REE-Lib, ZstdSharp.Port 0.8.5, ASTC decoder.
- 项目辅助模块示例 / Additional workspace helpers include `animation_port`, `arc_pack`, `extract_longsword`, `gu_lmt` and `texwrite`.

设置 `CB_RISE_STEAM` 指向本机 MonsterHunterRise 目录。斧增幅还需要 Ascendance-Backport 2ad91002 的 wpEX09_00 动作文件。

Set `CB_RISE_STEAM` to your local MonsterHunterRise directory. Axe Boost also requires the wpEX09_00 motion file from Ascendance-Backport 2ad91002.

## 本机构建顺序 / Local build sequence

```powershell
foreach ($script in 'build_roll_links.py','build_weapon_banks.py','build_weapon_effects.py','build_ascendance.py') {
    python -B -X utf8 $script "$run"
    if ($LASTEXITCODE) { throw $script }
}
python -B -X utf8 relink_native_pilot/standalone/build_runtime.py "$run" "$sdk" --ndk "$ndk"
if ($LASTEXITCODE) { throw 'build_runtime.py' }
python -B -X utf8 package_re_efx.py "$run" "$run" --stage 7
```
