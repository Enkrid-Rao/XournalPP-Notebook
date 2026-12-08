# Xournal++ Notebook Sidebar(fork)

给 Xournal++ 加一个 OneNote 式的**笔记本 → 分区 → 页面**侧栏,在当前页下挂**页内标题目录**(点击按 y 坐标跳转),并给笔记本/分区**自动配色**。

- 基线版本:**Xournal++ 1.3.8**
- 构建环境:**MSYS2 UCRT64**(官方文档写的 mingw64 是错的,见 `docs/03-build-environment.md`)
- 许可证:**GPLv2+**(fork 分发必须一并提供源码)

## 目录约定

| 路径 | 内容 | 规则 |
|---|---|---|
| `src/`、`CMakeLists.txt`、… | 上游源码 | **改动越少越好**,便于 rebase 上游 |
| `fork/` | 我们自己的东西 | 新文件一律放这里,不污染上游目录 |
| `fork/scripts/` | 构建脚本 | `env.sh` / `configure.sh` / `build.sh` / `install.sh` / `run.sh` |
| `fork/docs/` | 设计文档 | 需求、构建环境、已验证事实、改动清单 |
| `fork/patches/` | 导出的 diff | 需要给上游提 PR 时用 |
| `build/` | 构建产物 | 已被 `.gitignore` 忽略 |

## 快速开始

```bash
C:\msys64\usr\bin\bash.exe -lc "bash /d/Projects/XournalPP-Notebook/fork/scripts/configure.sh"
C:\msys64\usr\bin\bash.exe -lc "bash /d/Projects/XournalPP-Notebook/fork/scripts/build.sh"
C:\msys64\usr\bin\bash.exe -lc "bash /d/Projects/XournalPP-Notebook/fork/scripts/install.sh"
C:\msys64\usr\bin\bash.exe -lc "bash /d/Projects/XournalPP-Notebook/fork/scripts/run.sh"
```

> ⚠️ **`install.sh` 不能省。** 它现在会打包完整运行时,并（经 UAC 提权）安装到
> `C:\Program Files\Xournal++ Notebook`;不再安装到本仓库的 `install/`。直接跑
> `build/xournalpp.exe` 会找不到 `share/xournalpp/ui/toolbar.ini` 等资源。
> 目标路径可用 `XOPP_INSTALL_PREFIX` 覆盖。
>
> ⚠️ 新增 `.cpp` 后必须**重跑 `configure.sh`**:core 源码是 `file(GLOB_RECURSE)` 收集的,
> 且没有 `CONFIGURE_DEPENDS`,只跑 `build.sh` 不会发现新文件。

## 代码改动的全部落点(目标)

| 文件 | 改动 |
|---|---|
| `src/core/gui/sidebar/notebook/SidebarNotebook.{h,cpp}` | **新增**,侧栏标签 |
| `src/core/gui/sidebar/Sidebar.cpp` | `initTabs()` 加 1 行 |
| `src/core/CMakeLists.txt` | **不改**:`file(GLOB_RECURSE)` 自动收录,重跑 `configure.sh` 即可 |

只碰这两处,是刻意的:上游每次发版 rebase 的冲突面能控制在个位数行。

## 文档索引

| 文件 | 内容 |
|---|---|
| `docs/01-requirements.md` | 需求、决策记录、放弃的方案 |
| `docs/02-sidebar-change-plan.md` | 改动清单、P1 代码骨架、验收标准、风险 |
| `docs/03-build-environment.md` | MSYS2/UCRT64 安装与踩坑记录 |
| `docs/04-verified-facts.md` | 已从源码确认的 API 事实 + 未验证清单 |
| `docs/05-progress.md` | 进度日志、待办与下一个卡点 |
| `docs/06-doc-audit.md` | 文档审计:断言验证 + 待决策项(R1 存储格式 / R2 控件选型) |
| `docs/07-ui-design.md` | **颜色与 UI 规范**:层级视觉、配色 token、动效时长、GTK3 落地映射 |
| `docs/08-storage-decision.md` | **存储格式决策**:业界对照(KeyFile / .vscode / .obsidian / mpv)、为何选 INI + 哈希派生 |
| `docs/09-autosave.md` | **A 线**:真自动保存改造(就地覆盖)、`deleteLastAutosaveFile` 误删陷阱、验收 8 条 |
| `docs/10-notebook-dock-phase0.md` | **P9 Phase 0**:Notebook Dock 独立挂载方案 + V1/V2 外观稿、图标清单与许可、风险与验收计划 |
| `docs/11-notebook-library.md` | **P10**:笔记本库(打开/记录多个目录)、新建分区/页面、打开已有文件、迁移与验收 |
| `docs/12-reading-position.md` | **P18**:记住阅读位置(恢复页号 + 页内滚动偏移)、metadata 格式、验证与限制 |
| `docs/13-autosave-performance-diagnosis.md` | **P19**:自动保存性能诊断(全量保存/单线程排队/实测数据,补丁式方案已被 P20 取代) |
| `docs/14-persistence-architecture.md` | **P20**:持久化内核重构方案(变更日志 Journal + 后台检查点 Checkpoint,根治保存卡顿) |
| `docs/15-markdown-katex.md` | **P21 方案**:Markdown + KaTeX 粘贴渲染(整块图片 + 源码属性,不改文本/公式输入) |
| `docs/16-markdown-paste.md` | **P21 P1 实现**:Ctrl+Shift+M 整段 Markdown 粘贴成自动排版块;无头 Edge + KaTeX;自动背景/颜色(已被 P22 重写) |
| `docs/17-markdown-rewrite.md` | **P22**:Markdown 管线重写(持久渲染服务 + 锚点/ghost 放置 + 块编辑器) |

## 脚本

| 脚本 | 用途 |
|---|---|
| `scripts/env.sh` | 设置 UCRT64 环境(`source` 用) |
| `scripts/configure.sh` | CMake 配置(**新增源文件后必须重跑**) |
| `scripts/build.sh` | 编译 |
| `scripts/install.sh` | 打包完整运行时并安装到 `C:\Program Files\Xournal++ Notebook`(需 UAC 提权) |
| `scripts/run.sh` | 启动 Program Files 里安装好的二进制 |

## Git

- `8560f1e` baseline:上游 1.3.8 原始树(未改动),**不要修改这个提交**
- 之后所有提交都在其上;`git diff 8560f1e --stat` 永远等于「我们改了什么」
