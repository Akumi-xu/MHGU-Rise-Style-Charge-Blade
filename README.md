# 崛起风格盾斧 / Rise-Style Charge Blade v1.5.2-Recomp

[下载裁剪版 / Download ARC Trimmed](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/download/v1.5.2-Recomp/Rise-Style-Charge-Blade_v1.5.2-Recomp-ARC-Trimmed.zip) · [发布页 / Release](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/tag/v1.5.2-Recomp)

支持替换技、疾替、翔虫受身和五选三的盾斧技能。

Includes Switch Skills, Switch Skill Swap, Wirefall and a choice of three out of five Charge Blade skills.

## 中文

### v1.5.2 修复

- **突进斩接蓄力二连斩**　移动拔剑时可以提前按住 A。持剑按 X+A 突进后，松开 X 并保持 A。摇杆回中，等蓄力闪光后松开 A。蓄力时长和松键时机不变，开启移动斩时方向+A 仍可派生移动斩。
- **盾牌变形**　修复普通变形和反击特化变形时盾牌偏离斧柄的问题，包括高速变形时的短暂错位。
- **空中冲刺电锯**　先用高压回填斧斩开启电锯，再按 ZL+X 发动空中冲刺，持续按住 X。ZL 可松开或按住，两斧接触目标时都能追加锯击。要接空中超解，红盾下松开起手组合，再按 X+A。

### 安装、设置与卸载

使用 MHGU 1.4.0 和支持 Forge、ARC 差分合并的 Recomp。关闭游戏，备份存档，把旧版盾斧和冲突的盾斧动作 MOD 移出 mods。只启用一份盾斧。解压后路径应为 `mods/RiseChargeBlade/romfs/nativeNX/`。包内含共用翔虫资源，可单装。若运行环境不支持 ARC 合并，请用 [arcBarber](https://gamebanana.com/tools/24820) 的 [4 REGROW](https://gamebanana.com/tuts/20475)，依次选择自己的原版 RomFS、裁剪包和新的输出目录，仅安装本地还原版。

装备盾斧，在道具箱「更改风格・狩技」选择崛起风格，按 A 配置替换技。书页按 X 可设置肩键、移动斩、按键提示和技能。卸载前先切回原版风格，退出游戏后移除 MOD。

**验证范围**　Windows Recomp 0.22.2、Forge 2.0.0 单人训练，60 fps，独立存档和模拟按键。v1.5.2 验证两种突进起手、蓄力二连、移动斩、盾突、装瓶和回避。变形与空中锯击沿用 v1.5.1 的实测。未测安卓、联机、实体手柄或其他 MOD 共装。

## English

### Fixes in v1.5.2

- **Forward Slash into Charged Double Slash**　Hold A early during a moving sword draw. For a drawn X+A Forward Slash, release X and keep holding A. Center the stick, then release A at the charge flash. Charge duration and release timing are unchanged. A direction plus A still triggers Sliding Slash when enabled.
- **Shield alignment**　The shield now seats on the axe handle during Morph Slash and Counter Morph Slash. This also fixes brief misalignment with Rapid Morph.
- **Air Dash saw hits**　Activate Condensed Spinning Slash, then use ZL+X for Air Dash. Keep holding X. You can hold or release ZL. Both swings can deal extra hits while in contact. For aerial SAED with a charged shield, release the opening buttons and press X+A again.

### Installation, settings and removal

Use MHGU 1.4.0 with Forge and runtime ARC merging in Recomp. Close the game, back up your save and move older versions and conflicting Charge Blade movesets outside mods. Install one copy only. Extract so the path is `mods/RiseChargeBlade/romfs/nativeNX/`. Shared Wirebug assets are included. If your build lacks ARC merging, use [arcBarber](https://gamebanana.com/tools/24820) and select [4 REGROW](https://gamebanana.com/tuts/20475). Choose your original RomFS, the trimmed ZIP and a new output directory, then install only the locally rebuilt copy.

Equip a Charge Blade, select Rise Style under Change Style/Arts at the Item Box and press A to configure Switch Skills. Press X on either scroll for shoulder controls, Sliding Slash, button hints and skills. To uninstall, switch to a stock style, close the game and remove the mod.

**Testing**　Single-player training on Windows Recomp 0.22.2 with Forge 2.0.0, 60 fps, a separate save and simulated inputs. The v1.5.2 tests covered both Forward Slash entries, Charged Double Slash, Sliding Slash, Shield Thrust, phial loading and evasion. Morph alignment and Air Dash saw hits were tested in v1.5.1. Android, multiplayer, physical controllers and other mod combinations were not tested.

## 致谢 · Credits


感谢 MHGU Recomp、Forge 和构建工具维护者。原作素材属于 Capcom。源码实现与验证使用了 Codex。[构建工具](BUILD.md)

Thanks to the maintainers of MHGU Recomp, Forge and the build tools. Original game assets belong to Capcom. Codex assisted with implementation and verification. [Build tools](BUILD.md)
