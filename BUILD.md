# v2.0.8-Recomp

原生粒子构建需要本地 GU 特效索引。使用本地 atlas.sqlite、动作值工作簿及游戏转储运行 `python 06_tools/gu_effects/index.py`，生成 `05_reference/MHGU数据图鉴/原生特效素材库/effects.sqlite`。

Native effects require a local GU index. Run `python 06_tools/gu_effects/index.py` with your local atlas.sqlite, motion workbook and game dump to generate effects.sqlite.

在已配置的 MHGU 工作区运行以下命令。旧版 build.ps1 仅供历史参考。需要 Python 3.13、Arm GNU、自己的 MHGU 与曙光转储、Steam 安装及本地音画工具。将动作扩展的三份 MOTLIST 和两份 BNK 放在同一目录。仓库不分发这些输入。

Run in a configured MHGU workspace. The root build.ps1 is for older builds. Supply Python 3.13, Arm GNU, your own MHGU and Sunbreak dumps, Steam installation and local media tools. Place these five expansion inputs together. They are not distributed here.

- plw_chargeaxe_100.motlist.528
- wpg_chargeaxe_main_00_unique_001.motlist.528
- wpg_chargeaxe_sub_00_unique_001.motlist.528
- pl_com.bnk.2.x64
- pl_wp_c_axe_com.bnk.2.x64

```powershell
python -B 01_plugins/rise_charge_blade/build.py --full --expansion "$env:CB_EXPANSION" --local-source-feedback --recorded-audio-steam "$env:RISE_STEAM" --output "$run/build"
```

另需设置 CB_EX60 指向本地 wpEX09_00.motlist.992，并在 04_assets/hud_patch 下提供以下 HUD 素材。使用本地原版转储和 arcBarber 裁剪 build/romfs 中的原版 ARC，保留私有 ARC 和插件到 ship/romfs。实测后用 package_expansion.py 传入任务目录打包。完整版使用合并还原后的 ARC。

Set CB_EX60 to your local wpEX09_00.motlist.992 and provide the HUD inputs below in 04_assets/hud_patch. Trim stock ARCs from build/romfs against your dump with arcBarber. Keep private ARCs and the plugin in ship/romfs. Playtest and pass the run directory to package_expansion.py. Use merged ARCs for Full.

- charge_auto_alpha.bin
- charge_select_alpha.bin
- charge_over.rgba
- charge_bottles.rgba
- charge_equipment.rgba
