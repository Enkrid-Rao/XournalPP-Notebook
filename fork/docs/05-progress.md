# 进度日志

按时间倒序,每条记录「做了什么 / 验证了什么 / 下一个卡点」。

---

## 2026-12-05 — 文档订正(P0 之后、P1 之前)

### 做了什么
开工前把文档和源码对了一遍,发现两处会直接误导实现,已改:

| 项 | 原文 | 订正 | 依据 |
|---|---|---|---|
| CMake 落点 | 「`src/CMakeLists.txt` 加 1 个 `.cpp`」 | 不需要改任何 CMake,重跑 `configure.sh` 即可 | `src/core/CMakeLists.txt:4` 是 `file(GLOB_RECURSE …)`;`src/CMakeLists.txt:89` 只 `add_executable` |
| 侧栏图标 | `getIconName()` 返回 `"xopp-page"` | 改用 `IconNameHelper`(`iconName("sidebar-page-preview")` 已验证四套主题都有) | `xopp-page.svg` 不存在,只有 `-add/-delete/-spinner/-annotated-next` |

顺带确认:`Settings::getSettingsFile()` 存在(`Settings.h:615`),其 `parent_path()` 可作为配色 JSON 的落点。

### 文档更新
- `01-requirements.md`:新增需求 5(自动配色)、决策 D6(配色存配置目录 JSON、不写 `.xopp`、不用序号取模),并给 D4「不引入索引文件」加了例外说明。
- `02-sidebar-change-plan.md`:修 CMake 与图标两处;新增 §5.5 配色方案;P1 骨架改用 `IconNameHelper`;验收加 2 条、风险加 2 条。
- `04-verified-facts.md`:新增「构建」「图标」「配置目录」三节,均带文件:行。
- `README.md`:改动落点表去掉 CMake 行,首行补「自动配色」。

### 下一个卡点
仍是 **P1**:新增 `SidebarNotebook` 空标签。流程固定为 `configure.sh → build.sh → install → install/bin/xournalpp.exe`,新增源文件后**必须**先 configure。

---

## 2026-12-05 — **P0 通过**

### 结果
| 项 | 证据 |
|---|---|
| 编译 | `473/473` 目标,`BUILD_RC=0`,产出 `install/bin/xournalpp.exe`(126 MB,RelWithDebInfo) |
| 运行 | `./xournalpp.exe --version` → `xournalpp 1.3.8` / gtk 3.24.52 / glib 2.90.2 / cairo 1.18.6,`RC=0` |
| GUI | 安装布局下启动并稳定运行 12 秒(被 `timeout` 主动结束,`RC=124`),自动完成了紧急保存 |
| 资源 | `install/share/xournalpp/ui` 29 个文件齐全,**无任何 Missing/Could not 告警** |
| 插件 | 启动日志可见 `Plugin "LayerWorkspace" UI initialized` 等 |

唯一的告警是 `System default locale could not be set` —— mingw-w64 平台固有问题
(需 MSVC 才能彻底解决),不影响使用。

### 关键经验:**构建树不能直接跑**
直接跑 `build/xournalpp.exe` 会报:

```
Missing the needed UI file: ui/toolbar.ini
Not in D:\Projects\XournalPP-Notebook\share\xournalpp
→ Could not parse general toolbar.ini file: No Toolbars will be available
```

原因是 Xournal++ 按 `<prefix>/share/xournalpp` 找资源,而构建树里没有。**必须先**:

```bash
cmake --install build --prefix D:/Projects/XournalPP-Notebook/install
```

然后从 `install/bin/xournalpp.exe` 启动。`fork/scripts/run.sh` 已按这个路径查找。

### 环境
- MSYS2 + **UCRT64** 工具链(gcc 16.2.0 / cmake 4.5.1 / ninja 1.13.2)
- 依赖:gtk3 3.24.52、poppler-glib 26.10.0、libqpdf 12.4.2、gtksourceview-4 4.8.4、lua 5.5.1
- 结论:官方 WindowsBuild.md 的 mingw64 路线不可用,详见 `03-build-environment.md`

### 下一个卡点
P1:新增 `SidebarNotebook` 空标签 + `Sidebar.cpp` 一行,验证补丁点能否编译通过、标签能否出现。

---

## 待办(按依赖顺序)

- [x] P0:原版编译通过、安装布局可启动
- [ ] P1:`SidebarNotebook` 空标签出现在侧栏
- [ ] P1.5:调试按钮 — 实测 `scrollAbs` 坐标语义
- [ ] P2:文件树(笔记本/分区/页面)+ 双击打开 + 当前文件高亮
- [ ] P2.5:自动配色(笔记本/分区色点、JSON 持久化、手动改色)
- [ ] P3:页内标题扫描(字号分级)+ 点击按 y 跳转 + DocumentListener 实时刷新
- [ ] P4:H1/H2/H3 一键设字号的动作(工具栏/菜单)
- [ ] P5:精修(图标、缩进、CSS、搜索框、展开状态记忆)
