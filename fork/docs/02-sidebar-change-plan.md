# Xournal++ 「笔记本侧栏 + 页内目录」改造清单

目标版本:**Xournal++ 1.3.8**,构建环境:**MSYS2 / UCRT64**(不是文档里写的 mingw64,理由见 §7)

---

## 0. 两个硬需求对应两处改动

| 需求 | 落点 | 是否验证过可行性 |
|---|---|---|
| OneNote 式侧栏(笔记本 → 分区 → 页面) | 新增一个 `AbstractSidebarPage` 子类 | ✅ 侧栏是标签页注册制,`initTabs()` 加一行即可 |
| 页面内目录,按 y 跳转 | 读文字元素 + `Layout::scrollAbs(x, y)` | ✅ 两个 API 都在源码里确认存在 |

---

## 1. 数据模型

### 1.1 标题存在哪里:**文字元素本身**,不引入 `#` 字符

Xournal++ 没有 Markdown 渲染层,`## 标题` 会原样显示成五个字符。要达到「纸上干净」,用 **字号即层级**(这也是 OneNote 的做法,它的 `Ctrl+Alt+1/2/3` 只是改字号字重):

| 级别 | 目标字号 | 判定区间 | 侧栏显示 |
|---|---|---|---|
| H1 | **26.0** | 25.0 ≤ size < 27.0 | 一级缩进 |
| H2 | **20.0** | 19.0 ≤ size < 21.0 | 二级缩进 |
| H3 | **15.0** | 14.0 ≤ size < 16.0 | 三级缩进 |

附加过滤条件(压低误判):
- 文本非空、去空白后长度 ≤ 120 字符
- 文本不含换行(单行)
- 字号落在上述三个区间之一

**为什么不用 `#` 前缀**:会显示在纸上;而且一旦隐藏就需要改绘制和导出路径,侵入性远大于收益。

**为什么不用新建 XML 属性**:`.xopp` 格式不动,文件在官方版 Xournal++ 里照样正常打开,这对长期可用性最重要。

### 1.2 树的三层来源

| 层 | 来源 | 刷新时机 |
|---|---|---|
| 笔记本 | 根目录下的子文件夹 | 打开侧栏 / 手动刷新 |
| 分区 | 下一级子文件夹 | 同上 |
| 页面 | `*.xopp` 文件 | 同上 |
| 页内标题 | **当前文档**的文字元素 | `DocumentListener` 回调实时 |

根目录:MVP 阶段取**打开时当前文档所在目录**;在树内打开 root 内的页面时保持 root 不变(否则树会随当前文件塌掉),只有从外部打开 root 之外的文件才重设。详见 §4 末尾「根目录口径」。

---

## 2. 文件清单

### 新增

| 文件 | 作用 | 实际行数(P2.5 后) |
|---|---|---|
| `src/core/gui/sidebar/notebook/SidebarNotebook.h` | 侧栏标签类声明、树/色点/标题/搜索/持久化/自测 | **221** |
| `src/core/gui/sidebar/notebook/SidebarNotebook.cpp` | 树构建、事件、打开/高亮、色点、标题树/折叠、搜索、持久化、自测 | **2465** |
| `src/core/gui/sidebar/notebook/NotebookRow.h` | 统一行 factory(notebook/section/page/heading)+ children 容器 | **57** |
| `src/core/gui/sidebar/notebook/NotebookRow.cpp` | 行卡片、缩进、badge/chevron/dot/glyph/row icon、sibling children/revealer | **191** |
| `src/core/gui/sidebar/notebook/NotebookColors.h` | 哈希派生、调色板、INI、对比度、共享 escaping | **79** |
| `src/core/gui/sidebar/notebook/NotebookColors.cpp` | FNV-1a、GPL 加载/过滤、覆写存储、对比度校正 | **463** |
| `src/core/gui/sidebar/notebook/NotebookUiState.h/.cpp` | P5 `notebook-ui.ini` 展开状态(复用 normalize+escape) | **38 + 141** |
| `ui/iconsColor-{light,dark}/.../xopp-sidebar-{notebook,section}.svg` | P5 新增 tab/行图标(每主题 2 个,共 4 个) | **5 + 4 lines** |
| `ui/iconsLucide-{light,dark}/.../xopp-sidebar-{notebook,section}.svg` | 同上(Lucide 主题) | **5 + 4 lines** |

### 修改

| 文件 | 改动 | 行数 |
|---|---|---|
| `src/core/gui/sidebar/Sidebar.cpp` | include + `initTabs()` 里 `addTab(std::make_unique<SidebarNotebook>(this->control));` | **+2** |
| `src/core/control/actions/ActionDatabase.cpp` | **P4/P6.3/A1**:三个 `GSimpleAction` + 快捷键 + 析构清理 + missing-target 非模态提示 + A1 测试 hook 调用 | **+114** |
| `ui/mainmenubar.xml` | **P4 放宽**:`Text Font...` 后三条菜单项(Heading 1/2/3) | **+14** |
| `src/core/control/jobs/AutosaveJob.cpp` | **A1 新增上游文件**:in-place 原文件 + `.xopp.bak` + sidecar 回落 + 测试 hook | **+136 / -38** |
| `src/core/control/Control.cpp` | **A3**:模式调度沿用既有 changed-document poll + focus-out | **+85 / -12** |
| `src/core/control/settings/Settings.h` | **A3**:`AutosaveMode` + accessors + 纯 decision function | **+20 / -4** |
| `src/core/control/settings/Settings.cpp` | **A3**:持久化/迁移/默认值 + decision function | **+62 / -15** |
| `src/core/gui/dialog/SettingsDialog.cpp` | **A3**:combo/spin 读写 + spinner 灰化 | **+23 / -13** |
| `ui/settings.glade` | **A3**:combo + seconds spinner + 修正 help | **+19 / -30** |
| `po/zh_CN.po` | **A3**:全部新 msgid 中文 | **+22 / 0** |
| `src/core/control/actions/ActionProperties.h` | 未改:新增 action 需要新 `Action` enum 值,而 `Action.enum.h` 不在本轮允许清单内,故直接在 `ActionDatabase.cpp` 注册 | **0** |
| `src/core/enums/Action.enum.h` | 未改(生成文件,不允许) | **0** |
| `src/core/CMakeLists.txt` | **不需要改**:`:4` 是 `file(GLOB_RECURSE xournalpp_sources *.cpp *.h)`,新增 `.cpp` 重跑 `configure.sh` 即被收入 | 0 |

> **P5(2026-12-05)**:P5 只新增文件(8 个 SVG + `NotebookUiState.h/.cpp`);当前上游基线见下方 A3 行。
>
> **P6.3/A1(2026-12-05)**:`ActionDatabase.cpp` 增至 **+114**,并新增 **`AutosaveJob.cpp` +136/-38**;A1 不在 `Control.cpp` 加 setter guard。
>
> **A3(2026-12-05)**:批准的 6 个上游文件均已有 diff,总计 **+231/-74 = net +157**;没有新上游文件。
> `Control.cpp` 不再是 0:它承载四模式调度与 focus-out。

---

## 3. P1:最小可编译骨架

`AbstractSidebarPage` 的**确切**抽象接口(已读 `AbstractSidebarPage.h`):

```cpp
virtual void enableSidebar() = 0;
virtual void disableSidebar() = 0;
virtual void layout() = 0;
virtual std::string getName() = 0;
virtual std::string getIconName() = 0;
virtual bool hasData() = 0;
virtual GtkWidget* getWidget() = 0;
virtual void setTmpDisabled(bool disabled);              // 有默认实现
virtual void selectPageNr(size_t page, size_t pdfPage);  // 有默认实现
```

最小子类:

```cpp
// SidebarNotebook.h
#pragma once
#include <string>

#include <gtk/gtk.h>

#include "gui/IconNameHelper.h"
#include "gui/sidebar/AbstractSidebarPage.h"

class SidebarNotebook: public AbstractSidebarPage {
public:
    explicit SidebarNotebook(Control* control);
    ~SidebarNotebook() override = default;

    void enableSidebar() override {}
    void disableSidebar() override {}
    void layout() override {}
    std::string getName() override { return _("Notebook"); }
    std::string getIconName() override { return this->iconNameHelper.iconName("sidebar-page-preview"); }
    bool hasData() override { return true; }   // 始终可见
    GtkWidget* getWidget() override { return root; }

private:
    GtkWidget* root = nullptr;
    IconNameHelper iconNameHelper;
};
```

```cpp
// SidebarNotebook.cpp
#include "SidebarNotebook.h"

#include "control/Control.h"
#include "util/i18n.h"

SidebarNotebook::SidebarNotebook(Control* control):
        AbstractSidebarPage(control), iconNameHelper(control->getSettings()) {
    root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(root), gtk_label_new("Notebook sidebar placeholder"));
    gtk_widget_show_all(root);
}
```

> **P1 已实现(2026-12-05)**:实际代码在 `src/core/gui/sidebar/notebook/SidebarNotebook.{h,cpp}`(45 + 39 行),
> 与本骨架等价;额外给占位 label 加了 `dim-label` CSS class 与 margin,方法定义移到 `.cpp`。
> `hasData()` 恒为 `true` 且位于 `initTabs()` 最前,所以启动时默认选中 Notebook 页(见 04)。

`Sidebar.cpp`:
```cpp
#include "gui/sidebar/notebook/SidebarNotebook.h"
...
addTab(std::make_unique<SidebarNotebook>(this->control));   // 放在 initTabs 最前
```

> ⚠️ **已验证(2026-12-05)**:`"xopp-page"` 在 1.3.8 图标集里**不存在**(只有 `xopp-page-add` / `-delete` / `-spinner` / `-annotated-next`),直接返回它会得到空白按钮。
> 正确做法:成员 `IconNameHelper`(`control->getSettings()` 构造),`iconName("xxx")` 会拼成 `xopp-xxx` 并回退到 stock 主题。P1–P4 借用 `"sidebar-page-preview"`;P5 已改为专用 `"sidebar-notebook"`,并在四个主题目录新增 SVG(新文件,不是上游 edit)。
> 若要专用图标,需新增 `xopp-sidebar-notebook.svg` 并同时补四套主题目录,否则暗色/亮色会缺图。

---

## 4. P2:文件树

> **控件选型已收敛(2026-12-05,依据 `07-ui-design.md` §4 与 01 D7)**:用 `GtkListBox` + `GtkRevealer`,
> **不用 `GtkTreeView` / `GtkTreeStore` / `GtkCellRendererPixbuf`**。07 §4 明确:圆角行、CSS transition、
> 行内复杂布局都是 ListBox 才做得到;我们的规模是「几百行」,手工展开/收起足够,不需要虚拟化。

- 控件:嵌套 `GtkListBox`;文件夹行 = `GtkBox`(chevron + 色点 + 文字),页面行 = `GtkBox`(文字,无 chevron/色点)
- 展开/收起:`GtkRevealer` + `GTK_REVEALER_TRANSITION_TYPE_SLIDE_DOWN`,展开 180 ms / 折叠 140 ms;展开状态只存内存(`std::set<std::string>`,键 = 绝对路径归一化)
- 扫描:逐层 `std::filesystem::directory_iterator`;跳过 `.` 开头;`*.xopp` 后缀大小写不敏感;每层按 `g_utf8_collate` 排序
- **页面任意深度(P2.5)**:`root/*.xopp` 与 `root/notebook/*.xopp` 都作为页面行、缩进 28 px(前者在外层列表,后者直接在 notebook 行下);`root/notebook/section/*.xopp` 缩进 42 px。当前文档在任一深度都会被定位/高亮
- **硬上限**:单个目录超过 500 项时 `g_warning` 并停止扫描该目录(不冻结 UI)
- 默认展开:首次建树时展开第一个 notebook + 它的第一个 section;之后沿用内存展开状态
- 双击(`GtkListBox` 的 `row-activated`)打开文件 ——**确切入口已确认**(`Control.h:101-103`):

```cpp
control->openFile(fs::path(path), [](bool ok) { /* 回调 */ }, 0, /*forceOpen=*/false);
```

- 当前文档高亮:行路径 → row 的 map;命中则 `gtk_list_box_select_row()`;`documentChanged(COMPLETE/CLEARED)` 重建树,`pageSelected` 只更新选中行
- 刷新按钮:底部 flat `view-refresh` 按钮,重建 ListBox(清空所有行后重扫)
- 行缩进:notebook 组 0 px、section 组 14 px、root/notebook 页面 28 px、section 页面 42 px

> **根目录口径(P2 2026-12-05)**:root 取**打开时**文档所在目录;在树里打开 root 内的页面时 root 保持不变
> (否则当前文档目录变成 section,树会塌掉、当前行也无法高亮);只有从外部打开 root 之外的文件才重设 root。
> 页面可出现在任意层级,包括 root 级 `.xopp`(P2 的漏洞,P2.5 已修复并验证高亮)。

---

## 5. P3:页内标题 + 按 y 跳转

### 扫描

```cpp
// P3 实装(2026-12-05):只扫当前页。字号区间 25..<27 / 19..<21 / 14..<16(H1/H2/H3)。
// 过滤:空/全空白、含 CR/LF、UTF-8 字符数 > 120。按 Text::getY() 排序。
for (const Layer* layer : page->getLayersView()) {
    for (const auto& e : layer->getElementsView()) {
        if (e->getType() != ELEMENT_TEXT) continue;
        const auto* t = static_cast<const Text*>(e);
        const int level = headingLevelForFontSize(t->getFontSize());
        if (level == 0) continue;
        const std::string& s = t->getText();
        if (s.empty() || s.find('\n') != std::string::npos || s.find('\r') != std::string::npos ||
            StringUtils::trim(s).empty() || g_utf8_strlen(s.c_str(), -1) > 120) continue;
        entries.push_back({t->getY(), level, s});
    }
}
std::sort(entries.begin(), entries.end(), [](auto& a, auto& b) { return a.y < b.y; });
```

> 行由同一个 `NotebookRow` factory 的 `Kind::Heading` 变体生成(缩进 28/42/56,字重 700/600/500);
> 标题区 header 为「This page」,无标题时显示 muted「No headings on this page」。

### 跳转

```cpp
auto* xournal = control->getWindow()->getXournal();
auto* layout = xournal->getLayout();
XojPageView* view = xournal->getViewFor(pageNo);
const double x = layout->getVisibleRect().x;   // 保持横向不动
layout->scrollAbs(x, view->getY() + t->getY() * xournal->getZoom());
```

`scrollAbs(double, double)` 与 Lua 的 `app.scrollToPos(x, y, false)` 是同一个函数(`Layout.h:61`)。

> ✅ **P1.5 已实测(见 04「滚动/跳转 → P1.5 实测」)**:y 是文档布局顶部起的绝对像素,
> 目标页内的 `Text::getY()` 必须先乘 zoom、再加该页视图的 `getY()`。
> 两个约束:① 目标接近文档末尾时会被 GtkAdjustment 夹到 `upper − pageSize`,无法精确到顶;
> ② `scrollAbs` 会按「可见面积最大页」间接改当前页 —— 目标页标题靠下时 current 可能变成下一页;
> P3 **不**强行恢复目标页:实测 zoom1.5 跳到页内靠下标题时 current 会变成下一页,这是 `scrollAbs` 的正常语义;只记一次日志,侧栏高亮跟随文档真实当前页。
> `Control` 没有 `setCurrentPage()`;P3 用 `control->firePageSelected(pageNo)`(与 XournalView 更新 currentPage 同一通知路径)再 `scrollAbs`。

### 实时刷新

`SidebarNotebook` 继承的 `DocumentListener` 已提供:`pageChanged`、`pageSelected`、`pageInserted`、
`pageDeleted`、`pageSizeChanged`、`documentChanged`。在 `pageSelected`/`pageChanged` 里重建当前页标题节点。

---

## 5.5 P2.5:自动配色(笔记本 / 分区)

> **实现口径已收敛到 `08-storage-decision.md` + 01 D6 修订(2026-12-05)**:
> 从「同层取未用色 + JSON 存全表」改为**路径稳定哈希派生 + GKeyFile 只存手动覆盖**。
> 本节旧写法(JSON、`GtkCellRendererPixbuf`、序号/首次分配)全部作废。

### 语义(对齐 OneNote)

| 层级 | 颜色归属 | 显示 |
|---|---|---|
| 笔记本 | 文件夹自己的颜色 | 行首色点 + 名称,略加粗 |
| 分区 | 文件夹自己的颜色 | 行首色点 |
| 页面 | 不单独存色、**不显示色点**(P2.5 不改页面图标) | 无 |

### 自动分配规则(08 §4.2,实现见 `NotebookColors`)

1. `slot = fnv1a64(normalizedRelativePath) % palette.size()`;默认色由路径**稳定哈希派生**,不落盘。
2. 同层撞色:用哈希的**下一段**做位移(`fnv1a64(path + "#" + attempt)`),直到与同层其它节点不同;位移结果同样不落盘。
3. 必须用**指定的 FNV-1a 64**,不能用 `std::hash`(不同标准库/版本不保证一致,升级编译器会整体变色)。
   FNV-1a 自己写十几行即可,零依赖。
4. **禁止**「序号 % N」:插入新分区会让后面整体变色;哈希对插入免疫。
5. 手动覆盖优先:覆盖项颜色固定;若覆盖色恰好是调色板色,该 slot 也标记为已用,派生兄弟不会撞到它。
6. **插入稳定性是 best-effort**:同层按显示顺序解析;新节点排序在已有节点之后时,已有颜色严格不变(已实测)。
   若新节点排到前面且与已有节点撞 slot,被撞者会位移 —— 这是 08 §2.4「separation is the guarantee;
   stability is best-effort」的直接结果,不能同时保证「同层不重色」和「任意插入都不动别人」。
7. 重命名/移动文件夹 = 新路径 = 新颜色(已知代价,见 08 §6);要保色需后续引入稳定 ID。
8. 右键菜单「Change color…」「Reset to automatic」:前者写一条手动覆盖,后者删除该覆盖。

### 调色板(P2.5 实际采用)

- 源:`install/share/xournalpp/palettes/xournalpp.gpl`,走现有 `Palette` 加载器(纯 C++,无 GTK 依赖)。
- **不调用** `parseErrorDialog()`:只 `try { Palette::load(); } catch (std::exception&)`,失败记日志并回退到内置调色板。
- GPL 原始 11 色含白/灰/黑;这些颜色经对比度校正后会趋同(白→深灰),不能当身份色,
  因此只取 **chroma ≥ 40** 的彩色项:实际 `palette.size()=8`(日志写 `chromatic 8/11`)。
  这是对 GPL 源的筛选,不是自造格式。
- 内置 fallback(10 色)仅当 GPL 不可用或彩色项 < 5 时使用。

### 色点渲染(07 §5.5,P2.5 实测)

- notebook 10 px、section 8 px;`GtkImage`(空内容)+ CSS `background-color` + `border-radius: 50%`,
  每个渲染色/尺寸一个 `GtkCssProvider` 类(`lw-dot-<hex>-<px>`,注册到 screen)。GTK3.24 实测可渲染。
- page 行**不画色点**。
- 对比度:背景色从 `GtkStyleContext` 的 `background-color` 读取(实测 light 主题 listbox = `#FFFFFF`);
  取不到/透明时按 dark/light 常量回退。**dark 主题先固定向白混 15%**(07 §5.5),之后两种主题都按需
  (每步 15%)继续调整直到 ≥ 3:1;存储/派生值不变。实测所有色点 contrast ≥ 3.43。
- `valign=CENTER`;10/8 px 小于文字行高,不改变文字基线。

### 存储(决策 D6 修订 + 08 §4,实现见 `NotebookColors`)

- **不改 `.xopp`**(沿用 D2);
- `<Settings::getSettingsFile().parent_path()>/notebook-colors.ini`(GKeyFile,与设置文件同目录);
- 单组 `[colors]`:键 = 相对根目录的 UTF-8 路径(`/` 分隔、Windows 下 ASCII 小写),值 = `#RRGGBB`;
- **只存手动改过的项**;默认色由哈希派生,不落盘;
- ⚠️ **对 08 的实现修正**:GLib 2.90 **没有** `g_key_file_escape_string()` / `g_key_file_unescape_string()`
  (08 原文记错)。实现改为最小百分号转义:`%`、`=`、CR/LF/TAB、首尾空格、行首 `#`/`;`;
  读写对称,UTF-8/中文路径保持可读。
- 原子写:同目录 `<file>.tmp` + `g_rename`;若 Windows 拒绝覆盖目标,回退 `g_file_set_contents`
  (GLib 内部同样先写临时文件);写失败只记日志,内存颜色保留;
- 「恢复自动」删除该键;文件为空时也保留 `[colors]` 组,避免下次加载报“无组”;
- 读不到/损坏 → 全部按派生色,只记日志(绝不弹窗)。

### 手动改色(P2.5)

- 仅文件夹行(notebook/section)响应右键(button 3);page 行不挂菜单。
- 「Change color…」打开 `GtkColorChooserDialog`(alpha 关闭),写入一条覆盖;「Reset to automatic」删除该条;
  两者立即 rebuild 生效。
- 对话框初值 = 该行**存储/派生色**(不是按主题校正后的显示色)。

---

## 6. CMake 变更:**不需要改任何 CMakeLists**

`src/core/CMakeLists.txt:4` 是:

```cmake
file(GLOB_RECURSE xournalpp_sources *.cpp *.h)
```

`src/CMakeLists.txt` 只负责 `add_executable(xournalpp ...)` 与链接 `xoj::core`,不列源文件。因此:

- 新增 `SidebarNotebook.cpp` 后,**重跑 `fork/scripts/configure.sh`**(glob 在 configure 阶段展开),再 `build.sh`;
- 只跑 `build.sh` 不会发现新文件,表现为「链接不到符号」或「标签没出现」,别误判成代码问题;
- 头文件同样由 glob 收集,无需登记。

---

## 7. 构建环境:必须用 UCRT64(重要)

官方 `readme/WindowsBuild.md` 说用 mingw64,并让你装 `mingw-w64-clang-x86_64-gtksourceview4` 和
`mingw-w64-x86_64-qpdf`。**实测这两个包在 mingw64 里都不存在**:

| 包 | mingw64 | clang64 | ucrt64 |
|---|---|---|---|
| `gtksourceview4` | ❌ | ✅ | ✅ |
| `qpdf` | ❌ | ✅ | ✅ |

而你安装的官方 1.3.8 的 `bin/` 里同时有 `libgtksourceview-4-0.dll` 和 `libqpdf30.dll`
—— 所以**官方版是 UCRT64(或 clang64)构建的**,文档已过时。混用 clang64 的库到 mingw64 程序里
在 ABI 上不成立(UCRT vs MSVCRT),因此:

**结论:整套依赖用 `mingw-w64-ucrt-x86_64-*` 前缀,编译时 PATH 只放 `/ucrt64/bin`。**

---

## 8. 验收标准

| # | 验收项 | 通过条件 |
|---|---|---|
| 1 | 侧栏出现新标签 | 左侧多一个图标按钮,点开是空面板 |
| 2 | 树正确 | 显示 笔记本/分区/页面 三层,顺序稳定 |
| 3 | 打开文件 | 双击 `.xopp` 后文档被替换(带"是否保存"提示) |
| 4 | 页内标题 | 当前文档的 26/20/15pt 文字出现在树里,缩进正确 |
| 5 | 跳转 | 点击标题后视口停在那个 y 附近(误差 < 半页) |
| 6 | 实时性 | 改字号或移动文字后再点一下,树内容跟着变 |
| 7 | 自动配色 | 新建/删除其它分区不会改变已有分区的派生色;重启后不变 |
| 8 | 配色持久化 | 手动改色写入配置目录下 `notebook-colors.ini`;删掉该文件后全部回落到哈希派生色 |

---

## 9. 风险登记

| 风险 | 影响 | 处置 |
|---|---|---|
| `scrollAbs` 坐标偏移语义 | 跳转位置不准 | ✅ P1.5 已实测:P3 用 `view->getY() + textY*zoom`,见 04;注意越界夹取与当前页副作用 |
| 字号判定误伤正文 | 目录里混入正文 | 三档精确匹配 + 长度/单行过滤;后续可加"前缀标记"作可选加固 |
| 打开新文件时未保存确认 | 数据丢失 | `Control::openFile` 传 `forceOpen=false`,沿用原生确认流程 |
| 新增 `.cpp` 后没重跑 configure | 新标签不出现/链接报错,误判为代码 bug | 固定流程 configure → build;文档已标注(GLOB 非 CONFIGURE_DEPENDS) |
| 配色键用路径,重命名后丢色 | 用户觉得"颜色乱跳" | 文档写明行为(08 §6);后续可换稳定 ID |
| GKeyFile 键名含 `=`、以空格结尾等极端路径 | 手动覆盖写坏/读不回 | 最小百分号转义(实现修正:GLib 无 `g_key_file_escape_string()`,见 §5.5);读写对称 |
| 上游更新冲突 | 维护成本 | 改动集中在 1 个新目录 + 1 行 `initTabs`,无 CMake 改动,rebase 成本低 |
