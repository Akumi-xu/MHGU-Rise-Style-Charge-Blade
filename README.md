# 崛起风格盾斧 · Rise-Style Charge Blade

## 中文

**v0.9-Recomp** 为 MHGU 的盾斧加入独立的崛起风格，包括红蓝书与替换技、铁虫丝技、疾翔、壁跑、翔虫受身、道具轮盘、移动喝药和手柄震动。v0.9 按《曙光》的招式事件换入炎火铁盾斧Ⅰ的六个挥声样本，并匹配先前实装的响度。

[下载本地构建包](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/download/v0.9-Recomp/MHGU-Rise-Style-Charge-Blade_v0.9-Recomp_Local-Builder.zip) · [发布页](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/tag/v0.9-Recomp)

- **兼容与验证**　MHGU 1.4.0、Windows Recomp 0.21.1、Forge 2.0.0。单人 60 fps 测试覆盖代表招式和音效。移动版 Recomp、主机与联机待验证。
- **构建**　解压构建包，准备自己的 MHGU RomFS 和 Nintendo Switch《崛起：曙光》RomFS，再按 [构建说明](BUILD.md) 生成可安装的 ZIP。发布附件是本地构建工具，原版资源由自己的转储提供。
- **安装或更新**　退出 Recomp。把生成包的 `romfs` 放入 `mods/MHGU_Rise_Style_Charge_Blade/`。更新时覆盖同一目录的 MOD 文件。只启用一套崛起风格盾斧。
- **启用和设置**　装备盾斧，在道具箱的「更改风格・狩技」选择「崛起风格」。按 A 配置替换技，L/R 切换书页，Y 打开轮盘预设。类型 5 使用原生选项第 3 页，使用集成版时停用独立的 `rise_controls.nro`。音量随原生选项调节。
- **卸载**　在道具箱切回普通风格，退出 Recomp，再禁用或移走 MOD 目录。

## English

**v0.9-Recomp** adds a dedicated Rise Style for Charge Blade in MHGU. It includes Switch Skills and Swap Scrolls, Silkbind attacks, Wiredash, wall running, Wirefall, a radial item menu, drinking while moving, and controller rumble. v0.9 maps six Kamura C. Blade I swing samples to their corresponding Sunbreak events while matching the previous in-game mix levels.

[Download the local builder](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/download/v0.9-Recomp/MHGU-Rise-Style-Charge-Blade_v0.9-Recomp_Local-Builder.zip) · [Release page](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/tag/v0.9-Recomp)

- **Compatibility and testing**　MHGU 1.4.0, Windows Recomp 0.21.1, and Forge 2.0.0. Representative moves and sounds were tested solo at 60 FPS. Mobile Recomp, console, and multiplayer remain untested.
- **Build**　Extract the local builder. Follow [the build guide](BUILD.md) to create an installable ZIP from your own MHGU and Nintendo Switch Monster Hunter Rise: Sunbreak RomFS dumps. The release asset contains the builder. Original game resources come from your dumps.
- **Install or update**　Close Recomp. Put `romfs` from the generated ZIP inside `mods/MHGU_Rise_Style_Charge_Blade/`. Update by replacing the mod files in the same folder. Enable a single copy of Rise-Style Charge Blade.
- **Enable and configure**　Equip a Charge Blade and choose Rise Style under Change Style / Hunter Arts at the item box. Press A for Switch Skills, L/R to change scrolls, and Y for radial presets. Type 5 uses page 3 of the native options. Disable the separate `rise_controls.nro` when using the integrated version. Sounds follow the in-game volume settings.
- **Uninstall**　Switch to a stock style at the item box, close Recomp, then disable or remove the mod folder.

## 致谢 · Credits

感谢 MHGU Recomp、Forge 和 [构建工具](BUILD.md) 的维护者。原作素材属于 Capcom。源码实现与验证使用了 Codex。

Thanks to the maintainers of MHGU Recomp, Forge, and the [build tools](BUILD.md). The original game assets belong to Capcom. Codex assisted with implementation and verification.
