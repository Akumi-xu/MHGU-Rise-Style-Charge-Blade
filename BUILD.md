# v1.7.0-Recomp

原生粒子构建需要本地 GU 特效索引。使用本地 atlas.sqlite、动作值工作簿及游戏转储运行 `python 06_tools/gu_effects/index.py`，生成 `05_reference/MHGU数据图鉴/原生特效素材库/effects.sqlite`。

Native effects require a local GU index. Run `python 06_tools/gu_effects/index.py` with your local atlas.sqlite, motion workbook and game dump to generate effects.sqlite.

在已配置的 MHGU 工作区运行以下命令。旧版 build.ps1 仅供历史参考。需要 Python 3.13、Arm GNU、自己的 MHGU 与曙光转储、Steam 安装及本地音画工具。将动作扩展的三份 MOTLIST 和两份 BNK 放在同一目录。仓库不分发这些输入。

Run in a configured MHGU workspace. The root build.ps1 is for older builds. Supply Python 3.13, Arm GNU, your own MHGU and Sunbreak dumps, Steam installation and local media tools. Place these five expansion inputs together. They are not distributed here.

- plw_chargeaxe_100.motlist.528
- wpg_chargeaxe_main_00_unique_001.motlist.528
- wpg_chargeaxe_sub_00_unique_001.motlist.528
- pl_com.bnk.2.x64
- pl_wp_c_axe_com.bnk.2.x64

```powershell
python -B 01_plugins/rise_charge_blade/build.py --full --expansion "$env:CB_EXPANSION" --local-source-feedback --recorded-audio-steam "$env:RISE_STEAM" --output "$run/build"
```

使用本地 work.ps1 生成的任务目录。将已验收的 v1.6.20 差分目录复制到 ship，替换插件，实测后用 package_expansion.py 传入任务目录打包。

Use a task directory from the local work.ps1 helper. Stage the validated v1.6.20 ARC-Trimmed tree under ship, replace the plugin, playtest and pass the task directory to package_expansion.py.

在成品目录保留对应版本裁剪包，使用新的任务目录和本地 MHGU 1.4.0 转储生成完整版。

Keep the matching ARC-Trimmed ZIP in the output directory. Use a fresh task directory and your local MHGU 1.4.0 dump to generate Full.

    python -B 01_plugins/rise_charge_blade/package_full.py "$run" --expansion

### HUD 输入 / HUD inputs

在构建前，从本地凌越 tex020034_0_IMLM4.tex.241106027 的首层解码 256×256 BC7 图集，保存为 RGBA PNG。下列脚本仅取 8 位透明度。素材不入仓。生成头文件时必须传入 --recorded-audio-steam 和音源目录，即使沿用旧 ARC。

Before building, decode the first 256×256 BC7 mip of your local Ascendance tex020034_0_IMLM4.tex.241106027 to an RGBA PNG. Run this from the workspace root to extract 8-bit alpha masks. Assets are not included. Always supply --recorded-audio-steam and its path when generating headers, even when reusing existing ARCs.

~~~python
from pathlib import Path
from PIL import Image
out = Path("04_assets/hud_patch")
out.mkdir(parents=True, exist_ok=True)
image = Image.open("tex020034_0_IMLM4.png")
assert image.size == (256, 256)
a = image.getchannel("A")
(out / "charge_auto_alpha.bin").write_bytes(a.crop((164,180,224,232)).tobytes() + a.crop((164,140,196,172)).tobytes())
(out / "charge_select_alpha.bin").write_bytes(a.crop((160,0,204,140)).tobytes())
~~~

## 历史版本 / Earlier releases
# v1.5.6-Recomp

沿用 v1.5.5 资源与插件启动标识。使用本次提交的源码重新编译插件。

Reuses the v1.5.5 assets and startup banner. Rebuild the plugin from this commit.

ARM 计时测试 / Timer checks

    python -B 01_plugins/rise_charge_blade/test_cb_skills.py

# v1.5.5-Recomp

沿用 v1.5.4 的资源。使用新版 build.py 生成包含剑盾斧图标的头文件，不再需要旧版任务 HUD ARC 和外置图集。使用 Python 3.13 和 Arm GNU 工具链，保留同级 `rise_shared_wire`。生成头文件和私有资源需要自己的 MHGU 1.4.0 RomFS、《曙光》转储、Steam 游戏目录和配套本地构建输入。仅克隆仓库无法生成安装包。

Use the v1.5.4 resources and regenerate the embedded weapon HUD headers with the current build.py. Omit legacy quest HUD archives and the external icon atlas. Use Python 3.13 and Arm GNU with the sibling `rise_shared_wire` directory. Generating headers and private assets requires your own MHGU 1.4.0 RomFS, Sunbreak dumps, Steam installation and matching local build inputs. A checkout alone cannot produce the installer.

```powershell
python -B 01_plugins/rise_charge_blade/build.py --full --local-source-feedback --recorded-audio-steam "$env:RISE_STEAM" --output build/cb
```

将 `RISE_STEAM` 设为本地游戏目录。已有配套生成表时，可在 `01_plugins/rise_charge_blade` 中调用 `build.compile_plugin`，传入含生成头文件的目录路径对象。安装时把输出的 `rise_charge_blade.nro` 放到同版资源的 `romfs/nativeNX/plugins/`。地面输入模拟使用 `python -B 01_plugins/rise_charge_blade/input_link_test.py`，另需 Unicorn 和 pyelftools。下方旧版脚本的版本号和肩键选项仅适用于历史版本。

Set `RISE_STEAM` to the local game directory. If the matching generated headers are available, call `build.compile_plugin` from `01_plugins/rise_charge_blade` with a Path to that directory. Place the resulting `rise_charge_blade.nro` in `romfs/nativeNX/plugins/` alongside the matching resources. For ground input simulation, run `python -B 01_plugins/rise_charge_blade/input_link_test.py` with Unicorn and pyelftools installed. Version numbers and shoulder options in the legacy scripts below apply to older releases.

# 本地构建 · Local build

## 输入 · Inputs

使用自己的 MHGU 1.4.0 RomFS，以及 Nintendo Switch《崛起：曙光》的基础 PAK 与标题更新 PAK。输出写入独立的 `build/` 工作目录和指定的 ZIP。

Use your own MHGU 1.4.0 RomFS and Nintendo Switch Rise: Sunbreak base and title-update PAKs. The builder writes to an isolated `build/` workspace and the selected ZIP.

## 工具路径 · Tool paths

准备 Windows x64 的本地构建环境。FFmpeg 可由 PATH 找到，Arm GCC 已在 PATH 时可以省略 `-ArmCc`。工具路径相对于 `-ToolRoot`。

Use a local Windows x64 build environment with FFmpeg on PATH. Omit `-ArmCc` if Arm GCC is already on PATH. Tool paths are relative to `-ToolRoot`.

| Path | Tool |
| --- | --- |
| `.tools/reasy-8c35b7c/source` | [REasy at 8c35b7c](https://github.com/yun-wulian/REasy/tree/8c35b7c39e47b26f27b9ef46e13fdd330c9ddbba) |
| `.tools/reasy-8c35b7c/python` | REasy `fastmesh`, CPython 3.13 Windows x64 native extension / Windows x64 原生扩展 |
| `.tools/android-ndk-r27c` | [Android NDK r27c](https://developer.android.com/ndk/downloads) |
| `.cache/gu-native` | [gu-native at 5e5b744](https://github.com/khorne-hub/gu-native/tree/5e5b7440226cdcc170f8819ba5fe51fdb8fd038a), supplying `runtime/nvn/astc.c` and its header |
| `.cache/mhw_anim_tools_core/core` | `core` from [MHW Anim Tools 1.1.0](https://github.com/wowo-dot/mhw-anim-tools/releases/tag/v1.1.0) |
| `.cache/mhw_audio_tools/wwiser-master` | [wwiser](https://github.com/bnnm/wwiser), source tree with `wwiser.py` |
| `.cache/mhw_audio_tools/vgmstream-r2168/vgmstream-cli.exe` | [vgmstream r2168](https://github.com/vgmstream/vgmstream/releases/tag/r2168) |
| `.cache/mhw_audio_tools/VGAudioCli-2.2.1.exe` | [VGAudio 2.2.1](https://github.com/Thealexbarney/VGAudio/releases/tag/v2.2.1) |

REasy 的原生扩展也可通过它的 [native_build.py](https://github.com/yun-wulian/REasy/blob/8c35b7c39e47b26f27b9ef46e13fdd330c9ddbba/utils/native_build.py) 从源码构建。可用 REasy 的外置 Python 目录或其默认位置加载扩展。

You can also build the REasy native extension from source using its [native build helper](https://github.com/yun-wulian/REasy/blob/8c35b7c39e47b26f27b9ef46e13fdd330c9ddbba/utils/native_build.py). REasy can load it from the external Python directory or its own standard location.

已验证的工具版本如下。第三方工具与 Python 模块由现有本地构建环境提供。

The following versions record the verified toolchain. The existing local build environment supplies the third-party tools and Python modules.

| Component | Version |
| --- | --- |
| CPython x64 | 3.13.15 |
| xPack Arm GNU | 15.2.1-1.1 |
| FFmpeg | N-128889-g88c46fce27 |
| NumPy | 2.5.5 |
| Pillow | 13.0.0 |
| zstandard | 0.25.0 |
| PyYAML | 6.0.3 |
| PySide6, Addons, Essentials and shiboken6 | 6.12.0 |
| SciPy | 1.18.1 |
| lz4 | 4.4.5 |
| mmh3 | 5.3.1 |

## 构建命令 · Build command

```powershell
.\build.ps1 -Python 'D:\local\python-env\Scripts\python.exe' -GURomfs 'D:\local\MHGU\romfs' -SunbreakRomfs 'D:\local\Sunbreak\romfs' -ToolRoot 'D:\local\mod-tools' -ArmCc 'D:\local\arm-toolchain\bin\arm-none-eabi-gcc.exe'
```

默认输出为 build/MHGU-Rise-Style-Charge-Blade_v0.13-Recomp.zip，使用 Recomp 原生分离操作。构建时加 -SharedR 生成合并 R 版本，输出文件名带 -Shared-R。也可用 -Output 指定另一位置。按生成包内的说明安装。

The default output is build/MHGU-Rise-Style-Charge-Blade_v0.13-Recomp.zip for Recomp's split shoulder controls. Pass -SharedR for the shared-R build, which carries the -Shared-R suffix. Use -Output to choose another destination and follow the install instructions in the generated ZIP.

构建工作目录内的 junction 指向本地转储和工具。清理工作目录时先移除 junction 本身，保护它们对应的原始目录。

Junctions inside the build workspace point to your dumps and tools. Remove the junctions themselves before cleaning the workspace to protect their target directories.

## Release 安装包 · Release installer

本地命令从转储生成基础资源。Release 安装包使用本版本的 Forge 源码、合并 R 配置及本机已验收的音画资源。音画处理脚本见 `01_plugins/rise_charge_blade/`，其中 `build_edge_streams.py` 和 `build_red_exhaust.py` 依次使用各自指定的本地候选包，`package_v012.py` 使用 v0.11.9 本地候选包与 v0.12 NRO 组装已验收的版本。上述本地候选包含单独的音画处理步骤，常规构建命令生成的基础包与 Release 安装包存在资源差异。

The local command generates base assets from your dumps. The Release installer uses this version’s Forge source, shared-R controls, and locally verified audio and visual assets. The source tree includes the build scripts in `01_plugins/rise_charge_blade/`. Run `build_edge_streams.py` and `build_red_exhaust.py` with their respective local candidate packages, and `package_v012.py` with the local v0.11.9 candidate and the v0.12 NRO. The local candidates received separate audio and visual processing, so the base command produces a package with different assets from the Release installer.


v0.13-Recomp 的正式安装包沿用 v0.12-Recomp 正式安装包的资源和合并 R 配置，替换为本版本源码构建的 `romfs/nativeNX/plugins/rise_charge_blade.nro`，并更新根目录说明。安装包见发布页。

The v0.13-Recomp Release installer uses the assets and shared-R configuration from the v0.12-Recomp Release installer, with a new `romfs/nativeNX/plugins/rise_charge_blade.nro` built from this version and updated installation notes. The installer is attached to the Release.
