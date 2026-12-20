# 崛起风格盾斧 / Rise-Style Charge Blade v1.5.5-Recomp

[下载完整版 / Download Full](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/download/v1.5.5-Recomp/Rise-Style-Charge-Blade_v1.5.5-Recomp-Full.zip) · [下载裁剪版 / Download ARC Trimmed](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/download/v1.5.5-Recomp/Rise-Style-Charge-Blade_v1.5.5-Recomp-ARC-Trimmed.zip) · [发布页 / Release](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/tag/v1.5.5-Recomp)

支持替换技、疾替、翔虫受身和五选三的盾斧技能。

Includes Switch Skills, Switch Skill Swap, Wirefall and a choice of three out of five Charge Blade skills.

## 中文

### v1.5.5 更新

- **电锯回瓶**　地面和空中冲刺共用计数，每 5 次追加锯击命中回 1 瓶。主斧和挥空不计，回剑或收刀后重新累计。
- **空中冲刺**　剑、斧起手到第二斧、滑翔和瓶爆后撤期间过滤怪物身体的水平推力，落地逐步恢复。攻击伤害与地形碰撞保留。
- **强化 HUD**　内嵌《曙光》剑、盾、斧图标与强化闪光。红剑和红盾在最后 5 秒闪烁。升级时请移走整个旧版目录，避免残留 HUD 文件。
- **撞针**　钉入点向受击部位内收，标记随部位移动并随叠层变大。

### 操作提示

- **突进斩接蓄力二连斩**　移动拔剑时可以提前按住 A。持剑按 X+A 突进后，松开 X 并保持 A。摇杆回中，等蓄力闪光后松开 A。蓄力时长和松键时机不变，开启移动斩时方向+A 仍可派生移动斩。
- **盾牌变形**　修复普通变形和反击特化变形时盾牌偏离斧柄的问题，包括高速变形时的短暂错位。
- **空中冲刺电锯**　先用高压回填斧斩开启电锯，再按 ZL+X 发动空中冲刺，持续按住 X。ZL 可松开或按住，两斧接触目标时都能追加锯击。要接空中超解，红盾下松开起手组合，再按 X+A。

### 安装、设置与卸载

使用 MHGU 1.4.0 和支持 Forge 的 Recomp。两个版本仅选一个。完整版无需运行时合并，裁剪版需要支持 ARC 差分合并。不确定时选择完整版。关闭游戏，备份存档，把旧版盾斧和冲突的盾斧动作 MOD 移出 mods。只启用一份盾斧。解压后路径应为 `mods/RiseChargeBlade/romfs/nativeNX/`。包内含共用翔虫资源，可单装。

装备盾斧，在道具箱「更改风格・狩技」选择崛起风格，按 A 配置替换技。书页按 X 可设置肩键、移动斩、按键提示和技能。卸载前先切回原版风格，退出游戏后移除 MOD。

**验证范围**　Windows Recomp 0.22.2、Forge 2.0.0 单人训练，60 fps，独立存档和模拟按键。第 5、10、15、20 次追加命中均回瓶。剑斧起手、贴身冲刺、落地和瓶爆后撤已测。撞针和 HUD 沿用 v1.5.3、v1.5.4 实测。未测安卓、联机及实体手柄。

## English

### Changes in v1.5.5

- **Spinning axe**　Every five extra saw hits restore one phial across ground attacks and Air Dash. Primary swings and misses do not count. Switching back to sword mode or sheathing resets progress.
- **Air Dash**　Horizontal monster body push is suppressed from either startup through both swings, glide and phial recoil. It returns gradually on landing. Attack damage and terrain collision remain active.
- **Weapon HUD**　Embedded Sunbreak sword, shield and axe icons flash on activation. Sword and shield blink during the last five seconds. Remove the entire previous mod folder to avoid leftover HUD files.
- **Firing Pin**　Marks sit farther inside the struck part, follow its movement and grow with each stack.

### Controls

- **Forward Slash into Charged Double Slash**　Hold A early during a moving sword draw. For a drawn X+A Forward Slash, release X and keep holding A. Center the stick, then release A at the charge flash. Charge duration and release timing are unchanged. A direction plus A still triggers Sliding Slash when enabled.
- **Shield alignment**　The shield now seats on the axe handle during Morph Slash and Counter Morph Slash. This also fixes brief misalignment with Rapid Morph.
- **Air Dash saw hits**　Activate Condensed Spinning Slash, then use ZL+X for Air Dash. Keep holding X. You can hold or release ZL. Both swings can deal extra hits while in contact. For aerial SAED with a charged shield, release the opening buttons and press X+A again.

### Installation, settings and removal

Use MHGU 1.4.0 and Forge-enabled Recomp. Choose one edition. Full works without runtime ARC merging. ARC Trimmed requires it. Choose Full if unsure. Close the game, back up your save and move older versions and conflicting Charge Blade movesets outside mods. Install one copy only. Extract so the path is `mods/RiseChargeBlade/romfs/nativeNX/`. Shared Wirebug assets are included.

Equip a Charge Blade, select Rise Style under Change Style/Arts at the Item Box and press A to configure Switch Skills. Press X on either scroll for shoulder controls, Sliding Slash, button hints and skills. To uninstall, switch to a stock style, close the game and remove the mod.

**Testing**　Single-player training on Windows Recomp 0.22.2 with Forge 2.0.0 at 60 fps using an isolated save and simulated inputs. Extra hits 5, 10, 15 and 20 each restored a phial. Tested both Air Dash entries, close contact, landing and phial recoil. Firing Pin and HUD results carry over from v1.5.3 and v1.5.4. Android, multiplayer and physical controllers remain untested.

## 致谢 · Credits


感谢 MHGU Recomp、Forge 和构建工具维护者。原作素材属于 Capcom。源码实现与验证使用了 Codex。[构建工具](BUILD.md)

Thanks to the maintainers of MHGU Recomp, Forge and the build tools. Original game assets belong to Capcom. Codex assisted with implementation and verification. [Build tools](BUILD.md)
