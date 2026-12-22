# 崛起风格盾斧 / Rise-Style Charge Blade v1.6.12-Recomp

[裁剪版 / ARC-Trimmed](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/download/v1.6.12-Recomp/Rise-Style-Charge-Blade_v1.6.12-Recomp-ARC-Trimmed.zip) · [完整版 / Full](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/download/v1.6.12-Recomp/Rise-Style-Charge-Blade_v1.6.12-Recomp-Full.zip) · [Release](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/tag/v1.6.12-Recomp)

## 中文

四向斧垫步现在支持回避性能、回避距离 UP、体术、对应复合技能和强走药。收刀跑动时，摇杆连续回中而动作仍卡在跑步循环，或急停动作误入跑步循环时，会尝试恢复待机。

- 红盾下用超高压消耗五瓶，短时扩容至十瓶。装瓶后再用剑攻击积能，超解收招时按 X+A 接全解放。普通装瓶与全解放补瓶均按剑能量判定。低于 30 不补，30～45 加 3 瓶，46 以上加 5 瓶。装填数 UP 将两档提高到 5 和 10 瓶，仍受当前容量限制。
- 适用于 MHGU 1.4.0 和支持 Forge 的 Recomp。两个版本功能相同，只装一个。裁剪版需要 ARC 差分合并，完整版无需合并。退出游戏，将旧版整个目录移到 mods 外，将新包的 romfs 放入 mods/RiseChargeBlade/。仅启用一份，无需另装 PC 原 MOD。
- 装备盾斧，在道具箱选择崛起风格，按 A 设置替换技，在书页按 X 进入设置。移动斩按红蓝书分别设置。卸载前切回原版风格，退出后移走目录。
- Windows Recomp 0.23.4、Forge 2.0.0 单人 60 fps。裁剪版实测装填数 UP 与十瓶超解接全解放，完整版实测四向垫步。技能通过训练副本切换。跑步异常仅在 Windows 模拟复测。Android、联机、实体手柄及混装未验证。

## English

Axe steps in all four directions now respect Evasion, Evade Extender, Constitution, related compound skills and Dash Juice. A recovery check returns the hunter to idle if a sheathed run persists with neutral input or a stop enters a running loop.

- With a charged shield, spend five phials on the high-pressure finisher to raise capacity to ten temporarily. Build sword energy again after loading. Press X+A during SAED recovery for Full Release. Both regular loading and Full Release add zero below 30 energy, 3 at 30–45 and 5 at 46 or higher. Load Up increases the last two amounts to 5 and 10, capped at current capacity.
- Requires MHGU 1.4.0 and Forge-enabled Recomp. Choose one edition. ARC-Trimmed requires partial ARC merging. Full does not. Both have the same features. Close the game, move the old folder outside mods and place romfs in mods/RiseChargeBlade/. Enable one copy. The original PC mod is unnecessary.
- Equip a Charge Blade and select Rise Style at the Item Box. Press A for Switch Skills and X on a scroll for settings. Sliding Slash is independent per scroll. To uninstall, return to a stock style, quit and remove the folder.
- Windows Recomp 0.23.4, Forge 2.0.0, single player at 60 fps. Tested Load Up and ten-phial SAED into Full Release on ARC-Trimmed and four-way steps on Full. Skills were toggled in isolated training. Stuck running was simulated on Windows only. Android, multiplayer, physical controllers and mixed mods remain untested.

[操作手册 / Controls](说明.txt) · [构建 / Build](BUILD.md) · [License](LICENSE) · [Notice](NOTICE.md)

## 致谢 · Credits


感谢 MHGU Recomp、Forge 和构建工具维护者。原作素材属于 Capcom。源码实现与验证使用了 Codex。[构建工具](BUILD.md)

Thanks to the maintainers of MHGU Recomp, Forge and the build tools. Original game assets belong to Capcom. Codex assisted with implementation and verification. [Build tools](BUILD.md)
