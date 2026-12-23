# 凌光盾斧 / Radiant Ascension Charge Blade v2.0.0-Recomp

[裁剪版 / ARC-Trimmed](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/download/v2.0.0-Recomp/Radiant-Ascension-Charge-Blade_v2.0.0-Recomp-ARC-Trimmed.zip) · [完整版 / Full](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/download/v2.0.0-Recomp/Radiant-Ascension-Charge-Blade_v2.0.0-Recomp-Full.zip) · [发布页 / Release](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/tag/v2.0.0-Recomp)

[操作速查 / Quick guide](说明.txt) · [详细招式 / Move list](01_plugins/rise_charge_blade/动作扩展说明.txt) · [构建 / Build](BUILD.md)

## 凌光盾斧

本版沿用原有配置。以下前三项为相对 v1.9.0 的改动。

- **增幅**　剑、斧模式在 5 帧内按齐 R+X+A。R+A 只装瓶。分离操作用 ZR 代替 R。
- **完全充能反击**　反击成功时，未满瓶就装满，已满瓶则增加 30 点剑能量，上限 100。
- **镜头**　按凌越数据调整全解放、超解、大解、追解和增幅的取景与视场角，补入分招式震动、滚转和俯仰补偿。极限仰视时限制镜头下沉。随机震动使用独立序列，未匹配到本作动作的特殊镜头未启用。
- **追解**　大解后按 A，追解起手时按住 R 可延迟挥砍，松开出招。
- **超解和全解放**　剑能量达到黄色时，地面超解点按 X+A 仅空瓶自动装填，长按约 0.2 秒可装填或强化。收招再按 X+A 接全解放，缺瓶且能量足够时自动补瓶。
- **增幅红盾 GP**　成功格挡后点按 X+A 出超解，长按约 0.2 秒直出全解放。

**安装**　适用 MHGU 1.4.0 + Forge Recomp。支持 ARC 差分合并选裁剪版，否则选完整版。只装一个。退出游戏，将旧版移出 mods，把 romfs 放到 `mods/RiseChargeBlade/`。装备盾斧，在道具箱选择「凌光风格」。猎人笔记中可查看操作指南。

**验证**　Windows Recomp 0.24.0、60 FPS 隔离测试覆盖增幅改键、满瓶与缺瓶反击及主要镜头。v2.0.0 沿用已测的 v1.9.5 插件代码和 v1.9.0 资源，仅更新版本标识和说明。最终双包未单独启动，安卓、联机和实体手柄未测。

## Radiant Ascension Charge Blade

Existing settings carry over. The first three items below describe changes since v1.9.0.

- **Boost** — Press R+X+A within five frames in either mode. R+A only loads phials. Use ZR for split controls.
- **Counter Peak Performance** — A successful counter fills missing phials. If already full, it grants 30 sword energy, capped at 100.
- **Camera** — Full Release, SAED, AED, follow-ups and Boost use framing and field of view adapted from Ascendance. Moves have individual shake and roll cues with pitch compensation and a floor limit at extreme upward angles. Shake uses its own random sequence. Special cameras without a matching move remain inactive.
- **Follow-up AED** — Press A after AED. Hold R as the follow-up starts and release to swing.
- **SAED and Full Release** — With yellow or red energy, tap X+A for a grounded SAED to auto-load only when empty. Hold for about 0.2 seconds to load or upgrade phials. Press X+A again during recovery for Full Release. It refills missing phials if enough energy remains.
- **Boosted guard point with a charged shield** — Tap X+A for SAED or hold for about 0.2 seconds for immediate Full Release.

**Install** — Requires MHGU 1.4.0 and Forge Recomp. Choose ARC-Trimmed if partial ARC merging is supported, otherwise choose Full. Install only one. Exit the game, move the old version out of mods and place romfs in `mods/RiseChargeBlade/`. Equip a Charge Blade and select Radiant Ascension at the Item Box. See Hunter’s Notes for controls.

**Testing** — Isolated tests on Windows Recomp 0.24.0 at 60 FPS covered Boost inputs, counters with full and partial stock, and key camera sequences. This release retains the tested v1.9.5 plugin code and v1.9.0 assets, changing only version labels and documentation. The two final packages were not launched separately. Android, multiplayer and physical controllers remain untested.
