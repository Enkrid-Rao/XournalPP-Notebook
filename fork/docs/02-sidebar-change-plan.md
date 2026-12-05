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

| 文件 | 作用 | 预估行数 |
|---|---|---|
| `src/core/gui/sidebar/notebook/SidebarNotebook.h` | 侧栏标签类声明 | ~60 |
| `src/core/gui/sidebar/notebook/SidebarNotebook.cpp` | 树构建、事件、跳转 | ~350 |
| `src/core/gui/sidebar/notebook/HeadingModel.h/.cpp`(可选) | 标题扫描/分级,可单测 | ~120 |

### 修改

| 文件 | 改动 | 行数 |
|---|---|---|
| `src/core/gui/sidebar/Sidebar.cpp` | `initTabs()` 里 `addTab(std::make_unique<SidebarNotebook>(this->control));` | +1 |
| `src/core/CMakeLists.txt` | **不需要改**:`:4` 是 `file(GLOB_RECURSE xournalpp_sources *.cpp *.h)`,新增 `.cpp` 重跑 `configure.sh` 即被收入 | 0 |
| `src/core/control/settings/Settings.*` | (P4,可选)记住根目录 | ~30 |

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
> 正确做法:成员 `IconNameHelper`(`control->getSettings()` 构造),`iconName("xxx")` 会拼成 `xopp-xxx` 并回退到 stock 主题;`"sidebar-page-preview"` 对应的 `xopp-sidebar-page-preview.svg` 已确认在 `ui/iconsColor-{light,dark}` 与 `ui/iconsLucide-{light,dark}` 四套里都存在,可直接复用。
> 若要专用图标,需新增 `xopp-sidebar-notebook.svg` 并同时补四套主题目录,否则暗色/亮色会缺图。

---

## 4. P2:文件树

> **控件选型已收敛(2026-12-05,依据 `07-ui-design.md` §4 与 01 D7)**:用 `GtkListBox` + `GtkRevealer`,
> **不用 `GtkTreeView` / `GtkTreeStore` / `GtkCellRendererPixbuf`**。07 §4 明确:圆角行、CSS transition、
> 行内复杂布局都是 ListBox 才做得到;我们的规模是「几百行」,手工展开/收起足够,不需要虚拟化。

- 控件:三级嵌套 `GtkListBox`;文件夹行 = `GtkBox`(chevron + 文字,chevron 是唯一图标),页面行 = `GtkBox`(文字);**无色点**(P2.5)
- 展开/收起:`GtkRevealer` + `GTK_REVEALER_TRANSITION_TYPE_SLIDE_DOWN`,展开 180 ms / 折叠 140 ms;展开状态只存内存(`std::set<std::string>`,键 = 绝对路径归一化)
- 扫描:逐层 `std::filesystem::directory_iterator`,深度 3;跳过 `.` 开头;`*.xopp` 后缀大小写不敏感;每层按 `g_utf8_collate` 排序
- **硬上限**:单个目录超过 500 项时 `g_warning` 并停止扫描该目录(不冻结 UI)
- 默认展开:首次建树时展开第一个 notebook + 它的第一个 section(保证一打开就能看到三级);之后沿用内存展开状态
- 双击(`GtkListBox` 的 `row-activated`)打开文件 ——**确切入口已确认**(`Control.h:101-103`):

```cpp
control->openFile(fs::path(path), [](bool ok) { /* 回调 */ }, 0, /*forceOpen=*/false);
```

- 当前文档高亮:行路径 → row 的 map;命中则 `gtk_list_box_select_row()`;`documentChanged(COMPLETE/CLEARED)` 重建树,`pageSelected` 只更新选中行
- 刷新按钮:底部 flat `view-refresh` 按钮,重建 ListBox(清空所有行后重扫)
- 行缩进按 07 §1.3(0 / 14 / 28 px);字重与色点留到 P2.5/P5

> **根目录口径(P2 2026-12-05)**:root 取**打开时**文档所在目录;在树里打开 root 内的页面时 root 保持不变
> (否则当前文档目录变成 section,树会塌掉、当前行也无法高亮);只有从外部打开 root 之外的文件才重设 root。
> 由此可推出一个 MVP 限制:**直接放在 root 下的 `.xopp` 不是页面行**(页面只出现在 `root/notebook/section/` 第三级),
> 所以本机 `Documents/汇编.xopp` 这种布局不会出现当前文档行;要看到/高亮页面,需按三级目录组织。

---

## 5. P3:页内标题 + 按 y 跳转

### 扫描

```cpp
for (const Layer* layer : page->getLayersView()) {
    for (const auto& e : layer->getElementsView()) {
        if (e->getType() != ELEMENT_TEXT) continue;
        const auto* t = static_cast<const Text*>(e.get());
        const double size = t->getFontSize();
        int level = HeadingModel::levelForSize(size);   // 26→1, 20→2, 15→3, else 0
        if (level == 0) continue;
        std::string s = t->getText();
        if (s.empty() || s.size() > 120 || s.find('\n') != std::string::npos) continue;
        headings.push_back({level, t->getY(), s});
    }
}
std::sort(headings.begin(), headings.end(),
          [](auto& a, auto& b) { return a.y < b.y; });
```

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
> P3 若要求「当前页仍是目标页」,需要在跳转后另行保持/恢复页码(API 待 P3 确认,不要凭空发明)。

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
| 页面 | 不单独存色,**继承所属分区** | 图标着色弱化,不抢视觉 |

### 自动分配规则(08 §4.2)

1. `slot = fnv1a64(normalizedRelativePath) % palette.size()`;默认色由路径**稳定哈希派生**,不落盘。
2. 同层撞色:用哈希的**下一段**做位移,直到与同层其它节点不同;位移结果同样不落盘。
3. 必须用**指定的 FNV-1a 64**,不能用 `std::hash`(不同标准库/版本不保证一致,升级编译器会整体变色)。
   FNV-1a 自己写十几行即可,零依赖。
4. **禁止**「序号 % N」:插入新分区会让后面整体变色;哈希对插入免疫。
5. 重命名/移动文件夹 = 新路径 = 新颜色(已知代价,见 08 §6);要保色需后续引入稳定 ID。
6. 右键菜单「更改颜色」「重新自动配色(本层)」:前者写一条手动覆盖,后者删除该覆盖。
7. 色点用 **`GtkImage` + CSS `border-radius: 50%`**(07 §5.5),不用 `GtkCellRendererPixbuf`;
   深色主题下亮度提 15% **仅用于渲染**,不改存储值;对比度 ≥ 3:1。

### 调色板

- 优先复用 `palettes/*.gpl`(`xournal.gpl` / `xournalpp.gpl`),保证与笔色一致;
- 若饱和度过高不适合做色标,在 `fork/` 下自带 `notebook-palette.gpl`(柔和色),并在 README 说明理由;
- 解析走现有 `.gpl` 读取逻辑,不要自造格式。
- ⚠️ `ColorPalette`(`toolbarMenubar/model/`)有 `parseErrorDialog()`,解析失败可能弹窗(06 §1)。
  **决定:复用它但绕过该弹窗**——失败只记日志并回退到内置柔和色,不让配色解析错误阻塞界面。

### 存储(决策 D6 修订 + 08 §4)

- **不改 `.xopp`**(沿用 D2);
- `<Settings::getSettingsFile().parent_path()>/notebook-colors.ini`(GKeyFile,与设置文件同目录);
- 单组 `[colors]`:键 = 相对根目录的路径(`/` 分隔、Windows 大小写归一),值 = `#RRGGBB`;
- **只存手动改过的项**;默认色由哈希派生,不落盘。写入前 `g_key_file_escape_string`,读取时反转义;
- 「恢复自动」= 删除该键;读不到文件/解析失败 → 全部按派生色,只记日志(不弹窗);
- 写盘失败不能影响侧栏显示:内存里先有颜色,落盘失败只记日志。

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
| GKeyFile 键名含 `=`、以空格结尾等极端路径 | 手动覆盖写坏/读不回 | 写入前 `g_key_file_escape_string`,读取时反转义;路径本身不含换行 |
| 上游更新冲突 | 维护成本 | 改动集中在 1 个新目录 + 1 行 `initTabs`,无 CMake 改动,rebase 成本低 |
