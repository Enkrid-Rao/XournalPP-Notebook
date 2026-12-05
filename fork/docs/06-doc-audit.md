# 文档审计(2026-12-05,第二轮 —— 针对 commit `85adf6c`)

上一版审计基于旧文档,而 `85adf6c` 已经修掉了其中的图标名与 CMake 两处错误。
因此本文件**重写为对当前状态的审计**:先验证你新增的断言,再指出仍然悬空/有风险的地方。

---

## 1. 你新增的断言:逐条验证

| 断言(commit 85adf6c) | 结论 | 证据 |
|---|---|---|
| core 源码用 glob 收集,新增 `.cpp` 免登记 | ✅ **正确** | `src/core/CMakeLists.txt:4` `file(GLOB_RECURSE xournalpp_sources *.cpp *.h)` |
| `src/CMakeLists.txt` 不列 core 源文件 | ✅ **正确** | `:89` `add_executable(xournalpp exe/Xournal.cpp)`、`:90` 只链 `xoj::core xoj::util` |
| 必须重跑 configure(glob 非 CONFIGURE_DEPENDS) | ✅ **正确** | 同上,无 `CONFIGURE_DEPENDS` |
| `Settings::getSettingsFile()` 可用于定位配置目录 | ✅ **正确** | `Settings.h:615` `inline const fs::path& getSettingsFile() const` |
| `.gpl` 解析可复用 | ✅ **正确,但有一处需注意** | `ColorPalette`(`toolbarMenubar/model/`)是纯 C++ 类,无 GTK 头依赖;但它有 `parseErrorDialog()`,**解析失败可能弹窗** —— 复用时要绕过或接受 |
| 图标改用 `IconNameHelper` + 复用 `sidebar-page-preview` | ✅ **正确** | 四套主题目录下均存在 `xopp-sidebar-page-preview.svg` |
| `xopp-page` 不存在 | ✅ **正确** | 图标集只有 `xopp-page-add/-delete/-spinner/-annotated-next` |

---

## 2. 仍然存在的问题

### R1(必须改)项目里**没有任何 JSON 库**,D6 的方案要付实现代价
`notebook-colors.json` 需要自己写解析与序列化。风险点不是行数,而是 **Windows 路径转义**:
`D:\Notes\汇编` 在 JSON 里必须写成 `D:\\Notes\\\\汇编`,手写序列化一旦漏转义就整份文件读不回来。

**建议二选一,并写进 D6**:

- **方案 A(推荐)**:改用行文本 `notebook-colors.tsv`
  ```
  # 相对路径<TAB>#RRGGBB
  第1-3章	#1F6FEB
  第1-3章/汇编.xopp	#0E9F6E
  ```
  路径不含制表符 → **零转义**、零依赖、可手改、diff 友好。
- **方案 B**:坚持 JSON,但文档必须写明「手写极简解析器,仅支持扁平 map,路径按 ISO-8859 直出 + 反斜杠转义」,
  并加一条自测:含中文与空格、反斜杠的路径往返。

> **R1 已定论,见 `08-storage-decision.md`**:改用 **GKeyFile INI** 存手动覆盖项,
> 默认色改为**路径稳定哈希派生**(不落盘)。这样既不需要 JSON 解析器,也不需要 TSV,
> 而且与 Xournal++ 自己的 `toolbar.ini` / `pagetemplates.ini` 同构。

### R2(必须定)配色色点用 **ListBox 还是 TreeView**,文档自相矛盾
- `02` 的 P2.5 §5 写:`色点用 GtkCellRendererPixbuf`
- `02` 的 P2 写:`GtkTreeStore + GtkTreeView`
- `07` 写:**不用 TreeView**,用 `GtkListBox`(因为要圆角行/过渡/自定义布局)

`GtkCellRendererPixbuf` 是 TreeView 的 API。这三处必须收敛成一条。**建议:ListBox + `GtkImage`(16px)+ CSS 圆形**,理由见 `07-ui-design.md §4`。

> **R2 已定论(2026-12-05)**:按建议收敛。`02` §4 改为 `GtkListBox` + `GtkRevealer`(01 D7),
> §5.5 色点改为 `GtkImage` + CSS;文档中 `GtkCellRendererPixbuf` 只剩「不要用」的说明。

### R3(必须改)README 快速开始仍缺 `install`
你这次 commit 没补。缺了它,用户照做会得到「No Toolbars will be available」。
已补 `fork/scripts/install.sh` 并写进 README。

### R4(悬空)P1 到底要不要新增图标,没定
`02` 同时写了两种可能:「复用 sidebar-page-preview」和「若要专用图标,需新增 4 个 SVG」。
复用是 0 成本但语义不准(页面预览图标 ≠ 笔记本);自绘要 4 个文件。

**建议**:P1 先复用(`sidebar-page-preview`),P5 精修时再换专用图标。把这个顺序写死,避免开发时两难。

### R5(建议补)配色文件的**同步语义**没写
`notebook-colors.*` 在配置目录,而笔记在 `D:\Notes`。换机器/同步笔记仓库时,**颜色不会跟着走**。
这不是 bug,但属于「用户会困惑」的点,应写进 D6 的已知代价。

### R6(建议补)调色板耗尽 / 色弱对比
- 同层分区数超过调色板长度时怎么办(循环?降低饱和度?灰阶?)—— 未定义
- 深色主题下色点与背景对比度下限 —— 未定义

---

## 3. 结论

`85adf6c` 的方向和事实都对,新增的 D6/P2.5 质量也不错。真正需要动的只有三件事:
**R1 存储格式(JSON→TSV)**、**R2 控件选型(收敛到 ListBox)**、**R3 补 install 步骤**;
R4/R5/R6 属于补全定义,不改架构。
---

## 4. 上游 diff 审计(2026-12-05,含 A3)

P2.7/P3 的「上游 diff = Sidebar.cpp +2」口径在 P4 按批准放宽;P6.3/A1/A3 后的**当前精确基线**:

| 上游文件 | 新增 | 删除 | 说明 |
|---|---:|---:|---|
| `src/core/gui/sidebar/Sidebar.cpp` | +2 | 0 | include + `addTab()` |
| `src/core/control/actions/ActionDatabase.cpp` | +114 | 0 | 三个 `GSimpleAction` + 快捷键 + 析构清理 + P6.3 非模态提示 + A1 测试 hook |
| `ui/mainmenubar.xml` | +14 | 0 | 三个菜单项 |
| `src/core/control/jobs/AutosaveJob.cpp` | +136 | -38 | A1 in-place autosave + `.xopp.bak` + sidecar 回落 + 测试 hook |
| `src/core/control/Control.cpp` | +85 | -12 | A3 模式调度(既有 poll)+ 主窗口 focus-out |
| `src/core/control/settings/Settings.h` | +20 | -4 | A3 `AutosaveMode`/accessors/decision;旧 accessors 删除 |
| `src/core/control/settings/Settings.cpp` | +62 | -15 | A3 持久化/迁移/默认值/decision |
| `src/core/gui/dialog/SettingsDialog.cpp` | +23 | -13 | A3 combo/spin 读写 + spinner sensitive |
| `ui/settings.glade` | +19 | -30 | A3 combo + 秒 spinner + 修正 help |
| `po/zh_CN.po` | +22 | 0 | A3 新 msgid 中文 |
| **A3 小计** | **+231** | **-74** | **net +157,低于 ~180 行预算** |
| `src/core/control/actions/ActionProperties.h` | 0 | 0 | **未改** |
| `src/core/enums/Action.enum.h` | 0 | 0 | **未改**(生成文件;不在允许清单) |
| 其他上游文件 | 0 | 0 | |
| **全部上游合计** | **+497** | **-74** | P4/P6.3/A1/A3 累计(含 A3 的 `Control.cpp`) |

**偏差说明**:批准清单允许在 `ActionProperties.h` 加条目,但 action 条目必须对应 `Action` enum 值,
而 `Action.enum.h`(生成文件)不在允许编辑清单内。为了不越界,三个 action 改为在允许的
`ActionDatabase.cpp` 里用 `g_simple_action_new` 直接注册;菜单 XML 仍用 `win.apply-heading-*`。
`ActionProperties.h` 因此 0 行改动。三个快捷键经 grep 确认在 `ActionProperties.h` / `mainmenubar.xml`
中没有占用。

旧文档中所有「上游 diff = +2」的说法均以本节为准;`07`/`05` 的行为描述不变。
---

## 5. P5 上游 diff 审计(2026-12-05)

P5 **没有新增任何上游 edit**,基线仍是:

| 上游文件 | 新增 |
|---|---:|
| `src/core/gui/sidebar/Sidebar.cpp` | +2 |
| `src/core/control/actions/ActionDatabase.cpp` | +60 |
| `ui/mainmenubar.xml` | +14 |
| 其它上游文件 | 0 |

新增文件(不计入上游 edit):
- `ui/iconsColor-light/.../xopp-sidebar-notebook.svg`(5 行)
- `ui/iconsColor-light/.../xopp-sidebar-section.svg`(4 行)
- 上述 2 个 × dark / Lucide-light / Lucide-dark,共 **8 个 SVG**
- `src/core/gui/sidebar/notebook/NotebookUiState.h`(38 行)+ `.cpp`(141 行)

P5 的 `NotebookColors` 共享 escaping 抽取与 `SidebarNotebook`/`NotebookRow` 修改都属于**我们自己的新文件**,
不是上游 edit。因此 README/02 §2 的 +2/+60/+14 计数在 P5 后保持不变。
---

## 6. P6 上游 diff 审计(2026-12-05)

P6 没有新增上游 edit,也没有新增文件;P6.3/A1 后的基线见 §4 上表(P6.3 只增 ActionDatabase,P6.2 本身未改上游)。P6 当时的基线为:

| 上游文件 | 新增 |
|---|---:|
| `src/core/gui/sidebar/Sidebar.cpp` | +2 |
| `src/core/control/actions/ActionDatabase.cpp` | +60 |
| `ui/mainmenubar.xml` | +14 |
| 其它上游文件 | 0 |

P6.1/P6.2 只修改 `src/core/gui/sidebar/notebook/` 下我们的文件;README 中的 upstream 计数无需改动。
