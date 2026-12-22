# 崛起风格盾斧 / Rise-Style Charge Blade v1.6.9-Recomp

[裁剪版 / ARC-Trimmed](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/download/v1.6.9-Recomp/Rise-Style-Charge-Blade_v1.6.9-Recomp-ARC-Trimmed.zip) · [完整版 / Full](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/download/v1.6.9-Recomp/Rise-Style-Charge-Blade_v1.6.9-Recomp-Full.zip) · [Release](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/tag/v1.6.9-Recomp)

## 中文

本版加强了解放动作的抗打断能力，修正了关闭移动斩后仍可能滑斩的问题。剑斧使用 GU 原生粒子，红盾、红剑和变形喷气有独立效果，二解和全解放的残留时间缩短。

超高压在第 49、69、89、109、129 帧依次扣瓶。第 108 帧松手只扣三瓶，第五瓶扣除时松手仍有满蓄力提示。红盾到期不再触发红剑。回能期间剑击额外回复实际增量的 10%。其他 MOD 占用盾斧能量写入入口时，这项额外加成会停用。

- 红盾下用超高压消耗五瓶，短时扩容至十瓶。装瓶后再用剑攻击积能，超解收招时按 X+A 接全解放。剑能量不足 30 不补瓶，30～45 加三瓶，达到 46 补至上限。
- 适用于 MHGU 1.4.0 和支持 Forge 的 Recomp。两个版本功能相同，只装一个。裁剪版需要 ARC 差分合并，完整版无需合并。退出游戏，将旧版整个目录移到 mods 外，将新包的 romfs 放入 mods/RiseChargeBlade/。仅启用一份，无需另装 PC 原 MOD。
- 装备盾斧，在道具箱选择崛起风格，按 A 设置替换技，在书页按 X 进入设置。移动斩按红蓝书分别设置。卸载前切回原版风格，退出后移走目录。
- Windows Recomp 单人实测裁剪版开锯、超高压扣瓶边界和满蓄力提示。诊断版通过正常连招完成十瓶超解接全解放。完整版实测加载、超高压和十瓶装填。未验证 Android、联机、实体手柄及混装。

## English

Discharges resist more interruptions. The Sliding Slash setting now also covers queued inputs. Native GU particles highlight the shield, sword and transformation vents. ED II and Full Release effects clear sooner.

The high-pressure finisher spends phials at frames 49, 69, 89, 109 and 129. Releasing at 108 spends three. Releasing on the fifth debit retains the cue. An expired shield cannot activate Red Sword. During recovery, sword hits grant 10% extra energy based on actual gains. This bonus disables itself if another mod owns the gauge slot.

- With a charged shield, spend five phials on the high-pressure finisher to raise capacity to ten temporarily. Build sword energy again after loading. Press X+A during SAED recovery for Full Release. Energy below 30 loads nothing, 30–45 adds three, and 46 or more fills to capacity.
- Requires MHGU 1.4.0 and Forge-enabled Recomp. Choose one edition. ARC-Trimmed requires partial ARC merging. Full does not. Both have the same features. Close the game, move the old folder outside mods and place romfs in mods/RiseChargeBlade/. Enable one copy. The original PC mod is unnecessary.
- Equip a Charge Blade and select Rise Style at the Item Box. Press A for Switch Skills and X on a scroll for settings. Sliding Slash is independent per scroll. To uninstall, return to a stock style, quit and remove the folder.
- Windows Recomp single-player checks covered spinning axe, phial timing and the full-charge cue on ARC-Trimmed. A diagnostic build completed a ten-phial SAED into Full Release from normal attacks. Full was tested for loading, the high-pressure finisher and ten-phial reloads. Android, multiplayer, physical controllers and mixed mod setups remain untested.

[操作手册 / Controls](说明.txt) · [构建 / Build](BUILD.md) · [License](LICENSE) · [Notice](NOTICE.md)

## 致谢 · Credits


感谢 MHGU Recomp、Forge 和构建工具维护者。原作素材属于 Capcom。源码实现与验证使用了 Codex。[构建工具](BUILD.md)

Thanks to the maintainers of MHGU Recomp, Forge and the build tools. Original game assets belong to Capcom. Codex assisted with implementation and verification. [Build tools](BUILD.md)
