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
| `fork/scripts/` | 构建脚本 | `env.sh` / `configure.sh` / `build.sh` / `run.sh` |
| `fork/docs/` | 设计文档 | 需求、构建环境、已验证事实、改动清单 |
| `fork/patches/` | 导出的 diff | 需要给上游提 PR 时用 |
| `build/` | 构建产物 | 已被 `.gitignore` 忽略 |

## 快速开始

```bash
C:\msys64\usr\bin\bash.exe -lc "bash /d/Projects/XournalPP-Notebook/fork/scripts/configure.sh"
C:\msys64\usr\bin\bash.exe -lc "bash /d/Projects/XournalPP-Notebook/fork/scripts/build.sh"
C:\msys64\usr\bin\bash.exe -lc "bash /d/Projects/XournalPP-Notebook/fork/scripts/run.sh"
```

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

## Git

- `8560f1e` baseline:上游 1.3.8 原始树(未改动),**不要修改这个提交**
- 之后所有提交都在其上;`git diff 8560f1e --stat` 永远等于「我们改了什么」
