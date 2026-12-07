# 已从源码确认的事实(以及未验证清单)

所有结论均来自 **v1.3.8 tag 源码** 或 **已安装二进制/文件**,不是猜测。
标 ⚠️ 的是需要运行时验证的。

## 侧栏

| 事实 | 出处 |
|---|---|
| 侧栏是标签页注册制:`addTab(std::make_unique<X>(control))` | `src/core/gui/sidebar/Sidebar.cpp:38-65` |
| 图标按钮/tooltip/显隐/宽度全自动生成 | 同上 `initTabs()` |
| `hasData()` 返回 false 时该标签自动隐藏 | `Sidebar::updateVisibleTabs()` |
| `AbstractSidebarPage` 纯虚函数:`enableSidebar/disableSidebar/layout/getName/getIconName/hasData/getWidget` | `AbstractSidebarPage.h` |
| 另有带默认实现的 `setTmpDisabled(bool)`、`selectPageNr(page, pdfPage)` | 同上 |
| 侧栏监听 `DocumentChangeType` 刷新 | `Sidebar::documentChanged` |
| 侧栏显隐动作 `win.show-sidebar`,加速键 **F12**(P9 起 **F12 已移除**,见 `10-notebook-dock-phase0.md`) | `ui/mainmenubar.xml`;`Control::setShowSidebar` |
| P9:notebook dock 不再是标签,`Control` 持有 `SidebarNotebook` 并把根 widget 交给 `MainWindow` 塞进同一个 `GtkPaned`;`win.notebook-dock` = **Ctrl+B** | `Control::initWindow`、`MainWindow::attachNotebookDock` |
| `updateVisibleTabs()` 选中**第一个** `hasData()` 为真的标签 → `addTab` 顺序决定默认页 | `Sidebar.cpp:119-133` |
| 本机 `%LOCALAPPDATA%\xournalpp\settings.xml` 存 `showSidebar=false`、`sidebarWidth=50`(GUI 验证前需打开/加宽侧栏) | 实测 2026-12-05 |

## 页面/图层/背景名

| 事实 | 出处 |
|---|---|
| 图层名可选写盘:`if (l->hasName()) layer->setAttrib("name", …)` | `SaveHandler.cpp:163-168` |
| **背景名对所有背景类型都写**(在类型分派之前调用) | `SaveHandler::visitPage` → `writeBackgroundName` |
| 背景名读盘 | `LoadHandler.cpp:354-357` |
| `getDocumentStructure()` 的 `layers[0].name` = 背景名;`layers[i].name` = 图层名 | `luapi_application.h:2464, 2476` |
| ⚠️ 但随包的 `.def.lua` 与头文件注释**都没写 `name` 字段**(实现有、文档无) | `luapi_application.def.lua` |
| 图层可见性**从不写盘** | `visitLayer` 只写 `name`;`LoadHandler` 不读 `visible` |
| `setCurrentLayerName` 无撤销、不置脏 | `LayerController.cpp:437-453` |
| `setLayerVisibility` 无撤销 | `LayerController.cpp:358-361` |
| 合并到下一层要求 `layerID >= 2` | `LayerController.cpp:293-299` |
| 图层改名对话框 `LAYER_RENAME` 未对背景层禁用 | `LayerController::updateActions` 未列它 |

## 滚动/跳转

| 事实 | 出处 |
|---|---|
| `Layout::scrollAbs(double x, double y)` / `scrollRelative` | `Layout.h:55, 61` |
| Lua `app.scrollToPos` 的 `relative` **默认为 true**(与 `scrollToPage` 相反) | `applib_scrollToPos` |
| `applib_scrollToPos(x,y,false)` → `layout->scrollAbs(x,y)`,与我们要走的路径同一个函数 | 同上 |
| ✅ `scrollAbs` 的 y 是**文档布局顶部起的绝对像素**(含页间距/上方页高),不是页内坐标;精确公式见下节 P1.5 | `Layout.cpp:382-389`;实测 2026-12-05 |

### P1.5 实测:`scrollAbs` 语义(2026-12-05,已关闭待验证 #1)

> 调试代码已删除;原始日志 `build/evidence/P1.5-scrollabs.log`。
> 测法:临时探针在 `SidebarNotebook` 内,用 4 页 612×792、每页含 y=60/300/700 文字的测试 `.xopp`,
> 在 zoom=1.0 与 1.5 下打印 `getVisibleRect()` / 各页视图坐标 / GtkAdjustment,再对多个目标调用 `scrollAbs`。

| 问题 | 结论 |
|---|---|
| Q1:y 的原点 | **文档布局顶部**(整份文档的滚动内容坐标),不是当前页顶部,也不是「相对滚动区」。证据:zoom1 下当前页已是 3 时 `scrollAbs(x,0)` → `vis.y=0`、`current=0`;`scrollAbs(x,817)` → `vis.y=817`,而 page[1].viewY 正是 817 |
| Q2:精确跳转公式 | `scrollAbs(x0, pageView(page)->getY() + text->getY() * zoom)`;实际值再被 GtkAdjustment 夹到 `[0, upper − pageSize]`。`pageView->getY()` 已是显示像素(含页间距、页上方总高度、上方页高);`zoom` = `XournalView::getZoom()`;`x0` 取当前水平调整量即可(不要跳横向) |
| Q3:是否改当前页 | `scrollAbs` **本身只设滚动条**(`Layout.cpp:382-389`),但纵向 value-changed → `Layout::verticalScrollChanged` → `updateVisibility()` → `Control::firePageSelected(可见面积最大的页)`(`Layout.cpp:55-60,87-137`、`Control.cpp:562-566`),所以**会间接改当前页,且不保证等于目标页** |

**公式出处**:`PageView.cpp:1126-1129`(`display = page * zoom`)、`PageView.cpp:1096-1100`(`viewX/viewY = dispX/dispY`)、`XournalView.cpp:645`(`getZoom`)、`Layout.cpp:382-389`(`scrollAbs`)。

**实测数字**(zoom=1.0 / 1.5):
- 页视图 y:zoom1 = `10, 817, 1624, 2431`;zoom1.5 = `10, 1213, 2416, 3619`(页高 792→1188,页间距恒 15)。
- page1 文本 y=60/300/700 → zoom1 目标 `817+60=877`、`817+300=1117`、`817+700=1517`,实际值逐一相等,`screenOffset=0`;
  zoom1.5 目标 `1213+90=1303`、`1213+450=1663`、`1213+1050=2263`,同样相等,`screenOffset=0`。
- 越界:zoom1.5 目标 5817 → 实际 **3438 = upper 4817 − pageSize 1379**,即夹取规则。
- 当前页副作用:zoom1 下目标 page1 的 y=300 时 `current=2` —— 视口内 page2 可见面积更大;回到 0 后 `current=0`。

## 打开文件

| 事实 | 出处 |
|---|---|
| `Control::openFile(fs::path, callback<bool>, int scrollToPage, bool forceOpen=false)` | `Control.h:101-103`;实现 `Control.cpp:1709-1722` |

## 构建(2026-12-05 新增)

| 事实 | 出处 |
|---|---|
| core 源码是 **glob 收集**:`file(GLOB_RECURSE xournalpp_sources *.cpp *.h)` | `src/core/CMakeLists.txt:4` |
| `src/CMakeLists.txt` 只 `add_executable(xournalpp exe/Xournalpp.cpp)`,**不列 core 源文件** | `src/CMakeLists.txt:89` |
| 因此新增 `.cpp` **不需要改 CMake**,但必须**重跑 configure**(glob 在 configure 阶段展开,非 `CONFIGURE_DEPENDS`) | 同上 |
| 安装布局必须 `cmake --install build --prefix install`,构建树直接跑缺 `ui/toolbar.ini` | `docs/05-progress.md` P0 记录 |

## 图标(2026-12-05 新增)

| 事实 | 出处 |
|---|---|
| `IconNameHelper::iconName(s)` → `"xopp-" + s`,若设置允许 stock 且主题有该 stock 图标则用 stock 名 | `gui/IconNameHelper.cpp:11-17` |
| 侧栏现有标签通过成员初始化:`iconNameHelper(control->getSettings())` | `previews/page/SidebarPreviewPages.cpp:25-26` |
| `xopp-page.svg` **不存在**(只有 `xopp-page-add/-delete/-spinner/-annotated-next`) | `ui/iconsColor-*/hicolor/scalable/actions/` |
| `xopp-sidebar-page-preview.svg` 在 4 套主题(iconsColor/iconsLucide × light/dark)均存在,可作为 P1 的临时图标 | 同上 |
| 新增专用图标需同时补 4 套主题目录,否则某一主题下空白 | 同上 |

## 配置目录(2026-12-05 新增)

| 事实 | 出处 |
|---|---|
| `Settings::getSettingsFile()` 返回设置文件路径,其 `parent_path()` 即配置目录(配色 `notebook-colors.ini` 放这里) | `control/settings/Settings.h:615` |

## P1 运行时(2026-12-05)

| 事实 | 证据 |
|---|---|
| 空 `SidebarNotebook` 标签出现在侧栏,且因 `hasData()==true` 且排第一而**默认选中** | 截图 `build/evidence/P1-notebook-tab.png`(5 个标签,第 1 个面板显示 `Notebook sidebar placeholder`) |
| 启动日志无 `Missing` 资源文件告警;唯一告警是已知 mingw locale 问题 | `build/evidence/P1-run.log` |
| 新增 `.cpp` 重跑 configure 后被 glob 收录,无需改 CMake | 构建日志 `[2/10] .../notebook/SidebarNotebook.cpp.obj` |
| `sidebar-page-preview` 图标在四套主题下均可复用为临时标签图标 | P1 截图;图标文件见 04「图标」节 |

## P2 文件树(2026-12-05)

| 事实 | 证据 |
|---|---|
| `GtkListBox` + `GtkRevealer` 三级方案在 GTK3.24 可用;但 `gtk_list_box_remove`、`gtk_button_set_child`、`gtk_revealer_set_child` **不存在** | `/ucrt64/include/gtk-3.0/gtk/gtklistbox.h`(无 remove)、`gtkbutton.h`、`gtkrevealer.h`;用 `gtk_container_remove/add` + `gtk4_helper` 的 `gtk_list_box_append` / `gtk_list_box_row_set_child` |
| 当前文档目录为 root 时,三级树能正确显示 `notebook/section/page`;默认展开首 notebook + 首 section | 截图 `build/evidence/P2-notebook-tree.png`(数字电路 → 组合逻辑 → mux.xopp;汇编语言折叠) |
| 启动日志无 `Missing` 资源告警;仅已知 locale 警告 + 测试文档自身缺 `style` 属性的 `Parser: attribute style not found!` | `build/evidence/P2-run.log` |
| 直接位于 root 下的当前文档在 P2 不可见 —— **P2.5 已修复**:现在作为页面行出现在外层列表(缩进 28 px)并可高亮 | 日志 `XOPP-NOTEBOOK: highlighted current page`;截图 `P2.5-colors.png` |
| 树内打开 root 内页面后 root 保持不变,重建后当前页行可被选中(逻辑已实现,**交互待人工**) | 代码 `SidebarNotebook::rebuild()`;选中用 `gtk_list_box_select_row` |

## P2.5 颜色与覆盖(2026-12-05)

| 事实 | 证据 |
|---|---|
| 路径派生稳定:无 INI 连续两次启动,文件夹颜色逐项相同 | `build/evidence/P2.5-verification.log` RUN1/RUN2(`数字电路=#002E99`、`组合逻辑=#ED5353`、`第1-3章=#FFA154` …) |
| 同层分离:3 个 section 兄弟色互不相同 | RUN3:`第1-3章=#FFA154`、`第4章=#FFE16B`、`第9章=#3A9104` |
| 插入稳定:新增 `第9章` 后所有已有文件夹颜色不变 | RUN1→RUN3 逐项比较全部相等 |
| 覆盖写读:写入后 INI 仅一条,重启后保留且其它仍派生 | RUN4/RUN5;`build/evidence/P2.5-colors-ini.txt`(131 B) |
| Reset:删除条目后文件夹回到派生色,INI 保留空 `[colors]` | RUN6:INI 98 B;`组合逻辑` 从 `#123456` 回到 `#ED5353` |
| `temp + g_rename` 覆盖已有 INI 在 Windows 成功(未触发 fallback) | RUN6 日志无 `atomic rename ... failed` |
| 对比度:所有色点渲染色对背景 ≥ 3.43:1(light 主题 listbox 背景实测 `#FFFFFF`);dark 主题固定先提亮 15% 为渲染层,本次未做实机 dark 截图 | RUN1 日志 `contrast=...` 行;`NotebookColors::adjustForTheme` |
| `GtkImage`(空内容)+ CSS `background-color`/`border-radius` 在 GTK3.24 可渲染 | 截图 `build/evidence/P2.5-colors.png` |
| GPL 调色板 11 色过滤白/灰/黑后使用 8 色;从不调用 `parseErrorDialog()` | 日志 `palette source="...xournalpp.gpl (chromatic 8/11)" size=8` |
| GLib 2.90 **没有** `g_key_file_escape_string()/unescape`;改用最小百分号转义 | `/ucrt64/include/glib-2.0/glib/gkeyfile.h`;02 §5.5 |
| root 级 `.xopp` 现在可见且为当前文档时高亮 | 日志 `highlighted current page "...current.xopp"`;截图 |

## P3 页内标题(2026-12-05)

| 事实 | 证据 |
|---|---|
| 标题只看字号:25≤size<27 → H1,19≤size<21 → H2,14≤size<16 → H3 | 代码 `headingLevelForFontSize()`;测试文档 26/20/15 全部识别,12pt 正文被过滤 |
| 只扫当前页;过滤空/全空白、CR/LF 多行、UTF-8 字符数 > 120 | `refreshHeadings()`;测试 fixture page0 仅 12pt → empty state PASS |
| 标题行复用同一个 `NotebookRow` factory(Kind::Heading),缩进 28/42/56,字重 700/600/500 | 截图 `build/evidence/P3-headings.png` |
| 跳转目标 = `pageView->getY() + textY * zoom`,再被 adjustment 夹取 | self-test:zoom1 targetY=897 actualY=897;zoom1.5 targetY=2113 actualY=2113 |
| `Control` 没有 `setCurrentPage()`;用 `control->firePageSelected(pageNo)` 更新 currentPage(与 XournalView 同一通知路径)再 scrollAbs | `Control.h:232-233`;`XournalView::pageSelected` |
| scrollAbs 的当前页副作用可复现:zoom1.5 跳 page1 的 y=600 → currentPage=2(邻居),代码只记一次日志、不强行拉回 | `XOPP-HEADINGS: scroll side effect` |
| 刷新:pageSelected / pageChanged / documentChanged 重建 / 手动刷新 / 每次树重建后 | `refreshHeadings()` 调用点;self-test refresh PASS |
| `XOPP_NOTEBOOK_SELFTEST=all` 8/8 PASS | `build/evidence/P3-selftest.log` |
## P4 标题动作(2026-12-05)

| 事实 | 证据 |
|---|---|
| `Control::fontChanged(XojFont)` 是字体对话框的同一路径:对当前 `EditSelection` 加 `sel->setFont()` undo 动作,对打开的 `TextEditor` 调 `editor->setFont()`,并更新默认工具字体 | `Control.cpp:2503-2515`;self-test `apply-heading-2` PASS,undoable=yes |
| `XojFont` 只含 name + size,不能表达字重/颜色 | `model/Font.h`;因此三个 action 只设字号 26/20/15 |
| Action 系统按 `Action` enum 索引,新增 action 需要 `Action.enum.h`;本轮允许清单不含该生成文件 | `ActionDatabase.h` / `Action.enum.h`;改用 `ActionDatabase.cpp` 内 `GSimpleAction` 注册 |
| `Ctrl+Alt+1/2/3` 在 `ActionProperties.h` 与 `mainmenubar.xml` 中均未被占用 | grep `Alt` 无匹配;菜单截图显示三个快捷键 |
| 无选中/无编辑器时执行 action 不崩溃、不改文档页数,只更新默认工具字号 | self-test `heading-actions-no-target` PASS:pages=4, defaultFontSize=15 |
| 一页 26/20/15 三种标题同时存在时,outline 按 y 顺序列出 H1/H2/H3 | self-test `outline-h1h2h3` PASS:levels=1,2,3 |
## 插件系统(旧的插件路线留档)

| 事实 | 出处 |
|---|---|
| 运行时是 **Lua 5.5**,`luaL_openlibs` → `io/os/debug` 可用 | `Plugin.cpp:241-244` |
| `registerUi` 必须在 `initUi` 内调用,否则抛错 | `luapi_application.h:457` |
| 键名是 `toolbarId`(文档里的 `toolbarID` 是笔误) | `luapi_application.h:473` |
| 空 `menu` 也会注册一个**空白菜单行**(不判空) | `Plugin::registerMenu` + `populateMenuSection` |
| `setPlaceholderValue` 对未注册 id 有边界检查,不会崩 | `Plugin.cpp:354-365` |
| 插件目录 = 配置目录下 `plugins/`,启动时自动创建 | `PluginController.cpp:109` |
| 二进制中确认存在:v3.8 的 12 个 `layer-*` action、`setCurrentLayerName` 等 | 二进制字符串扫描 |

## ⚠️ 待验证清单

| # | 问题 | 怎么验 | 影响 |
|---|---|---|---|
| 1 | ✅ **已验证** `scrollAbs` 坐标系与跳转公式 | **2026-12-05 已关闭**:`y = pageView->getY() + textY*zoom`,y 从文档布局顶部起;见「滚动/跳转 → P1.5 实测」,`Layout.cpp:382-389` / `PageView.cpp:1126-1129` | 已关闭(P3 可直接按公式实现) |
| 2 | 对**背景层**触发 `layer-rename` 是否改名成功 | GUI:选中 Background → 图层 → 重命名 | 旧插件的输入方案(已不关键) |
| 3 | 中文图层名/标题往返是否完好 | 存盘→重开 | 编码 |
| 4 | LuaGObject 能否从插件加载(自定义 GTK 面板) | 插件菜单「诊断:GTK 面板」 | 仅影响插件路线,已放弃 |
| 5 | 运行中执行 `xournalpp file.xopp` 是转交现有窗口还是新进程 | 实测 | 外部启动器体验 |
## 自动保存(A1/A3/A4 实测,2026-12-05/06)

| 事实 | 证据 |
|---|---|
| 定时器:A4 起 ON_CHANGE 不再靠 poll,改为 `undoRedoChanged()` 事件驱动 + 5 s 页刷新 poll;AFTER_DELAY **1 s**、其它 5 s | `Control.cpp::enableAutosave`;A4 日志 `schedule mode=on-change poll=5s throttle=300ms` |
| 未命名文档 sidecar 路径 `Util::getAutosaveFilepath()` = `getCacheSubfolder("autosaves")/<pid>.xopp` | `PathUtil.cpp:324-327`;A1 实测路径 `...INetCache/xournalpp/autosaves/<pid>.xopp` |
| `deleteLastAutosaveFile()` 实际调用点只有 `Control` 析构(`Control.cpp`)和 `setLastAutosaveFile()` 替换旧文件时;**当前源码没有“正常保存后”调用** | grep 全仓;09 旧文这句话已过期 |
| `safeRenameFile` 先 `fs::remove(to)` 再 `rename`,失败则 copy+delete;只读目标会在 copy 阶段抛 Permission denied | `PathUtil.cpp:455-476`;A1 只读实测 |
| 就地保存成功后 `documentSaved()` 清 modified flag;`documentAutosaved()` 仍在开头记录 autosave undo | `UndoRedoHandler.cpp:223-229`;A1 日志 |
| A1 in-place 成功后不调用 `setLastAutosaveFile(docPath)`,硬关闭回归测试文件仍在 | 自测日志/文件检查;见 09 §6 |
| A1 测试 hook `XOPP_AUTOSAVE_SELFTEST=run` 排一个 job | `AutosaveJob.cpp`;A1 日志 `queued one AutosaveJob` |
| A3 新 key:`autosaveMode`(0..3)+ `autosaveDelay`(1..600 秒);旧 key 只用于一次迁移后被删除 | `settings.xml` A3 实测;迁移日志 `mode=after-delay delay=180s` |
| A4 新 key:`autosaveOnChangeDelayMs`(50..10000 ms,默认 300;UI 0.1..10.0 秒);缺省不迁移 | A4 settings.xml 实测 |
| A3 决策函数是纯函数:`Settings::autosaveShouldWrite(...)`;A4 新增 `Settings::autosaveOnChangeShouldWrite(modified,writeQueued,msSinceWrite,intervalMs)`;selftest 矩阵不依赖 wall clock | `Settings.cpp`;`autosave-mode-matrix` PASS |
| A4 ON_CHANGE hook:`Control::undoRedoChanged()` → `scheduleOnChangeAutosave()`;实际入队经 `g_idle_add`,避开 selection action 把元素暂时从 page 摘下的中间态 | `Control.cpp`;A4 回归:selection 改字号后落盘仍含该 text |
| A4 选区守卫:`setClipboardHandlerSelection()` 维护 `atomic<bool>`;`AutosaveJob::run()` 开头 `isAutosaveSnapshotSafe()`,选区在则 skip(日志 `reason=selection-active`),清选区后由同一 hook 补调度 | `Control.cpp`、`AutosaveJob.cpp`;A4 `XOPP_A3_HOLD_SELECTION_MS=1500` 实测 skip→补写 |
| `AutosaveJob::afterRun()` 现在成功也回调(经 lifetime token 防 Control 已析构);用于释放 in-flight 槽 | `AutosaveJob.cpp`;A4 日志 `in-place success` 后无重复写 |
| A3/A4 每次 write 打印 `XOPP-AUTOSAVE: mode=... action=... reason=...`;写盘仍是 A1 的 `AutosaveJob` | A3/A4 日志 |

## 阅读位置(P18 实测,2026-12-06)

| 事实 | 证据 |
|---|---|
| metadata 目录 = `<state dir>/xournalpp/metadata`;Windows 上 state dir == data dir,`XDG_DATA_HOME` 可隔离 | `PathUtil.cpp:358-393`;P18 隔离测试 `D:\Temp\xopp-a5\data\xournalpp\metadata` |
| 上游 `fileLoaded()` 已有「metadata.page 恢复」,但 `scrollToPage>=0` 会覆盖它;侧栏 `openPage()` 原传 0 → 永远第 1 页 | `Control.cpp:1995-2002`;P18 日志 `restore page=20 current=20` |
| metadata 格式新增可选 `scroll_x=` / `scroll_y=`(文档单位,页左上→视口左上);旧 4 行文件仍解析、scroll=0 | `MetadataManager.cpp`;`P18-old-metadata.log` page=5 通过 |
| 页内偏移 = `(Layout::getVisibleRect().x/y - XojPageView::getX()/getY()) / zoom`,clamp 到页宽/页高 | `Control::getViewportPageOffset()`;`P18-restore.log` `restore ... abs=(17,57541)` |
| 恢复路径:`scrollToPage(page)` → `Layout::scrollAbs(pageLeft + scrollX*zoom, pageTop + scrollY*zoom)`;演示模式下 scrollAbs 无效 | `Control::loadMetadataCallback()`;P18 实测 200% + page 21 |
| 位置只在 `Control::close()` / 切换文档时写盘;页号变化时只更新内存 metadata | `Control.cpp:2387-2397`;`P18-restore.log` `store page=20 scroll=(0.0,100.0)` |
| 侧栏点击当前已打开页面会直接返回(不重载、不重置位置) | `SidebarNotebook::openPage()`;P18 代码审查 |
| 自检 `select-demo` 可走「侧栏行 → openPage → openFile(-1)」真实路径 | `SidebarNotebook.cpp`;`P18-restore.log` |

## 自动保存性能(P19 诊断,2026-12-06)

| 事实 | 证据 |
|---|---|
| 每次 autosave 全量重建 XML + gzip,耗时随文档线性增长:XML 1.1 MB ≈ 80–103 ms;XML 4.3 MB ≈ **354–468 ms** | `build/evidence/DIAG-autosave-*.log`;`fork/diagnostics/probe-*.log` |
| `prepareSave` 持 `doc->lock_shared()` 仅 0.6–6.6 ms;排它锁 `updateDocumentInfo` <1 ms,锁等待 0 次(>20 ms) | 同上;说明 UI 不是被文档锁直接卡住 |
| 4.3 MB XML 用 zlib level 6 单次压缩 40 ms、level 1 17 ms;C++ 侧 saveTo 354–468 ms 的大头是逐节点 `gzwrite` 小调用 | Python zlib 基准 + `XmlNode::writeOut` 实现 |
| `XournalScheduler` 只有 1 个工作线程;autosave 运行 366–481 ms 期间 Render/Preview 任务排队等待 **130–470 ms** | `Scheduler.cpp` 单线程;`job type=2/1 waited ...` 日志 |
| 每次保存写 temp + 整文件拷贝 `.bak` + rename 三个文件事件 | `AutosaveJob::writeTo` |
| 页末 `emptyLastPageAppend=onDrawOfLastPage` 会在最后页画一笔后追加新页,但 `automatedInsertion=true` → **不滚动**(`shouldScrollToPage=false`) | `PageBackgroundChangeController.cpp:333`;`probe-onDrawAppend.log` |
| 用户设置 `eagerPageCleanup=true`、`pdfPageCacheSize=10`;页面 buffer 缺失时 UI 显示 `Loading...` 并等 RenderJob | `settings.xml`;`PageView.cpp::drawLoadingPage` |
| 本机合成输入下 autosave 期间无主线程 stall(全程仅启动 1 次 166 ms);「断笔/污渍」需用户侧诊断日志确认 OS/驱动停顿 | `probe-bigdoc.log` |

## 持久化内核 M0(P20,2026-12-06 实测)

| 事实 | 证据 |
|---|---|
| 自动保存已从 `XournalScheduler` 迁到独立 `PersistenceService` 线程;渲染线程不再执行写盘 | `PersistenceService.cpp`;`fork/diagnostics/m0-persistence-thread.log` 中无 autosave 型 scheduler job |
| `GzOutputStream` 256 KiB 缓冲 + gzip level 1:4.3 MB XML 保存 366–481 ms → **275–284 ms** | `OutputStream.cpp`;`P20-M0-autosave.log` |
| Windows 用 `ReplaceFileW(temp,target,bak)` 原子替换;旧路径 `copy_file` 整文件拷贝已移除 | `PathUtil.cpp::safeReplaceFileWithBackup`;`.bak` = 上一代,主文件 gzip 有效 |
| `Control::saveMutex` 串行化自动 autosave 与手动 `SaveJob`,两条线程不会同时写同一文件 | `SaveJob.cpp`、`AutosaveJob.cpp` |
| 换文档时 `PersistenceService::clearPending()` 丢弃未运行任务;关闭时 stop+join | `Control::closeDocument/destructor` |
| M0 只是基础设施层:单次仍全量、无崩溃日志;O(变化)+恢复在 M1 | `14-persistence-architecture.md` §0.1 |

## 持久化日志 M1(P20,2026-12-07 实测)

| 事实 | 证据 |
|---|---|
| journal 位于 `<state>/xournalpp/journals/<sha256(规范化文档路径)>.journal`;头绑定基准 `.xopp` 的 SHA-256,记录含 CRC32/seq/pageIndex | `JournalManager.cpp`;`run3.err` |
| 每次撤销栈变化写一次页快照(整页 XML,普通页约 1.1 MB);同一时刻最多一个 flush,连续改动合并 | `markPage/flush`;日志 `journal wrote N page snapshot(s)` |
| 进程在快照后、`.xopp` 替换前被杀:重新打开恢复该页,标题为已修改;检查点后笔数 861→862 | `D:\Temp\xopp-journal*` 手工/合成测试 |
| 检查点完成后再次崩溃:新基准 + 新日志恢复,页笔数正确 | 同上 |
| 相对路径打开、绝对路径恢复命中同一日志(路径规范化) | `journal2/3` 测试 |
| 陈旧/伪造日志(SHA-256 不匹配)被删除,不套用旧改动 | `run3.err` 无 recovery,日志重建 |
| 正常关闭删除日志;结构变化(插入页)删除日志并排队检查点,文件页数 +1 | `journal4` 测试 |
| ON_CHANGE 现在每次改动先写 journal,空闲 2 s/8 MiB/30 s 才做全量检查点 | `Control::scheduleOnChangeAutosave` |
| `all` selftest 26/26(启用 journal + ON_CHANGE) | `selftest2.err` |
