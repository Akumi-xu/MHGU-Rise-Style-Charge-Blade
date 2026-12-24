# 凌光盾斧 / Radiant Ascension Charge Blade v2.0.8-Recomp

[裁剪版 / ARC-Trimmed](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/download/v2.0.8-Recomp/Radiant-Ascension-Charge-Blade_v2.0.8-Recomp-ARC-Trimmed.zip) · [完整版 / Full](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/download/v2.0.8-Recomp/Radiant-Ascension-Charge-Blade_v2.0.8-Recomp-Full.zip) · [发布页 / Release](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/tag/v2.0.8-Recomp)

[操作速查 / Quick guide](说明.txt) · [详细招式 / Move list](01_plugins/rise_charge_blade/动作扩展说明.txt) · [构建 / Build](BUILD.md)

## 凌光盾斧

超高压属性斩正常释放和提前松手时，剑盾保持待机尺寸。全解放加入金色冲击环和火星。地面普通榴弹瓶超解带起风压，近、中、远三排分别落下一、二、三道雷柱。末排出现后，雷柱由近到远依次用 10 步收束。

- **增幅**　剑、斧模式在 5 帧内按齐 R+X+A。R+A 只装瓶。分离操作用 ZR 代替 R。
- **完全充能反击**　反击成功时，未满瓶就装满，已满瓶则增加 30 点剑能量，上限 100。
- **镜头**　按凌越数据调整全解放、超解、大解、追解和增幅的取景与视场角，补入分招式震动、滚转和俯仰补偿。极限仰视时限制镜头下沉。随机震动使用独立序列，未匹配到本作动作的特殊镜头未启用。
- **追解**　大解后按 A，追解起手时按住 R 可延迟挥砍，松开出招。
- **超解和全解放**　剑能量达到黄色时，地面超解点按 X+A 仅空瓶自动装填，长按约 0.2 秒可装填或强化。收招再按 X+A 接全解放，缺瓶且能量足够时自动补瓶。
- **增幅红盾 GP**　成功格挡后点按 X+A 出超解，长按约 0.2 秒直出全解放。

**安装**　适用 MHGU 1.4.0 + Forge Recomp。支持 ARC 差分合并选裁剪版，否则选完整版。只装一个。退出游戏，将旧版移出 mods，把 romfs 放到 `mods/RiseChargeBlade/`。装备盾斧，在道具箱选择「凌光风格」。猎人笔记中可查看操作指南。 在替换技书按 X 调整设置。卸载时退出游戏并移出该目录。

**验证**　Windows Recomp 0.24.0、Forge 2.0.0 裁剪版隔离测试在 60 FPS 下验证了五瓶和十瓶落雷。尺寸修复和全解特效已分项测试。最终双包未单独启动，Relink、安卓、联机及实体手柄未复测。

## Radiant Ascension Charge Blade

The sword and shield keep their idle size on normal and early releases of Condensed Element Slash. Full Release gains golden rings and sparks. Grounded impact-phial SAED adds wind and three rows of lightning, with one, two and three bolts respectively. Once the last row strikes, each row fades over ten steps, nearest first.

- **Boost** — Press R+X+A within five frames in either mode. R+A only loads phials. Use ZR for split controls.
- **Counter Peak Performance** — A successful counter fills missing phials. If already full, it grants 30 sword energy, capped at 100.
- **Camera** — Full Release, SAED, AED, follow-ups and Boost use framing and field of view adapted from Ascendance. Moves have individual shake and roll cues with pitch compensation and a floor limit at extreme upward angles. Shake uses its own random sequence. Special cameras without a matching move remain inactive.
- **Follow-up AED** — Press A after AED. Hold R as the follow-up starts and release to swing.
- **SAED and Full Release** — With yellow or red energy, tap X+A for a grounded SAED to auto-load only when empty. Hold for about 0.2 seconds to load or upgrade phials. Press X+A again during recovery for Full Release. It refills missing phials if enough energy remains.
- **Boosted guard point with a charged shield** — Tap X+A for SAED or hold for about 0.2 seconds for immediate Full Release.

**Install** — Requires MHGU 1.4.0 and Forge Recomp. Choose ARC-Trimmed if partial ARC merging is supported, otherwise choose Full. Install only one. Exit the game, move the old version out of mods and place romfs in `mods/RiseChargeBlade/`. Equip a Charge Blade and select Radiant Ascension at the Item Box. See Hunter’s Notes for controls. Press X in the Switch Skill book for settings. To uninstall, exit and remove the mod folder.

**Testing** — Isolated ARC-Trimmed tests on Windows Recomp 0.24.0 with Forge 2.0.0 at 60 FPS covered five- and ten-phial lightning. Size and Full Release effects were tested separately. Neither final archive was launched separately. Relink, Android, multiplayer and physical controllers were not retested.
