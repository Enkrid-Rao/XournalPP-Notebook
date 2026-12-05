# UI / 颜色规范

> 这份文档回答两件事:**颜色怎么定**(颜色决策),以及**「灵动」具体指什么**(可实现的动效与排版规则)。
> 目标平台是 GTK3.24 + CSS,所有条目都写了落地方式,不留「看着好看」的空话。

---

## 1. 颜色决策

### 1.1 先分清两个层面

| 层面 | 是什么 | 谁来定 |
|---|---|---|
| **纸面**(手写内容) | 标题文字本身画在纸上的颜色 | **预设 + 用户可改**,不强制 |
| **侧栏**(导航 UI) | 树的配色、选中态、层级视觉 | 我们定,跟随应用主题 |

### 1.2 纸面标题:**层级只由字号判定,颜色只是外观**

**决策理由(重要)**:如果拿颜色当层级判定依据,用户随手把重点标成红色就会被误判成标题。
所以判定永远**只看字号**(26 / 20 / 15pt),颜色纯属视觉表现,参与不了逻辑。

但提供「套用标题样式」动作,一键同时设置 字号 + 字重 + 颜色。默认预设:

| 级别 | 字号 | 字重 | 纸面颜色 | 设计意图 |
|---|---|---|---|---|
| H1 | 26 | Bold | `#111827` 近黑 | 靠**明度对比**压住层级,不用彩色,避免和手写抢注意力 |
| H2 | 20 | SemiBold | `#1F6FEB` 蓝 | 分节标记,唯一的彩色层 |
| H3 | 15 | Medium | `#6B7280` 中灰 | 主动后退,低干扰 |

递进关系是「深 → 蓝 → 灰」,即 **色阶递弱**,而不是「红绿蓝」那种等强度撞色。
在满页手写里,这套标题读起来像书的层次,不会像标签贴满整页。

预设存在 `fork/` 配置里,可整表改;改完不影响判定(判定仍只看字号)。

### 1.3 侧栏本身:层级用**缩进 + 字重 + 透明度**,不用颜色

| 层级 | 左缩进 | 字号 / 字重 | 文字不透明度 |
|---|---|---|---|
| 笔记本 | 0 px | 13 px / 600 | 100% |
| 分区 | 14 px | 13 px / 600 | 100% |
| 页面(.xopp) | 28 px | 13 px / 500 | 100% |
| 页内 H1 | 28 px | 13 px / 700 | 100% |
| 页内 H2 | 42 px | 13 px / 600 | 82% |
| 页内 H3 | 56 px | 13 px / 500 | 62% |

> P2.7/P3 实装值(2026-12-05):所有行标签统一 13 px;folder/page 的缩进与字重如上;H2/H3 的透明度通过 label 颜色 alpha 实现。

**P4 标题动作**:菜单「文本字体...」下新增 Heading 1/2/3(`Ctrl+Alt+1/2/3`),只套用**字号** 26/20/15;
应用路径为 `Control::fontChanged`:选中文本/打开的 TextEditor 同步更新(选中文本是一个 undo 步),
新输入的文本使用更新后的默认工具字号。字重/颜色不在 action 范围(`XojFont` 只有 name+size)。
**为什么不用颜色区分层级**:① 色弱用户可用;② 一棵树里同时出现 6 种颜色的标题会非常吵;
③ 颜色应该留给**唯一需要强表达的东西**——当前选中项。

### 1.3b 图标(pages 5)

| 位置 | 图标 | 尺寸 | 文件 |
|---|---|---|---|
| 侧栏 tab | `xopp-sidebar-notebook.svg` | 24 viewBox | `ui/icons{Color,Lucide}-{light,dark}/hicolor/scalable/actions/` 共 4 份 |
| 笔记本行 | 同上 notebook 图标 | 16 px | 同上 |
| 分区行 | `xopp-sidebar-section.svg` | 16 px | 同上,共 4 份(新增文件) |
| 页面行 | stock `text-x-generic-symbolic` | 14 px | 无新增 |
| 色点(仍保留) | CSS 圆点 | notebook 10 px / section 8 px | 同 P2.7 |

亮色目录 SVG stroke `#1F2328`,暗色 `#E6EDF3`;24×24 viewBox、stroke-width 1.75、round cap/join。
GTK icon theme 不解析 `currentColor`,所以颜色写死在每个目录的文件里。P5 的 8 个 SVG 是**新增文件**,
不计入上游 edit baseline;上游文件新增/修改仍为 0。
### 1.3c 搜索框与过滤(P5)

| 项 | 实装 |
|---|---|
| 控件 | `GtkSearchEntry`,树 header 与树之间 |
| 尺寸 | CSS `min-height:28px` + `margin:6px 8px`(无固定 height request) |
| placeholder | `Search notes` |
| 防抖 | GtkSearchEntry 内置 `search-delay` 150 ms(默认);`search-changed` 里只做行可见性过滤,不重建树 |
| 语义 | page 按文件名匹配、folder 按目录名匹配(UTF-8 小写 contains);命中页强制祖先 folder 可见且展开;显示 muted `N results`(含 0) |
| 清除 | GtkSearchEntry clear 按钮 / Esc;清除后 `applyExpansionState()` 恢复搜索前的展开状态 |
| 键盘 | **Ctrl+Alt+F** 聚焦搜索框(上游 Ctrl+F 已是 Find,不抢);Esc 清空 |
| 性能 | 320 行实测 **29 ms**(selftest `search-perf`,log `XOPP-SEARCH`) |

### 1.3d 行距与 DPI(P5 实测)

| 项 | 实装/实测 |
|---|---|
| 行 pitch | **32 px**(header `min-height:30px` + `margin-bottom:2px`),页面行跨层级(notebook/section 嵌套 vs root)实测 min=max=32,**spread=0** |
| 原因修复 | GTK 主题给 `list row` 的内边距导致 P3.5 之后仍有 +2~+6 px 不等;现在 `.lw-row` / `list > row` 的 margin/padding/border 全部清零,间距只来自 header 的 2 px |
| 无固定高度 | header 用 `min-height` + padding;`gtk_widget_get_size_request()` height=-1;工厂不使用 `height_request` |
| 图标 | folder icon 16 px、page glyph 14 px、chevron 12 px、dot 10/8;selftest `dpi-metrics` 实测并 PASS |
| 省略 | 所有可变宽 label(`lw-label`、header title、meta、search results)均 `PANGO_ELLIPSIZE_END` |
| 150% DPI | `GDK_SCALE` 被 Windows GTK3 后端忽略,仍为 HUMAN;布局按 DIP 构造,selftest 记录 min-height/measured height/icon size/ellipsize 供复核 |

### 1.3e 展开状态持久化(P5)

文件:`<Settings::getSettingsFile().parent_path()>/notebook-ui.ini`(与 `notebook-colors.ini` 同目录)

```ini
[expanded]
notebooka=1
notebooka/section1=1
```

- key = `NotebookColors::normalizeRelativePath()`(root 相对、`/`、Windows 小写)再经**同一个** `NotebookColors::escapeKey()`。
- 展开/折叠后 500 ms 防抖保存;文档关闭/析构保存;不保存滚动位置。
- 文件缺失或损坏 → 全折叠,不阻塞树构建。
- 新文件:`NotebookUiState.h/.cpp`(不计入上游 edit baseline)。

### 1.4 侧栏配色(语义 token,2026-12-05 P2.7 实装值)

跟随应用亮/暗主题,以字面值写入 CSS(provider 只挂在我们的 widget 上,选择器全部以 `.lw-notebook` 开头):

| token | 亮色 | 暗色 | 用途 |
|---|---|---|---|
| `--lw-fg` | `#1F2328` | `#E6EDF3` | 主文字 |
| `--lw-fg-dim` | `rgba(31,35,40,.61)` | `rgba(230,237,243,.61)` | 次级文字 / 图标 |
| `--lw-accent` | `#1F6FEB` | `#58A6FF` | 选中条、焦点环 |
| `--lw-hover` | `rgba(0,0,0,.05)` | `rgba(255,255,255,.06)` | 行悬停底色 |
| `--lw-selected` | `rgba(31,111,235,.14)` | `rgba(88,166,255,.18)` | 选中底色 |
| `--lw-line` | `rgba(0,0,0,.08)` | `rgba(255,255,255,.10)` | header 下边线、heading 分隔线 |
| `--lw-header-tint` | `rgba(0,0,0,.03)` | `rgba(255,255,255,.04)` | header 背景 tint(让 header 像"笔记本"而不是第 0 行) |
| `--lw-radius` | `7px` | 同 | 行卡片圆角(含左侧强调条两角) |
| `--lw-row-h` | `30px` | 同 | 行 header 高度 |
| `--lw-header-h` | `30px` | 同 | 顶栏(根目录名 + 色点 + 折叠 chevron) |
| `--lw-footer-h` | `32px` | 同 | 底栏(刷新 + item count) |
| `--lw-indent` | `0 / 14 / 28px` | 同 | notebook / section / page 缩进(page 一律 28) |
| `--lw-font-folder` | `13px / 600` | 同 | 文件夹标签 |
| `--lw-font-page` | `13px / 500` | 同 | 页面标签 |
| `--lw-font-meta` | `11px / 400, opacity .6` | 同 | footer 计数、section 标题 |
| 图标尺寸 | chevron `12px` / notebook dot `10px` / section dot `8px` / folder icon `16px` / page glyph `14px` | 同 | 行内 leading 图标 |

实现细节(视觉决策,规格未覆盖):
- 选中行 = `.lw-row-header` 的 `background-color: --lw-selected` + `border-left: 3px solid --lw-accent`;
  为保持内容始终落在 8 px gutter 上,header 使用 `border-left 3px + padding-left 5px`(base)+ 缩进类叠加。
- page glyph 用 stock `text-x-generic-symbolic`;header 根目录点用 `NotebookColors` 对 key `.` 的派生色,不另造调色板。
- 行卡片背景画在 `.lw-row-header` 上(不是 `GtkListBoxRow`),因为展开的 folder 行内含子树,不能整块高亮。
- **行距**:2 px `margin-bottom` 只加在 `.lw-row-header`;嵌套 `child-list` 和 `row` 都不再加 margin,保证每个层级只有一次 2 px。
- **标题行对齐**:选 12 px 等级 badge(数字 1/2/3)+2 px margin_end + 常规 6 px box gap = 20 px,与 page glyph(14 px)+6 px gap 同列;badge 的 CSS `min-width:10px` + 1 px 边框 = 外宽 12 px。
- **THIS PAGE 区头**:文字直接用大写 msgid;11 px / 600 / letter-spacing .06em / opacity .55;`padding:4px 8px; margin-bottom:4px`;`heading-section` 的 `margin-top:8px` + 唯一一条 `border-top:1px solid --lw-line`。
- 过渡: hover `120ms ease-out`,selected `160ms ease-out`(GTK3 解析器不支持 `cubic-bezier()` 写法,降级为 ease-out)。
- 主题 CSS 为每个我们创建的 widget 各自 `gtk_style_context_add_provider`(GTK3 的 per-widget provider 不会继承给子 widget),
  **从未** 加到 screen;所有选择器前缀 `.lw-notebook`。四个旧标签页实测截图不变(`P2.7-other-tabs.png`)。

强调色 `#1F6FEB` 是刻意选的:**比 Xournal++ 默认蓝色更沉**,不会和工具栏的图标色打架。

---

## 2. 「灵动」的可执行定义

「灵动」= **快、轻、有反馈**,不是花哨。规则如下:

| 交互 | 动效 | 时长 | 曲线 |
|---|---|---|---|
| 悬停一行 | 底色淡入(0 → `--lw-hover`) | 120 ms | ease-out |
| 选中一行 | 左侧 3px 竖条 0→100% 高 + 底色淡入 | 160 ms | `cubic-bezier(.2,.8,.2,1)` |
| 展开文件夹 | 子树 `GtkRevealer` 下滑展开 | 180 ms | ease-out |
| 折叠 | 上滑收起 | 140 ms | ease-in |
| 搜索过滤 | 行透明度过渡后隐藏 | 100 ms | linear |
| 键盘焦点 | 2px 焦点环淡入 | 120 ms | ease-out |

**全局约束**
- 总时长上限 200 ms ——超过就不「灵」了
- 只动 `background-color` / `opacity` / `transform` 类可动画属性,不动布局尺寸(否则会抖)
- 系统开启「减少动画」时(`gtk-enable-animations = false`)全部降级为瞬时切换

---

## 2.5 页内标题大纲(P6)

- **树模型**:按 y 排序后,父节点 = 最近的前一个**更高级**标题(严格更小 level),用栈构建;
  H1→H3 直接挂到 H1,不造 phantom H2。
- **缩进来自树深度**,不是字号:depth 0/1/2 → 28/42/56。badge(1/2/3)只表达字体级别。
  有子标题时 header 起点左移 18 px,让 12 px chevron 落在缩进 gutter 里,badge/label 仍与 page text 对齐。
- **行结构(P6.1)**:`GtkListBoxRow > vbox > [.lw-row-header, .lw-row-children]` 是 sibling;
  选中/悬停只画 `.lw-row-header`,所以展开 folder/heading 的 children 不会被父卡片染色。
  选中态由显式 `.lw-selected` 类维护(任何时刻只有一个 header 有该类),不依赖 GTK `row:selected` 的级联。
- **chevron**:heading 的 12 px chevron 是自建 12 px GtkEventBox(GTK3 无 capture controller),
  press/release 在事件盒内消费,不会触发行激活/跳转;folder 的 chevron 仍点击整行切换。
- **键盘**:heading 列表 Left 折叠 / Right 展开;Enter 仍走行激活跳转。
- **折叠状态**:in-memory,key = 当前页内 heading 的 y;换页/换文档清空,不落盘。
  新节点默认展开;同页 rebuild 保留已有节点的折叠态。搜索只过滤文件树,不过滤标题区。
- **本轮刻意冻结间距/动效**:pitch 32、gutter 8、header 32、hover/revealer 时长全部不变;
  P6 不新增动画,只复用既有 revealer 过渡。
## 3. 版面结构

```
┌─────────────────────────────┐
│ 🔍 搜索…                     │  ← GtkSearchEntry,可折叠
├─────────────────────────────┤
│ 汇编语言            (笔记本) │
│  ▾ 第1-3章          (分区)   │
│     汇编.xopp       (页面)   │ ← 当前项:左竖条 + 淡蓝底
│       H1 第1章 汇编基础      │
│         H2 1.1 寄存器        │
│           H3 1.1.1 通用寄存器│
│  ▸ 第4章                     │
├─────────────────────────────┤
│ ＋ 新建页面        ⟳ 刷新     │  ← 底部动作条
└─────────────────────────────┘
```

行内布局(单行 28px):

```
[8px padding][图标 16px][6px][文字…][弹性][可选徽标]
```

---

## 4. GTK3 实现映射

| 需求 | 实现 | 备注 |
|---|---|---|
| 圆角行 / 悬停 / 选中 / transition | `GtkListBox` + 行 `GtkBox`,CSS `border-radius`、`background`、`transition` | GTK3.20+ 的 CSS 支持 `transition` |
| 展开/折叠动画 | `GtkRevealer` + `GTK_REVEALER_TRANSITION_TYPE_SLIDE_DOWN` | GTK3 原生 |
| 搜索过滤 | `GtkSearchEntry` → `search-changed` → 行 `set_visible` + opacity 过渡 | |
| 键盘导航 | 行设 `can-focus`,处理 Up/Down/Enter/Right/Left | `GtkListBox` 自带 Up/Down |
| 主题切换 | 监听设置变化后重载 CSS Provider | |
| 图标 | `IconNameHelper::iconName("sidebar-notebook")` + 新增 SVG | 见 §5 |

**为什么不用 `GtkTreeView`**:它做不了圆角行、CSS transition 和行内复杂布局,视觉上限很低。
我们的规模是「几百行」,`GtkListBox` 手动展开/收起完全够用,换来的是可控的外观。

---

## 5. 需要新增的图标

侧栏已有图标只有 5 个(`sidebar-index / layer / layerstack / page-preview / show`),没有「笔记本」语义。

新增 `xopp-sidebar-notebook.svg`,放进 **4 个**目录:

```
ui/iconsColor-light/hicolor/scalable/actions/
ui/iconsColor-dark/hicolor/scalable/actions/
ui/iconsLucide-light/hicolor/scalable/actions/
ui/iconsLucide-dark/hicolor/scalable/actions/
```

- viewBox `0 0 24 24`,线性风格,`stroke-width: 1.75`
- 亮色主题用 `#1F2328`,暗色主题用 `#E6EDF3`(不依赖 `currentColor`,GTK 图标主题不解析它)
- `install(DIRECTORY ui ...)` 会整目录安装,**不需要改 CMake**

---

## 5.5 笔记本 / 分区色点(对接 D6 自动配色)

D6 决定「每个笔记本、每个分区有自己固定的颜色」。视觉上按这张表落地:

| 层级 | 色点形态 | 尺寸 | 位置 | 附加 |
|---|---|---|---|---|
| 笔记本 | 实心圆 + 2px 背景色描边 | 10 px | 行首,缩进 0 | 名称字重 700 |
| 分区 | 实心圆 | 8 px | 行首,缩进 14 px | 字重 600 |
| 页面(.xopp) | **不画独立色点** | — | 缩进 28 px | 文件图标以 40% 不透明度着分区色,弱化但可归属 |
| 页内标题 | 无 | — | 28/42/56 px | 只靠缩进+字重区分 |

规则:

1. **色点用 `GtkImage` + CSS `border-radius: 50%`**,不用 `GtkCellRendererPixbuf`。
   后者是 `GtkTreeView` 的 API,与本文档 §4 选定的 `GtkListBox` 不兼容
   —— `02-sidebar-change-plan.md` P2.5 里那句 `GtkCellRendererPixbuf` 已被本节取代。
2. **对比度下限 3:1**(对侧栏背景)。深色主题下把色点亮度提 15% 再渲染,不改变存储的颜色值。
3. 色点与文字基线**垂直居中**,不随字号变化(固定 28px 行高内居中)。
4. 同层颜色冲突时,视觉上不做额外处理(颜色是身份标识,不是分组依据)。

---

## 6. 验收(视觉部分)

| # | 项 | 通过标准 |
|---|---|---|
| 1 | 标签图标 | 侧栏出现笔记本图标,亮/暗主题都清晰 |
| 2 | 层级 | 三种缩进 + 三种字重可肉眼分辨 |
| 3 | 悬停 | 底色 120ms 内淡入,移开淡出 |
| 4 | 选中 | 竖条 + 底色,与悬停有明显区别 |
| 5 | 展开 | 子树滑动展开,不跳变 |
| 6 | 减少动画 | 系统关闭动画时无过渡、无闪烁 |
| 7 | 混合 DPI | 150% 缩放下行高与圆角不糊 |
