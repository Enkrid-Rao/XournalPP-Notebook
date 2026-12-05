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
| 侧栏显隐动作 `win.show-sidebar`,加速键 **F12** | `ui/mainmenubar.xml:210-212`;`Control::setShowSidebar` `Control.cpp:640-651` |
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
| ⚠️ `scrollAbs` 的坐标原点、是否包含页面偏移 —— **未验证**,P1 加调试输出实测 | — |

## 打开文件

| 事实 | 出处 |
|---|---|
| `Control::openFile(fs::path, callback<bool>, int scrollToPage, bool forceOpen)` | `applib_openFile` 实现 |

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
| 1 | `scrollAbs` 的坐标系与页面偏移 | P1 加调试按钮,打印滚动后可见页/偏移 | 跳转准不准 |
| 2 | 对**背景层**触发 `layer-rename` 是否改名成功 | GUI:选中 Background → 图层 → 重命名 | 旧插件的输入方案(已不关键) |
| 3 | 中文图层名/标题往返是否完好 | 存盘→重开 | 编码 |
| 4 | LuaGObject 能否从插件加载(自定义 GTK 面板) | 插件菜单「诊断:GTK 面板」 | 仅影响插件路线,已放弃 |
| 5 | 运行中执行 `xournalpp file.xopp` 是转交现有窗口还是新进程 | 实测 | 外部启动器体验 |
