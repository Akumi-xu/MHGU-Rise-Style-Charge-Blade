> **维护范围**　后续更新、兼容性适配和问题排查仅面向 [MHGUXX-Relink](https://github.com/MHRelink/MHGUXX-Relink)。如需使用 Forge，请自行基于源码移植、编译和测试。项目不再提供 Forge 安装包或技术支持。
>
> **许可说明**　本版原创内容未设置项目许可证。第三方材料保留各自的版权与许可声明。
>
> **Support**　Future updates, compatibility work and troubleshooting are limited to [MHGUXX-Relink](https://github.com/MHRelink/MHGUXX-Relink). Forge users will need to port, build and test the source themselves. Forge builds and support are no longer provided.
>
> **Licensing**　No project license is specified for the original work in this version. Third-party terms and copyright notices still apply.

# 凌光盾斧 / Radiant Ascension Charge Blade v4.1-Relink

剑斧变形、瓶爆与凌越追加招式。 Sword and axe transitions, phial bursts and Ascension moves.

**[下载通用安装包 / Download RadiantCB_v4.1-Relink.zip](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/download/v4.1-Relink/RadiantCB_v4.1-Relink.zip)** · [发布页 / Release](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/tag/v4.1-Relink) · [源码与构建 / Source and build notes](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/blob/v4.1-Relink/recomp/BUILD.md)

MHGU 1.4.0 · MHGUXX-Relink Native ABI 17 · Windows x64 + Android ARM64

## 更新内容

- 斧增幅恢复凌越的双斧击，收招仍持斧。留 X、A 或 X+A 可提前派生。松开后从第 99 帧重新输入，第 134 帧起 X+A 按红盾状态出全解放或大解，第 140 帧起 X 上捞、A 一解。方向+A 遵循当前书的移动斩设置。
- 提前 GP 成功立即装瓶，已装过不会重复结算。无红盾 GP 后 X+A 和单按 A 都可延迟追解，出斩才扣瓶。保留双书及五瓶超高压开启十瓶的机制。
- 自上次公开版 v3.8 起，还修复了菜单接管后残留的翔虫与落地输入，以及砸地会心、飞燕、防御强化和体术的适用范围。

包内说明沿用 v4.1-Recomp 旧后缀，与本次发布为同一版本。

## 安装与更新

1. 下载上面的通用 ZIP。GitHub 自动生成的 Source code 压缩包仅供开发使用。请使用支持按平台选库与 ARC 差分合并的 Relink。
2. 换回原版风格，存档并退出游戏。备份存档、个人配置和旧版目录。移走同一武器的旧版和 Forge 插件，避免重复加载。
3. 将 ZIP 中的 `mods` 和 `runtime_mods` 一起合并到当前 Relink 数据根目录，保留两端的库文件。启用 `mods/RadiantCB` 和 `runtime_mods/cb-combat`，保留其他 MOD 的顺序。操作和设置见包内说明。
4. 卸载时先换回原版风格并存档退出，再禁用并移走上述两个目录。回退时成对恢复备份。

**验证范围**　Windows x64 60 FPS 隔离训练场实测了双斧击、派生、GP 装瓶、切书及十瓶。Android ARM64 仅编译。未测联机和实体手柄。

## Changes

- Axe Boost restores both Ascension swings and ends in Axe mode. Keep X, A or X+A held for an early follow-up. Release and press again from frame 99. From frame 134, X+A gives Full Release with a charged shield or AED otherwise. From frame 140, X gives Rising Slash and A gives ED I. Direction+A respects the active scroll's moving slash setting.
- An early guard point loads phials once. After an Axe Boost GP, A or uncharged X+A can delay the follow-up AED. Only the swing spends a phial. Both scrolls and the ten-phial capacity unlocked by spending five phials on the high-pressure slash remain available.
- Also includes fixes since v3.8 for stale Wirebug and landing inputs after menu use, slam affinity, Airborne, Guard Up and Constitution.

The included guide uses the previous v4.1-Recomp suffix for this same build.

## Installation and updates

1. Download the universal ZIP above. GitHub's Source code archives are for developers. Use a Relink build with platform-specific library selection and ARC delta merging.
2. Switch to a stock style, save and quit. Back up your save, settings and previous installation. Remove older copies of this weapon mod and its Forge plugin.
3. Merge both `mods` and `runtime_mods` into the active Relink data root. Keep both native libraries. Enable `mods/RadiantCB` and `runtime_mods/cb-combat` without reordering other mods. See the bundled guide for controls and settings.
4. To uninstall, return to a stock style, save and quit, then disable and remove both directories. Restore both backups together to roll back.

**Test coverage**　Isolated Windows x64 training at 60 FPS covered both swings, follow-ups, GP loading, scroll swaps and ten-phial capacity. Android ARM64 was built only. Multiplayer and physical controllers were not tested.

## 开发 / Development

当前版本的源码与构建说明见 [recomp/BUILD.md](recomp/BUILD.md)。请以 `recomp/` 为准，目录外的旧版工程仅供历史参考。构建需要自行准备工具链、SDK、游戏资源及本地生成数据，无法仅凭仓库重建安装包。

See [recomp/BUILD.md](recomp/BUILD.md) for the current source and build requirements. Older project files outside `recomp/` are historical references. The repository alone cannot reproduce the release. Supply the toolchain, SDK, game assets and locally generated data separately.
