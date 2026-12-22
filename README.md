# 崛起风格盾斧 / Rise-Style Charge Blade v1.6.20-Recomp

[裁剪版 / ARC-Trimmed](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/download/v1.6.20-Recomp/Rise-Style-Charge-Blade_v1.6.20-Recomp-ARC-Trimmed.zip) · [完整版 / Full](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/download/v1.6.20-Recomp/Rise-Style-Charge-Blade_v1.6.20-Recomp-Full.zip) · [发布页 / Release](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/tag/v1.6.20-Recomp) · [完整操作 / All controls](说明.txt)

## 中文

为 MHGU 盾斧加入崛起风格、红蓝替换技书、翔虫、红剑和电锯。扩展动作包括超高压属性斩、追加解放、空中超解和全解放。

### 从 v1.6.12 升级

- 空中冲刺两次挥斧连续上升，改善怪物挤压和超解落地衔接。红剑变斧可启动电锯，每 5 次追加锯击命中回复 1 瓶。
- 超高压蓄力时金色瓶表示预留，出斩扣瓶时闪白。右侧圆环显示自动回能进度，白环到黄能量，黄环到红能量，满档亮红。实际消耗 2／3／4／5 瓶分别获得 10／20／40／60 秒基础回能时间。
- 消耗五瓶后，60 秒内上限升至十瓶，全解放起手加速，快速装瓶从 45 帧缩短至 22 帧。红盾下成功防御判定（GP）后按 X+A 可反击超解。没有独立 Boost 槽，也不会立即赠送剑能量。
- 新增剑、斧 Boost 启动派生。修复持续按 A 误开盾或盾突、斧模式组合键抢招，以及超高压和电锯同时输入时的优先级。

### 安装和设置

1. 需要 MHGU 1.4.0 和支持 Forge 的 Recomp。两包功能相同，只装一个。支持 ARC 差分合并时推荐裁剪版，否则用完整版。无需另装原 PC MOD。
2. 退出游戏，把旧盾斧目录移到 mods 外。解压所选包，确认路径为 mods/RiseChargeBlade/romfs/nativeNX。不要与其他盾斧风格版本叠装。
3. 装备盾斧，在道具箱「更改风格・狩技」选择崛起风格。按 A 设置替换技，在书页按 X 进入盾斧设置，移动斩按红蓝书独立开关。卸载前换回原版风格，退出后移走 MOD 目录。

### 按键速查

武器键默认为 R，分离操作为 ZR。加号表示同时按，箭头表示依次输入。

| 目标 | 操作 |
|---|---|
| 装瓶、变形、红盾 | 剑击积能后点按武器键+A 装瓶。武器键+X 变斧，斧模式按武器键回剑。斧模式 X+A 出大解，起手按武器键取消并消耗瓶子开红盾。 |
| 剑 Boost | 剑模式按住武器键+A 至装瓶第 20 帧。装瓶后按住 X 按当前书蓄力，原来的 A 可不松。想盾突先松 A 再按 X+A，单独持续按 A 可开红盾。 |
| 斧 Boost | 装备反击特化变形斩，原地武器键+A 防御装瓶。一直按 A 留瓶。第 50～63 帧按 X 蓄力、松开后重按 A 开盾、X+A 解放。窗口内两键可相隔最多 4 帧。 |
| 超高压 | 选高压属性斩，有红盾和瓶时点按武器键+A → 按住 X → 追加 A → 松 X 出斩。防御和 A 同帧优先超高压，前 15 帧单独追加防御转电锯。 |
| 追加解放、全解放 | 大解挥完按 A 追加。红盾下超解收招时再按 X+A 接全解放。点按尽快砸地，按住至第 64 帧可在有空位且能量足够时插入快速装瓶。 |
| 疾替、翔虫 | ZL+X+A 切书。拔刀 ZL+X 为变形前进或空中冲刺，ZL+A 为完全充能反击、击斧跳跃或随机应变之架势。可受身时用方向+ZL+B。 |
| 空中超解 | 红盾下空中冲刺时按 X+A。开锯时可松 ZL、保持 X 再点 A。松 X 再单按 A 则消耗一瓶后撤。 |

**打出两轮瓶爆**　先开红盾并装瓶，再用蓄力二连斩命中 → X 回旋斩 → 分三次按 X+A，依次接盾突、超解、全解放。第二轮由保留的剑能量决定。低于 30 不补，30～45 加 3，46 以上加 5。装填数 UP 改为加 5／10，仍受空瓶位限制。刚装瓶就超解通常没有能量可补。

**验证范围**　Windows Recomp 0.23.4、Forge 2.0.0，60 fps 单人隔离训练，虚拟按键。裁剪版实测双书切换、移动斩、虫技、撞针和 Boost 派生。完整版实测防御装瓶、组合键、切书蓄力与超高压。部分用例预设能量、盾和瓶数。未验证安卓、联机、实体手柄和其他 MOD 混装。

## English

Adds Rise Style to the MHGU Charge Blade with two Switch Skill scrolls, Wirebugs, charged sword, spinning axe, a high-pressure finisher, follow-up discharge, aerial SAED and Full Release.

### Changes since v1.6.12

- Air Dash climbs through both swings with smoother body contact and SAED landings. Morphing with a charged sword activates spinning axe. Every five extra saw hits restore one phial.
- Gold phials show reservations during the high-pressure charge. Spent phials flash white. The ring tracks passive energy gain from white to yellow to red. Spending 2/3/4/5 phials gives 10/20/40/60 seconds of base recovery.
- Spending five raises capacity to ten for 60 seconds, speeds up Full Release startup and shortens its quick reload from 45 to 22 frames. With a charged shield, press X+A after a successful guard point to counter with SAED. There is no separate Boost meter or instant energy grant.
- Added sword and axe Boost follow-ups. Fixed accidental shield charges and thrusts from held A, overlapping axe inputs and competing high-pressure and spinning axe commands.

### Installation and settings

1. Requires MHGU 1.4.0 and Forge-enabled Recomp. Both editions have the same moves. Install only one. Choose ARC-Trimmed if your build merges partial ARCs, otherwise use Full. No original PC mod required.
2. Quit and move the old Charge Blade folder outside mods. Extract the chosen package so the path is mods/RiseChargeBlade/romfs/nativeNX. Do not stack Charge Blade style versions.
3. Equip a Charge Blade and select Rise Style in the Item Box style and Hunter Arts menu. Press A to set Switch Skills and X on a scroll for settings. Sliding Slash is independent per scroll. To uninstall, switch to a stock style, quit and remove the mod folder.

### Controls

Weapon means R by default or ZR with split controls. Plus means together. Arrows indicate successive inputs.

| Goal | Input |
|---|---|
| Load, morph, charge shield | Build energy with sword hits and tap weapon+A to load. Weapon+X morphs to axe, weapon returns to sword. Press X+A in axe mode for AED, then weapon during startup to spend phials and charge the shield. |
| Sword Boost | Hold weapon+A through reload frame 20. After loading, hold X for the current scroll’s charge even if A is still down. Release A and press X+A again for Shield Thrust. Keep holding A alone for shield charge. |
| Axe Boost | Equip Counter Morph Slash and use weapon+A with a neutral stick. Holding the original A retains phials. On frames 50–63 use X to charge, release and repress A to charge the shield, or X+A for discharge. Both inputs must fall within the window, up to four frames apart. |
| High-pressure finisher | Equip Condensed Element Slash. With a charged shield and phials, tap weapon+A → hold X → tap A → release X. Simultaneous guard and A favor the finisher. Guard alone in the first 15 charge frames starts spinning axe. |
| Discharge follow-ups | Press A after AED for the follow-up. Press X+A during SAED recovery for Full Release. Tap for the early slam or hold through frame 64 for quick reload with sufficient energy and space. |
| Swap and Wirebugs | ZL+X+A swaps scrolls. When drawn, ZL+X uses Morphing Advance or Air Dash. ZL+A uses Counter Peak Performance, Axe Hopper or Ready Stance. Use direction+ZL+B during the Wirefall window. |
| Aerial SAED | With a charged shield press X+A during Air Dash. With spinning axe, release ZL, keep X held and tap A. Release X before A for single-phial recoil. |

**Two volleys** — Charge your shield and load phials. Land Charged Double Slash → X for Roundslash → press X+A three separate times for Shield Thrust, SAED and Full Release. The second volley needs stored sword energy. Below 30 loads nothing, 30–45 adds 3, and 46 or higher adds 5. Load Up raises these to 5 and 10, limited by free slots. Going straight from a reload to SAED usually leaves no energy for the second volley.

**Test coverage** — Windows Recomp 0.23.4, Forge 2.0.0, 60 fps single-player training with isolated saves and virtual inputs. ARC-Trimmed covered both scrolls, Sliding Slash, Silkbinds, Firing Pin and Boost. Full covered guard reload, paired inputs, charge selection across swaps and the high-pressure finisher. Some cases used preset energy, shield and phials. Android, multiplayer, physical controllers and other mod combinations remain untested.

[操作手册 / Controls](说明.txt) · [构建 / Build](BUILD.md) · [License](LICENSE) · [Notice](NOTICE.md)

## 致谢 · Credits


感谢 MHGU Recomp、Forge 和构建工具维护者。原作素材属于 Capcom。源码实现与验证使用了 Codex。[构建工具](BUILD.md)

Thanks to the maintainers of MHGU Recomp, Forge and the build tools. Original game assets belong to Capcom. Codex assisted with implementation and verification. [Build tools](BUILD.md)
