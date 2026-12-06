# 崛起风格盾斧 · Rise-Style Charge Blade

**v0.11-Recomp** · MHGU 1.4.0 · Windows Recomp 0.21.2 · Forge 2.0.0

[中文](#中文) · [English](#english)

## 中文

**[下载安装包](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/download/v0.11-Recomp/%E5%B4%9B%E8%B5%B7%E9%A3%8E%E6%A0%BC%E7%9B%BE%E6%96%A7_v0.11-Recomp.zip)** · Windows Recomp 0.21.2 / Forge 2.0.0

为 MHGU 盾斧加入可在装备箱切换的崛起风格，含红蓝书、替换技、铁虫丝技、疾翔、壁跑、翔虫受身和手柄震动。

- **道具**　盾斧单装使用 GU 原生道具栏和用药动作。想边走或边跑边用药，可同时启用独立 MOD。[崛起移动用药](https://github.com/Akumi-xu/MHGU-Rise-Mobile-Medicine)
- **下载与构建**　源码使用你自己的 MHGU 与《怪物猎人 崛起：曙光》Switch 转储生成安装包。成品在本机生成。[下载源码](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/archive/refs/tags/v0.11-Recomp.zip) · [版本说明](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/tag/v0.11-Recomp) · [构建说明](BUILD.md)
- **安装与设置**　退出 Recomp，将生成包的 romfs 放入 mods/MHGU_Rise_Style_Charge_Blade/。更新时替换本 MOD 目录中的 romfs。装备盾斧，在道具箱「更改风格・狩技」选「崛起风格」，按 A 配置替换技，L/R 切换红蓝书。
- **肩键**　默认构建使用 Recomp 原生分离操作，推荐 Dash 绑 R、WeaponR 绑 ZR。构建时加 -SharedR 可使用合并 R。合并 R 版关闭 Recomp 游戏动作重绑，两个版本任选其一。
- **验证**　Windows Recomp 0.21.2、Forge 2.0.0，任务 30237 的单人副本存档验证了合并 R 版单装和与「崛起移动用药」共装。单装使用 GU 原版用药，共装可通过 GU 道具栏边走、边跑边喝药。移动端、主机与联机待测。
- **卸载**　先在道具箱切回原版风格，再退出 Recomp 并禁用或移走本 MOD 目录。

## English

**[Download the installer](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/download/v0.11-Recomp/%E5%B4%9B%E8%B5%B7%E9%A3%8E%E6%A0%BC%E7%9B%BE%E6%96%A7_v0.11-Recomp.zip)** · Windows Recomp 0.21.2 / Forge 2.0.0

Adds a selectable Rise Style for Charge Blade in MHGU, with Swap Scrolls, Switch Skills, Silkbind attacks, Wiredash, wall running, Wirefall and controller rumble.

- **Items**　Charge Blade uses GU's native item bar and item-use animations. To walk or run while using medicine, you can enable the standalone mod alongside it. [Rise Mobile Medicine](https://github.com/Akumi-xu/MHGU-Rise-Mobile-Medicine)
- **Source and build**　Build the installable package locally with your own MHGU and Nintendo Switch Monster Hunter Rise: Sunbreak dumps. [Download source](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/archive/refs/tags/v0.11-Recomp.zip) · [Release notes](https://github.com/Akumi-xu/MHGU-Rise-Style-Charge-Blade/releases/tag/v0.11-Recomp) · [Build guide](BUILD.md)
- **Install and configure**　Close Recomp and put the generated romfs inside mods/MHGU_Rise_Style_Charge_Blade/. To update, replace the romfs in that mod folder. Equip a Charge Blade, select Rise Style under Change Style / Hunter Arts at the item box, press A to configure Switch Skills, and use L/R to switch scrolls.
- **Shoulder controls**　The default build uses Recomp's native split shoulder controls. R for Dash and ZR for WeaponR are the suggested bindings. Pass -SharedR to build for shared R, then disable Recomp's in-game action rebinding. Enable only one variant.
- **Testing**　Tested the shared-R build on Windows Recomp 0.21.2 with Forge 2.0.0, using a copied save in solo quest 30237. Standalone Charge Blade used stock GU item behavior. With Rise Mobile Medicine, walking and running while drinking from the GU item bar worked. Mobile Recomp, console and multiplayer are untested.
- **Uninstall**　Switch to a stock style at the item box, close Recomp, then disable or remove the mod folder.

## 致谢 · Credits

感谢 MHGU Recomp、Forge 和构建工具维护者。原作素材属于 Capcom。源码实现与验证使用了 Codex。[构建工具](BUILD.md)

Thanks to the maintainers of MHGU Recomp, Forge and the build tools. Original game assets belong to Capcom. Codex assisted with implementation and verification. [Build tools](BUILD.md)
