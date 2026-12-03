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

结果为 `build/MHGU-Rise-Style-Charge-Blade_v0.9-Recomp.zip`。解压该 ZIP 后按其中的 `说明.txt` 安装。用 `-Output` 可指定另一位置。

The result is `build/MHGU-Rise-Style-Charge-Blade_v0.9-Recomp.zip`. Extract that ZIP and follow `说明.txt` to install. Use `-Output` to select another destination.

使用上述环境重建并对照本机测试版，22 个 `romfs` 文件逐字节一致，包括插件与 102 项请求音库。

In the environment above, all 22 rebuilt `romfs` files matched the locally tested v0.9 build byte for byte, including the plugin and the 102-request audio bank.

构建工作目录内的 junction 指向本地转储和工具。清理工作目录时先移除 junction 本身，保护它们对应的原始目录。

Junctions inside the build workspace point to your dumps and tools. Remove the junctions themselves before cleaning the workspace to protect their target directories.
