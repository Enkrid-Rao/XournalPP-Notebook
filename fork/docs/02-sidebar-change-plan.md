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

根目录:MVP 阶段直接用**当前文档所在目录**,零设置项;后续再加 `Settings::notebookRoot`。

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
| `src/CMakeLists.txt` | 源文件列表加入新 `.cpp` | +2 |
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
#include <gtk/gtk.h>
#include "gui/sidebar/AbstractSidebarPage.h"

class SidebarNotebook: public AbstractSidebarPage {
public:
    explicit SidebarNotebook(Control* control);
    ~SidebarNotebook() override = default;

    void enableSidebar() override {}
    void disableSidebar() override {}
    void layout() override {}
    std::string getName() override { return "Notebook"; }
    std::string getIconName() override { return "xopp-page"; }
    bool hasData() override { return true; }   // 始终可见
    GtkWidget* getWidget() override { return root; }

private:
    GtkWidget* root = nullptr;
};
```

```cpp
// SidebarNotebook.cpp
#include "SidebarNotebook.h"
#include "control/Control.h"

SidebarNotebook::SidebarNotebook(Control* control): AbstractSidebarPage(control) {
    root = gtk_box_new(GTK_ORIENTATION_VERTICAL, 0);
    gtk_box_append(GTK_BOX(root), gtk_label_new("Notebook sidebar placeholder"));
    gtk_widget_show_all(root);
}
```

`Sidebar.cpp`:
```cpp
#include "gui/sidebar/notebook/SidebarNotebook.h"
...
addTab(std::make_unique<SidebarNotebook>(this->control));   // 放在 initTabs 最前
```

> ⚠️ `getIconName()` 必须是主题里存在的图标名,否则按钮空白。先用 `"xopp-page"`(Xournal++ 自带图标集);列表见 `share/xournalpp/ui/iconsColor-light/`。

---

## 4. P2:文件树

- 控件:`GtkTreeStore` + `GtkTreeView`,列:`[图标|名称]`
- 扫描:`std::filesystem::recursive_directory_iterator`,层深 ≤ 3,过滤 `*.xopp`,跳过以 `.` 开头的
- 双击(`row-activated`)打开文件 ——**确切入口已确认**:

```cpp
// Control 的签名(来自 applib_openFile 的实现)
control->openFile(fs::path(path), [](bool ok) { /* 回调 */ }, scrollToPage - 1, /*forceOpen=*/false);
```

- 当前文档高亮:比较 `control->getDocument()->getFilepath()` 与节点路径
- 刷新按钮:重建 store(先 `gtk_tree_store_clear`)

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
control->getDocument()->lock();
control->setCurrentPage(pageNo);                    // 或控件层等价调用
control->getDocument()->unlock();
control->getWindow()->getLayout()->scrollAbs(x, t->getY());
```

`scrollAbs(double, double)` 与 Lua 的 `app.scrollToPos(x, y, false)` 是同一个函数(`Layout.h:61`)。

> ⚠️ **未验证点**:`scrollAbs` 的坐标原点与是否包含页面在滚动区中的偏移。P1 阶段加一个调试按钮,打印
> `scrollAbs` 之后实际可见的第一页/偏移,用第一页作为基准做一次校正即可。

### 实时刷新

`SidebarNotebook` 继承的 `DocumentListener` 已提供:`pageChanged`、`pageSelected`、`pageInserted`、
`pageDeleted`、`pageSizeChanged`、`documentChanged`。在 `pageSelected`/`pageChanged` 里重建当前页标题节点。

---

## 6. CMake 变更

在 `src/CMakeLists.txt` 的源文件列表中加:

```cmake
    core/gui/sidebar/notebook/SidebarNotebook.cpp
```

(只加 `.cpp`;头文件不必列出,除非项目显式要求。)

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

---

## 9. 风险登记

| 风险 | 影响 | 处置 |
|---|---|---|
| `scrollAbs` 坐标偏移语义 | 跳转位置不准 | P1 加调试输出实测校正 |
| 字号判定误伤正文 | 目录里混入正文 | 三档精确匹配 + 长度/单行过滤;后续可加"前缀标记"作可选加固 |
| 打开新文件时未保存确认 | 数据丢失 | `Control::openFile` 传 `forceOpen=false`,沿用原生确认流程 |
| 上游更新冲突 | 维护成本 | 改动集中在 1 个新目录 + 1 行 + 2 行 CMake,rebase 成本低 |
