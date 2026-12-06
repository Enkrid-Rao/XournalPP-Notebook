# UI / 颜色规范（P8 · 最终版）

> **P8 是唯一设计语言：Notion 扁平通透。**
> 卡片、阴影、左侧强调条、文件夹图标、彩色方块全部废止；旧的 P2.7/P3.5 令牌从本文删除。
> 唯一保留的非扁平元素是 **16 px 圆形标题 level badge**（层级标识所必需）。

> **P9 追加（2026-12-05，独立 Notebook Dock + V2 外观）**
> 侧栏从内置 Sidebar 抽成独立 dock;外观按 V2 定稿,以下 P8 条目在 **dock 范围内**被替换:
> - 文件夹行:`16 px` Notebook/Notebook Section 图标放在 **24 px 柔和色块**上(浅色 15% / 深色 24%,
>   色块 = 颜色区域;不再用 6/10 px 圆点);
> - 选中:中性 pill + **3 px** notebook/section 左条 + **9%** 同色洗涤 + 实心页图标
>   (P10 改为:**2 px 左条 only**,无 pill/洗涤/实心图标;当前文件行与其它页同高);
> - 行高:folder **36** / page **40**(两行:title 13/600 + meta 11 muted)/ heading **32**
>   (P10 改为:page 也 **36 px**,两行压紧);
> - 大纲级别:圆形 1/2/3 badge → **Fluent H1/H2/H3 字形**(20 网格渲染 18);
> - 其他不变:24 px 图标槽、24 px 缩进、1 px guide rail、无卡片/重阴影/纯色块。
> 详细 token、图标清单与验收见 `10-notebook-dock-phase0.md`。P8 的其它四个 tab 不受影响。
> **P12 追加（2026-12-06）**:row 48/52/40、icon slot 34、图标 22、H 字形 24、
> title 16/600、meta 13、header 17、搜索 16、dock 340;右键菜单改为 GtkPopover
> + 真按钮(20 px 图标、15 px 文案、hover/active)。选中页面:4 px 色轨
> + 13%/24% 页面色底 + 页面图标染色,行高不变。
> **P17**:去掉行尾根目录计数;folder 箭头移到行尾;按下 lw-pressed 背景反馈,
> hover/pressed 时箭头变色。
> **P10 追加（2026-12-06）**:侧栏改为笔记本库(顶部“笔记本”+ 打开目录,所有已记录笔记本并列),
> 行高全部 36;选中只留 2 px 色条;新增 Fluent Add 图标;其余 token 不变。

---

## 1. 纸面标题（不是侧栏）

### 1.1 两个层面

| 层面 | 是什么 | 谁定 |
|---|---|---|
| 纸面 | 手写标题的颜色 | 预设 + 用户可改 |
| 侧栏 | 导航树的颜色/层级视觉 | 本文 §2，跟随应用主题 |

### 1.2 标题级别只看字号，颜色只是外观

判定永远只看字号：**H1=26pt / H2=20pt / H3=15pt**（25..<27 / 19..<21 / 14..<16）。
颜色参与不了级别判定。默认套用样式（P4 action 只套字号，不套字重/颜色）：

| 级别 | 字号 | 纸面颜色 |
|---|---|---|
| H1 | 26 | `#111827` |
| H2 | 20 | `#1F6FEB` |
| H3 | 15 | `#6B7280` |

---

## 2. 侧栏最终 tokens（P8）

### 2.1 面板 / 顶栏 / 搜索 / 底栏

| 元素 | 值 |
|---|---|
| tab root | background **transparent**（继承应用 sidebar），inner gutter **8 px** |
| header | **32 px**；notebook dot **10 px**；name **13 px / 600**；collapse chevron 在右 |
| search | **30 px**，radius **7 px**；light bg `#FAFAFB`，border `1px #E3E6EB`；dark bg `#232426`，border `#33363A` |
| footer | 保持当前结构，height **34 px** |
| 搜索过滤 | GtkSearchEntry 原生 150 ms debounce；只改行可见性，不重建树；`N results` muted |

### 2.2 Section labels

| 项 | 值 |
|---|---|
| 字号/字重 | **10 px / 600** |
| 样式 | uppercase，letter-spacing **.08em** |
| 颜色 | light `#98A2B3`，dark `#8B939E` |
| padding | **12 px 6 px 6 px** |
| 文案 | 树上方 **NOTEBOOKS**；标题区上方 **ON THIS PAGE** |
| 分隔 | 唯一一条 **1 px hairline**（light `#E6E9EE`，dark `rgba(255,255,255,.10)`）在 ON THIS PAGE 上方；没有第二条分隔线 |

### 2.3 Rows — flat, 34 px

| 项 | 值 |
|---|---|
| 行高 | **34 px**（heading 行 **30 px**） |
| 形状 | flat；radius **6 px**；padding **0 8 px** |
| 缩进 | base **8 px + depth × 16 px**；folder depth 0/1；page = 其 folder depth + 1 |
| Folder row | `[chevron 12][dot 10/8][label][count]` —— **无 folder icon** |
| Page row | `[file glyph 18 @55%][label][meta]` —— 只有这一个 glyph |
| Folder label | 13 px / **600**，ellipsize，tooltip = 相对路径 |
| Page label | 13 px / **500**，ellipsize；**去掉 `.xopp` 后缀**，tooltip 保留真实相对文件名 |
| Page glyph | stock `text-x-generic-symbolic`；未选中 55% opacity；selected 时变 accent 100% |

### 2.4 States

| 状态 | 值 |
|---|---|
| Hover（任意行） | light `rgba(0,0,0,.04)`；dark `rgba(255,255,255,.06)`；radius 6；**120 ms** |
| Selected | light `#EDF2FE`；dark `rgba(88,166,255,.16)`；radius 6；**无 accent bar / 无 border / 无 shadow** |
| Selected 的强提示 | page glyph 变 accent（light `#1F6FEB` / dark `#58A6FF`）100%；selected meta 同 accent |
| Keyboard focus | 保留既有焦点行为；不出现 native 蓝色横幅 |

### 2.5 Meta（右对齐）

| 行 | 内容 |
|---|---|
| Folder | 直接包含的 `.xopp` 数量 |
| Current doc | `<pageCount> p`；selected 时 accent |
| 字号 | 11 px；opacity **.65** |
| 窄宽 | content width **< 240 px** 时整个 meta 隐藏；**从不裁剪、从不 ellipsize meta** |

### 2.6 Heading rows（ON THIS PAGE）

| 项 | 值 |
|---|---|
| 行高 | **30 px** |
| 结构 | `[16 px 圆形 badge，1 px border #C9CED6，数字 9 px][label]`；折叠 chevron 在右（P6 行为不变） |
| Indent | tree depth 0/1/2 → **12 / 38 / 56 px** |
| Weights | H1 **700** / H2 **600** / H3 **500** |
| Opacity | H1 **1.0** / H2 **.86** / H3 **.68** |
| 折叠 | in-memory，key = 当前页内 heading y；换页/换文档清空；不落盘 |
| 搜索 | 只过滤文件树，不过滤标题区 |

### 2.7 Dark theme tokens

| token | light | dark |
|---|---|---|
| hover | `rgba(0,0,0,.04)` | `rgba(255,255,255,.06)` |
| selected | `#EDF2FE` | `rgba(88,166,255,.16)` |
| accent | `#1F6FEB` | `#58A6FF` |
| section label | `#98A2B3` | `#8B939E` |
| hairline | `#E6E9EE` | `rgba(255,255,255,.10)` |
| search bg / border | `#FAFAFB` / `#E3E6EB` | `#232426` / `#33363A` |
| badge border | `#C9CED6` | `#4A4D52` |
| text | `#1F2328` | `#E6EDF3` |

---

## 3. 版面结构

```
┌─────────────────────────────┐
│ ● xopp-p3-test          ⌄   │  32 px header
│ ┌─────────────────────────┐ │
│ │ 🔍 Search notes         │ │  30 px search, radius 7
│ └─────────────────────────┘ │
│ NOTEBOOKS                   │  10 px section label
│  ▾ ● NotebookA           0  │  34 px flat row
│    ▾ ● Section1          1  │
│        ▱ openme             │  page indent = folder depth+1
│    ▱ current                │
│    ▱ headings          1 p  │  selected pill + accent glyph/meta
│ ─────────────────────────── │  1 px hairline
│ ON THIS PAGE                │
│  ① H1 Chapter One        ⌄  │  30 px heading row
│    ② H2 Section One      ⌄  │
│      ③ H3 Subsection One    │
│                             │
│ ⟳             2 folders · 3 pages │  34 px footer
└─────────────────────────────┘
```

- 同一 depth 的所有行共享一个左边缘；page 缩进来自其 folder depth。
- page 行和 folder 行都不显示 folder/notebook 图标；folder 只保留色点。
- heading chevron 在右缘，点击只折叠、不跳转；行点击仍跳转。
- 200 px 宽时 meta 全部隐藏，标签可 ellipsize，但不出现横向裁剪。

---

## 4. 行为与实现映射

| 需求 | 实现 |
|---|---|
| 搜索 | GtkSearchEntry，`search-changed` 后只改行可见性；Ctrl+Alt+F 聚焦（Ctrl+F 是上游 Find） |
| 展开持久化 | `notebook-ui.ini` `[expanded]`，500 ms debounce，缺失/损坏全折叠；不存 scroll |
| 标题 collapse | GtkRevealer，180/140 ms；heading chevron 用 12 px GtkEventBox 消费点击 |
| 选中 | `.lw-selected` 类只在 header；同时最多 1 个；CSS 只画 pill |
| 行结构 | `GtkListBoxRow > vbox > [.lw-row-header, .lw-row-children]`，children 永不继承选中背景 |
| 主题 CSS | scoped `.lw-notebook`，provider 挂在我们自己的 widget；不挂 screen；其它四 tab 不变 |
| 动效 | 只有既有 hover 120 ms 与 revealer 180/140 ms；P8 不新增动画 |
| 标题 action | 只套字号 26/20/15；无 selection/editor 时非模态 popover 提示，不静默改默认字体 |

**禁止**：卡片、阴影、左侧 accent bar、folder icon、彩色方块、把选中背景画到 children。
