"""Recomp constants and base text for the runtime guide."""
from pathlib import Path

ROOT = Path(__file__).resolve().parents[2]
WEAPON = Path('romfs/nativeNX/arc/weapon/w14/g00.arc')
PRIVATE = Path('romfs/nativeNX/arc/forge')

OUT = ROOT / "02_build/成品MOD/凌光盾斧"
VERSION = "4.1"
LANGUAGES = ("chS", "chT", "eng", "fre", "ger", "ita", "spa")
BANKS = ("attached_phial_audio", "audio", "contact_audio", "expansion_audio", "field_audio", "ground_audio",
         "guard_audio", "line", "phial_audio", "recorded_audio", "scroll_audio", "wire")


def quick_guide(full=False):
    edition = "完整版" if full else "裁剪版"
    label = "Full" if full else "ARC-Trimmed"
    zh = "无需运行时合并 ARC。" if full else "需要支持 ARC 差分合并。"
    en = "No runtime ARC merging required." if full else "Requires partial ARC merging."
    return f"""凌光盾斧 v{VERSION}-Recomp · {edition}

安装
MHGU 1.4.0 + Forge Recomp。{zh}两个版本只装一个。
1. 退出游戏，将旧版盾斧目录移出 mods。
2. 放入 romfs，确认路径为 mods/RiseChargeBlade/romfs/nativeNX。
3. 装备盾斧，在道具箱「更改风格・狩技」选凌光风格。
   按 A 配置替换技，按 X 进入设置。移动斩和装瓶后派生可分书设置。
图解　猎人笔记 → 武器操作指南 → 盾斧 → 凌光风格，按 L／R 翻页。

按键速查　防御、变形、普通装瓶用武器键，增幅用另一个右肩键
单 R　武器键 R，增幅 ZR+X+A。若在游戏设置中互换 R 和 ZR，两者对调。
分离　武器键 ZR，增幅 R+X+A。收刀时按 R 冲刺，拔刀时单按 R 收刀，松手或等满 5 帧生效。
衔接　起跑按 X，拔剑前松杆可原地拔剑，反推则转身突进。移动拔剑或突进时按 X+A 接盾突。后移斩中途可改推左右。
剑前滚　第 36 帧已推杆时先踩步或转身。踩步第 20 帧可斩返或连滚。转身第 20 帧可装瓶，第 30 帧可连滚，第 36 帧可斩返或变斧。
斧前滚　正前方 + X 突进斧斩。松杆、侧推、斜推或反推 + X 上捞，起招时仍推杆可转向。
斧追击　变斧、持斧疾替、先驱或落地后，向前 + X 突进，松杆、侧推或反推 + X 上捞。转向幅度随前一招而变。
连按　疾替、先驱或落地后，想出 X+A 可先点一键再立即点另一键。剑接突进斩，斧接大解或超解。
　　　部分斧落地动作优先判定向前 + X，想解放时请松杆。
转向　接盾突、蓄力二连、变形或装瓶派生时，出招前推杆可修正方向，提前松杆保持朝向。二解早按 X 上捞，晚按 X 下砸。
回防　举盾前推杆调整朝向。剑模式疾替或前滚转身接装瓶时也能修正方向。
受击后　持剑时可先按住武器键，硬直快结束时再按住 X 变斧、A 装瓶或 B 回避。保持到举盾，推杆可改方向。
落地　持武落下后推杆按 B，转向前滚。跳斩落地后可侧滚或后滚。提前按 B 后仍可改方向。回避时耐力不足，恢复后需再按 B。
收招　常用剑斧攻击及松盾的最后 5 帧可重新点按攻击。完全充能反击、随机应变之架势或变形前进快结束时，重新点按攻击可接当前形态的起手。
收刀　翻滚后向前推杆接跑，按住冲刺接疾跑。反推可掉头，掉头中可拔刀。落地按滞空时间分轻、中、重三档。
弹刀　剑弹刀后按 X 或 A 再突进，按武器键+A 装瓶，B 回避。斧弹刀后尽早按 X 或 A 接下砸，等到后段可按 B 回避。
　　　剑弹刀后同时按 B 和攻击或装瓶，耐力够时优先回避，不足时仍能攻击或装瓶。
蓄力　剑模式长按 A，剑身闪光时松开使出二连斩。剑能量变黄或红后装瓶。
虫技转向　剑斩、斧斩或防御反震后，推杆按 ZL+A，架势可转身，完全充能反击通常最多转 60°。
完全充能反击　成功时装满瓶，已满瓶则增加 30 点剑能量（上限 100）。可接剑增幅。
　　　　X 快速强化，按住武器键+X 跳过装瓶蓄力。A 开锯，武器键+A 砸击，B 回避。
随机应变　A 二解，方向+A 一解，X 斩返，方向+X 突进斩。轻挡后回剑前可接斧增幅。
　　　　　按键时推杆选招，接招时可改方向。一解最多转 45°，突进斩可转身。提前松杆则按原朝向出招。
虫技反击　完全充能反击成功或架势轻挡后回剑前，松开 ZL，重新按 X+A，可保持武器键。
　　　　无红盾大解，红盾直出超解，红盾增幅直出全解放。两键可分开点按，间隔约 90 毫秒内。
　　　　增幅三键优先。发动虫技时按住的 A 不算新输入。空架无反击，中退和大退按普通防御派生。
装瓶　武器键+A 普通装瓶。拔刀站立、移动或地面攻击连段中，5 帧内按齐增幅三键，顺序不限。
剑增幅　摇杆回中原地启动，推方向跳跃。保留 X 蓄力、A 用瓶开盾、X+A 盾突。
　　　　装瓶后可按武器键+X 变斧、按武器键回防或按 B 回避。
斧增幅　保持斧形态，第 45 帧装瓶，两段斧刃从第 80、114 帧开始，整招 242 帧。
　　　　松开肩键，第 50～63 帧留 X 按书蓄力、A 用瓶开盾、X+A 提前解放（红盾超解，无红盾大解）。
　　　　跳过提前派生，从第 99 帧预输入。武器键第 133 帧变剑，X+A 第 134 帧红盾全解放、无红盾大解。
　　　　第 140 帧起 X 上捞，前+X 突进，后、左、右+X 移动下砸，A 一解。方向+A 遵循当前书的移动斩开关。
　　　　B 第 98 帧起预输入，第 140 帧起回避。第 189 帧起可走动，原地收招仍持斧。
普通装瓶　剑模式普通装瓶时按住 X+A 到派生时机可直接大解或超解。选「盾突」或提前松手时，再按一次 X+A。
菠萝瓶　装瓶溢出时瓶口亮起金冠。优先消耗，常规瓶爆威力 1.6 倍，全解放按独立强化数值，开盾每瓶 40 秒（普通瓶 25 秒）。
增幅　启动加 30 点剑能量，超解装填和全解准备提速 30 秒。金色双箭头最后 5 秒闪烁。
跳跃装瓶　起跳后可推摇杆修正方向，松杆定向。能扛小硬直，仍会受伤。
强化　装瓶后按住 X，蓄好松开，按当前书强化剑或开电锯。
变形　剑转斧按武器键+X，斧转剑按武器键。
红盾　有瓶时在斧模式按 X+A，大解起手按武器键。
快开盾　盾突后按住武器键，重新举盾后 0.5 秒内按 X+A，消耗现有瓶开红盾。
防御成功　小退、中退、大退和精准防御后均可按增幅三键，原来的防御键可继续按住。
　　　　松开防御按 A 接强化二连斩，武器键+A 装瓶。大退时 X 上捞，后段 B 回避。
　　　　普通防御按 X+A 接大解或超解。红盾精准防御或一般 GP 后 X+A 直出超解，增幅中直出全解放。
精准防御　举盾前 16 帧挡住后，按住武器键+X 直接蓄力。回防后半秒内仍可蓄力或按 X+A 反击。
虫技　拔刀时 ZL+X 或 ZL+A。疾替 ZL+X+A，受身 ZL+B。
击斧跳跃　先松开起跳用的 A，再按 X 跳斩、A 大解或武器键变剑。红盾下 X+A 要在组合窗口内重叠才出超解，分开短点出大解。
空中冲刺　红盾下 X+A 直出超解。先 X 后 A 或先 A 后 X，约 90 毫秒内分开短点也可以。

进阶连招
追解　　大解后或普通斧防御装瓶 GP 成功后，点按 A 直接追解，持续按住同一次 A 延迟，松开挥砍。
　　　　延迟追解第 7 帧起可预输入 B，第 21～130 帧可垫步。提前松手在第 21 帧出招，一直按住到第 130 帧自动出招。
　　　　电锯已开启时，松 A 出招后可再按住 A 让电锯持续命中。
超高压　选高压属性斩，装瓶后按住 X。增幅中自动蓄力，平时再点 A。松 X 出斩。
　　　　红盾下每响一声，光刃延长一段。出斩消耗五瓶时加 30 点剑能量，增幅和十瓶上限持续 60 秒。
红盾　　大解或追解后按 X+A，平时接超解，增幅中直接全解放。
全解放　红盾转斧按 X+A 出超解，收招再按一次 X+A 接全解放。
　　　　砸地前推前方或正侧方向进入移动全解放，回中或后推留在原地。
斧增幅反击　前 50 帧 GP 成功开锯反击，早于装瓶点挡中会补装一次。反击中 X+A 第 105 帧、A 第 143 帧起预输入。
　　　　第 160 帧起，红盾 X+A 直出全解放，无红盾 X+A 或单按 A 进追解准备，出斩才扣瓶。
　　　　准备中松 A 最早第 21 帧出招，按住至第 130 帧自动出招。B 第 7 帧起预输入，第 36 帧起可垫步取消。
　　　　方向+X 第 177 帧起接移动斩，X 第 183 帧起上捞，A 第 213 帧起接一解。
装瓶时机　地面超解点按只在零瓶时装填，长按约 0.2 秒装填或强化。
　　　　全解放未满瓶时自动补瓶。两招都需要黄色或红色剑能量才能装填。

卸载　先换回原版风格，退出游戏后移走 MOD 目录。

────────────────────────────

Radiant Ascension Charge Blade v{VERSION}-Recomp · {label}

Install
MHGU 1.4.0 + Forge Recomp. {en} Install one edition only.
1. Quit and move the old Charge Blade folder outside mods.
2. Copy romfs into mods/RiseChargeBlade/ so it contains romfs/nativeNX.
3. Equip a Charge Blade and choose Radiant Ascension at the Item Box.
   A opens Switch Skills. X opens settings. Set Sliding Slash and After Reload per scroll.
Guide   Hunter's Notes → Weapon Controls → Charge Blade → Radiant Ascension. Use L/R.

Controls · Use Weapon to guard, morph or load. Use the other right shoulder button for Boost.
Shared R   Weapon = R, Boost = ZR+X+A. Swapping R and ZR in GU reverses these assignments.
Split      Weapon = ZR, Boost = R+X+A. R dashes while sheathed. When drawn,\n           R alone sheathes on release or after five frames, whichever comes first.
Sword      X+A during a moving draw or Forward Slash queues Shield Thrust. Steer left or right
           during a backward Sliding Slash. Tap X as you start running. Release the stick to draw
           in place or push back before the draw to turn into the advancing slash.
Sword roll Hold a direction on frame 36 to step out or pivot. Step into X or B at frame 20.
           During the pivot, load at 20, roll at 30, or slash or morph at 36.
Axe roll   Forward + X selects Dash Slam. Other directions or neutral + X select Rising Slash.
           Keep holding a direction when Rising Slash starts to turn in place.
Axe links  After morphing to axe, a swap, Swap Evade or landing, forward + X advances.
           Neutral, side or back + X gives Rising Slash. Turn limits depend on the previous move.
Combos     After a swap, Swap Evade or landing, tap X and A in quick succession for X+A.
           Sword uses Forward Slash. Axe uses an Amped or Super Amped Element Discharge.
           Some axe landings prioritize forward + X. Center the stick for a discharge.
Aim        Steer at the transition into Shield Thrust, Charged Double Slash, a morph or a follow-up after loading.
           During ED II, tap X earlier for Rising Slash or later for Overhead Slash.
Guard      Aim as you raise the shield. You can also aim a reload after a sword swap or roll pivot.
After a hit   In sword mode, hold Weapon early. As hitstun ends, hold X to morph, A to load or B to evade.
              Keep both held until the shield rises. Aim with the stick.
Landing    Drop off a ledge with your weapon drawn and press B to roll forward toward the stick.
           A jumping strike allows side and back rolls. You can change direction before the roll.
           If stamina is too low when the roll opens, press B again after it recovers.
Recovery   Tap attack in the last five frames of common sword and axe attacks or guard release.
           Tap attack near the end of Counter Peak Performance, Ready Stance or Morphing
           Advance to start an attack in the resulting weapon mode.
Sheathed   Keep moving after a roll to run. Hold dash to sprint. Push back to pivot and draw.
           Light, medium and heavy landings depend on time in the air.
Deflect    After a sword bounce, X or A advances, Weapon+A loads and B evades.
           After an axe bounce, press X or A early for a downward strike or B later to roll.
           If B competes with a sword attack or reload, the roll takes priority only with enough stamina.
Sword      Hold A, release at the flash for a double slash. Load at yellow or red.
Silkbinds  After a slash or guard reaction, tilt and press ZL+A. Ready Stance can turn around.
           Counter Peak Performance usually turns up to 60° from these moves.
Counter Peak Performance fills missing phials or grants 30 sword energy at full stock (max 100).
           Sword Boost is available after success. X gives the quick buff. Hold Weapon+X
           to charge without loading. A starts the saw, Weapon+A smashes and B evades.
Ready Stance  A for ED II, tilt+A for ED I, X to return, tilt+X to rush.
           Tilt on press to select the move, then aim at entry. ED I turns up to 45°.
           Forward Slash can turn around. Center the stick before entry to keep facing forward.
           After a light block, Axe Boost is available before returning to Sword.
Both counters  Release ZL after Counter Peak or a light stance block. Press X+A again
           before the stance returns to Sword. Weapon may stay held. AED with no shield
           charge, instant SAED with shield charge, direct Full Release with both buffs.
           Two taps within about 90 ms count. Boost takes priority. A held from activation
           does not count. No counter on a miss. Larger knockbacks use regular guard routes.
Load       Weapon+A loads normally. Press all three Boost keys within five frames
           in any order while drawn, including during grounded attack combos.
Sword Boost  Stay neutral or tilt to leap. Hold X to charge, A for shield charge,
             X+A for Shield Thrust. Weapon+X morphs to Axe, Weapon guards, B evades.
Axe Boost  Load at frame 45, swing at frames 80 and 114, and finish in Axe mode at frame 242.
           Release the shoulder. Hold X to charge the selected scroll skill, A to charge the shield,
           or X+A for an early SAED with a charged shield or AED otherwise (frames 50–63).
           Skip the early action and buffer from frame 99. Weapon morphs to Sword at frame 133.
           At frame 134, X+A gives Full Release with a charged shield or AED otherwise.
           From frame 140, use X for Rising Slash, forward+X to advance, or sideways/back+X
           for a moving overhead slash. A gives ED I. Direction+A follows the active scroll setting.
           Buffer B from frame 98 to roll from frame 140. Walk from frame 189.
Normal load  Hold X+A through a normal sword reload for AED or SAED.
           If you release early or select Shield Thrust, press X+A again.
Phials     Overflow upgrades phials. Gold crowns are spent first. Normal bursts deal
           1.6x damage. Full Release has its own charged values. Each crown
           grants 40s of shield charge instead of 25s.
Boost      Both entries give 30 energy and 30s of faster loading and Full Release.
           Gold chevrons flash during the last five seconds.
Leap       Steer early in the jump. Release the stick to hold your heading.
           Resists light flinches but still takes damage.
Charge     After loading, hold X and release for sword or spinning axe charge.
Morph      Weapon+X to axe. Weapon to sword.
Shield     With phials, press X+A in axe mode, then Weapon during AED startup.
Quick      After Shield Thrust, hold Weapon. Press X+A within 0.5s of guarding
           again to spend your phials on shield charge.
Block      Use the Boost chord after any knockback or perfect guard. You can keep Weapon held.
           Release Weapon and press A for a stronger double slash. Weapon+A loads.
           On heavy knockback, X gives Rising Slash and B evades late.
           X+A gives AED or SAED. A perfect guard or regular GP with a charged shield
           skips directly to SAED or, during Boost, Full Release.
Perfect    Block in the first 16 frames. Hold Weapon+X to charge without loading.
           For 0.5s after guarding again you can still charge or press X+A to counter.
Silkbind   ZL+X or ZL+A when drawn. Swap with ZL+X+A. Wirefall with ZL+B.
Axe Hopper Release A after takeoff. X slashes, A gives AED and Weapon morphs to sword.
           With a charged shield, overlap X and A within the input window for SAED. Separate quick taps give AED.
Air Dash   With a charged shield, X+A or two taps within about 90 ms in either order give SAED.

Combos
Follow-up AED   After AED or a regular Axe guard-load GP, tap A to swing immediately.
                Keep that A held to delay, then release to swing. Buffer B from
                frame 7 to sidestep during frames 21–130. An early release
                waits until frame 21. The swing starts automatically at frame 130.
                With spinning axe active, hold A again for extra saw hits.
High pressure   Equip Condensed Element Slash. With charged shield and phials,
                load → hold X → tap A (skip in Boost) → release X.
                The blade grows with each phial cue. Spending five phials
                gives 30 energy, Boost and ten-phial capacity for 60 seconds.
Charged shield  After AED or follow-up AED, press X+A for SAED or, while
                boosted, go straight into Full Release.
Full Release    With a charged shield, press X+A in Axe mode for SAED.
                Press X+A again during recovery for Full Release.
                Hold forward or sideways before the slam to advance. Neutral or back stays in place.
                On a boosted guard point with a charged shield, press X+A for immediate Full Release.
Axe Boost GP    Guard through frame 50 to activate spinning axe. An early GP loads once on success.
                Buffer X+A from frame 105 or A from frame 143. From frame 160, a charged shield
                gives Full Release on X+A. Without a charged shield X+A prepares a follow-up AED.
                A alone also prepares it. Release from frame 21 or hold until frame 130.
                Buffer B from frame 7 to step from frame 36. Only the swing spends a phial.
                Direction+X moves from frame 177. X gives Rising Slash from frame 183 and
                A gives ED I from frame 213.
Reload timing   Ground SAED loads on tap only when empty. Hold X+A for 0.2s
                to load or upgrade. Full Release loads if below capacity.
                Both require yellow or red sword energy to load.

Uninstall   Select a stock style, quit and remove the mod folder.
"""
