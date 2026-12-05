# 进度日志

按时间倒序,每条记录「做了什么 / 验证了什么 / 下一个卡点」。

---

## 2026-12-05

### 环境
- MSYS2 装到 `C:\msys64`(清华源 tar.xz,40.5 MB)
- 系统升级到 pacman 6.1.0
- **UCRT64** 工具链 + 依赖安装(268 MiB 下载 / 1.83 GB 落盘)
- 发现并验证:官方 WindowsBuild.md 的 mingw64 路线不可用(qpdf、gtksourceview4 不在该仓库)

### 代码
- 基线:`Xournal++ v1.3.8` release tarball → git 提交 `8560f1e`(未改动)
- 工作区:`fork/`(docs / scripts / patches),不污染上游目录
- 构建脚本:`env.sh` / `configure.sh` / `build.sh` / `run.sh`(尚未跑通,等依赖装完)

### 文档
- `01-requirements.md` 需求与决策(为什么 fork、为什么字号编码层级、为什么按 y)
- `02-sidebar-change-plan.md` 改动清单、P1 代码骨架、验收标准、风险
- `03-build-environment.md` MSYS2 安装与 4 个坑
- `04-verified-facts.md` 源码级事实 + 5 项待验证

### 下一个卡点
1. UCRT64 依赖装完后跑 `configure.sh`,确认 CMake 能找到全部库
2. 编译原版 → 能启动 = **P0 验收**
3. P0 通过后做 P1(空侧栏标签),验证补丁点

---

## 待办(按依赖顺序)

- [ ] P0:原版编译通过且可启动
- [ ] P1:`SidebarNotebook` 空标签出现在侧栏
- [ ] P1.5:调试按钮 — 实测 `scrollAbs` 坐标语义
- [ ] P2:文件树(笔记本/分区/页面)+ 双击打开 + 当前文件高亮
- [ ] P3:页内标题扫描(字号分级)+ 点击按 y 跳转 + DocumentListener 实时刷新
- [ ] P4:H1/H2/H3 一键设字号的动作(工具栏/菜单)
- [ ] P5:精修(图标、缩进、CSS、搜索框、展开状态记忆)
