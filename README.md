# AutoHouse — 全屋家具与猫咪智能统筹 Mod

[![License: MITNC-1.0](https://img.shields.io/badge/License-MITNC--1.0-red.svg)](LICENSE)

**AutoHouse** 是面向《喵喵的结合》（Mewgenics `1.1.21239` / Steam build `25143593`）的 Mewjector API 3 原生 Mod，提供全屋家具自动重排与猫咪跨房间统筹分配功能，**可与原版 Auto Furniture 完全独立并存**。

## 核心功能

1. **全屋按钮与纯游戏内纸张面板**
   - 在家园界面顶部中央显示「全屋统筹」按钮，无需切出游戏窗口即可打开四标签页管理面板（`策略配置` / `方案预览` / `建议淘汰` / `猫咪保护`）。
2. **五套可切换育种 / 出征统筹策略**
   - **开荒冲全7**：拉高吸引房吸引力以吸引高属性野猫，贪心互补配对合全7，核心育种房兼顾舒适与刺激 `>= 32`（技能继承断点）。
   - **全7单边洗血闭环**：主产房与洗血房分离，基于 Wright 亲缘系数与游戏内置 `pedigree` 严格控制配对近亲红线（`COI < 0.20`）并压低杂乱变异。
   - **10变异全7轻度工厂**：按房间面积自动分工为主产房（高刺激/高舒适，控变异）、洗血房、变异房（优先将**禁欲雕像**放置此房，无雕像时自动单性别防乱生）、单性别储备房与吸引房，并自动规避混沌雕像。
   - **极限技能/被动遗传**：主育种房冲高刺激度至 `>= 95`（锁被动遗传），其余房间稳固舒适与健康。
   - **战斗出征平衡流**：高健康与舒适优先保障战斗驻留房与幼猫房，兼顾基础育种。
3. **预览 → 一键应用 → 统一撤销 + 仅清大便**
   - 先点击「计算方案」，可在「方案预览」页查看各房间的定位、家具重排前后 5 维属性变化及猫咪分配摘要。
   - 点击「一键应用」后按选项自动清理全屋大便、原子级重排全屋家具，并分批调用游戏原生换房逻辑安置全部猫咪；也可单独使用「仅清大便」。
   - 支持「撤销上次」恢复上一次全屋重排的家具与猫咪房间（大便清理与舍弃猫咪不可撤销）。
4. **建议淘汰名单、单选 / 多选舍弃与猫咪保护**
   - 「建议淘汰」页按同性恋、近亲超红线、含疾病/缺陷、属性落后、高龄低欲、好斗低产等规则列出建议淘汰名单及具体理由。
   - 应用全屋方案时**不会自动删猫**；如需清理，可在「建议淘汰」页直接点击单只「舍弃」，或勾选多只 / 使用「全选全部」后点击「舍弃所选」批量处理（单选与批量均带**二次点击确认**防误触，确认后调用游戏原生逻辑永久舍弃，不可撤销）。
   - 自动保护全7核心种猫、功勋/退休老猫、高变异纯净种猫、幼猫及 Top 4 战力猫；也可在「猫咪保护」页手动勾选锁定/解锁保护（持久化保存至 `config/protected_cats.txt`）。
   - 支持开关「适配无负面变异Mod」与「包含功能性家具（粮仓等）」。

## 安装方法（兼容小黑盒 & Mewtator）

前置要求：**Mewjector v3+** 与对应版本游戏（Mewgenics `1.1.21239` / Steam build `25143593`）。

- **小黑盒 Mod 管理器**：从 [GitHub Releases](https://github.com/sbVAN/Mewgenics-AutoHouse/releases) 下载 `AutoHouse_v1.0.1.zip`，直接导入并启用即可。
- **Mewtator**：下载 `AutoHouse_v1.0.1.zip` 导入，启用 **`AutoHouse 全屋智能统筹`**（可与 `AutoFurniture` 同时启用，互不干扰）并开启 `DLL Mod Support`，通过 Mewtator 启动游戏。
- **手动安装**：将压缩包内的 `AutoHouse/` 解压到游戏目录 `mods/` 下，并将 `AutoHouse.dll` 移动到 `mods/AutoHouse.dll`，然后在 Steam 启动选项中加入 `-modpaths "<游戏目录>\mods\AutoHouse"`（若同时使用其他资源 Mod，请合并进同一 `-modpaths` 参数）。

进入家园界面后，点击顶部中央的「全屋统筹」按钮即可使用。

## 致谢与参考

参考致谢与开源许可声明详见 [THIRD_PARTY_NOTICES.md](./THIRD_PARTY_NOTICES.md)。

---

# AutoHouse (English Summary)

**AutoHouse** is a standalone native Mewjector API 3 mod for *Mewgenics* (`1.1.21239`, Steam build `25143593`) that coexists independently with *Auto Furniture*.

- **In-Game SWF Paper UI**: Adds a top-bar launcher button (`全屋统筹`) in the house view with 4 tabs: Strategy Config (`策略配置`), Plan Preview (`方案预览`), Discard Advisor (`建议淘汰`), and Cat Protection (`猫咪保护`).
- **5 Presets**: Early All-7 (`开荒冲全7`), Clean Unilateral Washing (`全7单边洗血闭环`), 10-Mutation All-7 Factory (`10变异全7轻度工厂`), Max Passive Inheritance (`极限技能/被动遗传`), and Combat-Ready Balance (`战斗出征平衡流`).
- **Safe Planning & Undo**: Previews room roles, 5-stat diffs, and cat assignments; supports optional poop cleanup, atomic furniture placement, batched native cat relocation, and unified Undo.
- **Discard Advisor & Protection**: Never deletes cats automatically during layout apply; offers single-click and multi-select batch discard inside the `建议淘汰` tab with 2-click safety confirmation, plus automatic and manual cat protection (`config/protected_cats.txt`).

## License

This project is licensed under [MITNC-1.0 (MIT + NO CLAUDE License)](LICENSE) (`LicenseRef-MITNC-1.0`).
Third-party references and notices remain under their respective licenses; see [THIRD_PARTY_NOTICES.md](./THIRD_PARTY_NOTICES.md).
