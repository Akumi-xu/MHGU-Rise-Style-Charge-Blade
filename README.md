# 崛起风格盾斧 / Rise-Style Charge Blade v1.8.0-Recomp

[裁剪版 / ARC-Trimmed](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/download/v1.8.0-Recomp/Rise-Style-Charge-Blade_v1.8.0-Recomp-ARC-Trimmed.zip) · [完整版 / Full](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/download/v1.8.0-Recomp/Rise-Style-Charge-Blade_v1.8.0-Recomp-Full.zip) · [发布页 / Release](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/tag/v1.8.0-Recomp)

[操作速查 / Quick guide](说明.txt) · [详细招式 / Move list](01_plugins/rise_charge_blade/动作扩展说明.txt) · [构建 / Build](BUILD.md)

## 1.8 新功能与操作

**同版本修复**　普通增幅支持错开按键。先按的键要保持到三键按齐。已安装旧版 1.8.0 的玩家请重新下载。

**R+A 只装瓶，长按也不会启动增幅。** 以下按默认键位说明，分离操作请将 R 换成 ZR。

- **增幅**　剑、斧在 5 帧内按齐 **R+A+B**（60 FPS 下约 83 毫秒），获得 30 点剑能量和 30 秒增幅。剑模式推方向可跳跃装瓶，摇杆回中原地发动。斧模式发动防御装瓶。
- **菠萝瓶**　已有瓶时再次装填，超出空位的部分会强化已有瓶。金冠瓶优先消耗，瓶爆伤害 ×1.6，每瓶可提供 40 秒红盾，普通瓶为 25 秒。新 HUD 显示剑、盾、斧强化和自动回能。
- **装瓶派生**　剑模式装瓶后按 **X+A** 默认直出大解或超解。道具箱替换技界面按 **X**，可按红蓝书分别改为先盾突，再按一次 **X+A** 解放。
- **超高压属性斩**　选高压属性斩，红盾下装瓶后按住 **X**，再点 **A**，增幅中省去点 A。随提示音凝聚光刃，松 X 出斩。消耗五瓶可获得 30 点剑能量、60 秒增幅和十瓶上限。
- **超解与全解放**　剑能量至少为黄色时，地面超解起手长按 **X+A** 快速装瓶。超解收招再按 **X+A** 接全解放。增幅中有红盾，成功 GP 后点按 **X+A** 出超解，长按约 0.2 秒直出全解放。

改善了停步重推、冲刺转向、急翔和受身落地衔接，补齐停步脚步声。游戏内可查 **猎人笔记 → 武器操作指南 → 盾斧 → 崛起风格**。

**安装**　MHGU 1.4.0 + Forge Recomp。支持 ARC 差分合并选裁剪版，否则选完整版，只装一个。退出游戏，移走旧版，解压到 `mods/RiseChargeBlade/romfs/nativeNX` 对应层级。装备盾斧，在道具箱选崛起风格，按 A 配置替换技。卸载前先换回原版风格，退出游戏后移走 MOD。

**验证**　Windows Recomp 60 FPS 测试了两版的主要动作与输入。安卓和联机未测试。

## What's new in 1.8

**1.8.0 hotfix** — Boost now accepts staggered inputs. Keep each button held until all three are down. Download again if you installed the earlier 1.8.0 build.

**R+A loads phials. Holding it no longer activates Boost.** Replace R with ZR for split controls.

- **Boost** — Press **R+A+B** within 5 frames (about 83 ms at 60 FPS) in either mode for 30 sword energy and 30 seconds of Boost. In Sword mode, tilt the stick for a leaping reload or stay neutral to reload in place. Axe mode uses a guarded reload.
- **Enhanced phials** — Reload again to upgrade existing phials with any overflow. Gold crowns are spent first. Each gives 1.6× burst damage and 40 seconds of shield charge instead of 25. The new HUD shows sword, shield and axe buffs plus energy regeneration.
- **Reload follow-up** — Press **X+A** after a Sword reload for AED or SAED. Press **X** in Switch Skills to select Shield Thrust first on either scroll, then press **X+A** again to discharge.
- **High Pressure Slash** — Equip Condensed Element Slash. With a charged shield, hold **X** after loading and tap **A** unless Boost is active. The blade grows with each cue. Release X to strike. Spending five phials grants 30 sword energy, Boost and a ten-phial cap for 60 seconds.
- **Full Release** — With yellow or higher energy, hold **X+A** as a grounded SAED starts to quick-load. Press **X+A** again during recovery for Full Release. After a successful guard point with Boost and a charged shield, tap **X+A** for SAED or hold for about 0.2 seconds to go straight to Full Release.

Improved sprint turns, restarting movement and Wiredash/Wirefall landings. Restored missing stop footsteps. See **Hunter’s Notes → Weapon Controls → Charge Blade → Rise Style**.

**Install** — MHGU 1.4.0 + Forge Recomp. Choose ARC-Trimmed if your build supports partial ARC merging, otherwise use Full. Install only one. Exit, remove the old version and extract so the path is `mods/RiseChargeBlade/romfs/nativeNX`. Equip Charge Blade, select Rise Style at the Item Box and press A for Switch Skills. To uninstall, switch to a stock style, exit and remove the mod.

**Testing** — Key moves and inputs tested across both editions on Windows Recomp at 60 FPS. Android and multiplayer untested.
