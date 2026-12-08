# 进度日志

按时间倒序,每条记录「做了什么 / 验证了什么 / 下一个卡点」。

---
## 2026-12-08 — **Heading 选择修复 + Markdown 管线重写决定**

- **Heading 无法选中/文字被裁切的根因**:字号变化后没有刷新 `EditSelection` 的缓存边界;
  `EditSelectionContents::setFont` 改变了文字尺寸,但选择框仍是旧尺寸,清理选择时
  又按旧 `originalBounds` 缩放,导致文字被裁/被放大,命中区域不正确。
  - 修复:字号变更后重算元素 union、同步选择框/`originalBounds/lastSnappedBounds`,
    重绘扩大区域;`all` selftest **26/26**。
- **P21 Markdown 判定不可用**:每次粘贴冷启动 Edge(1.5–2 s)、位置无锚点、结果不可编辑;
  不再补洞。新方案 `fork/docs/17-markdown-rewrite.md`:
  - 启动时预热 1 个 headless Edge,CDP over WebSocket(libcurl)常驻渲染;
  - MarkdownBlock 锚定文本光标;无光标时 ghost 预览单击放置,无隐藏 fallback;
  - 立即 placeholder,渲染完成原位替换;双击块编辑器原位替换,支持缓存。
- **M0 已实现**:持久 headless Edge + CDP over WebSocket(libcurl),启动时预热;
  实测首次 105–155 ms、缓存命中 7–10 ms;渲染结果透明、公式正确。
  - 位置改为**固定页边距锚点**,不再跟随鼠标;缓存 24 块。
  - `all` selftest 26/26(禁用预热时)。
- 下一步:M1 块编辑器/ghost 放置 + 打包验证。

---
## 2026-12-07 — **P21 P1 已部署 + 1.3.8-notebook.6**

- 部署到 `C:\Program Files\Xournal++ Notebook`:安装版 `xournalpp.exe`
  141,991,678 B,SHA-256 `1025968E…`;Markdown 资源、菜单项、journal 均在安装目录。
- 安装版验证:剪贴板 Markdown → Ctrl+Shift+M → 约 1.7 s 插入 715×246 透明 PNG,
  自动保存后 `.xopp` 含 `xopp-md-source`;`all` selftest 26/26。
- 构建 `XournalPP-Notebook-1.3.8-notebook.6-win64-setup.exe`(65,900,296 B,
  SHA-256 `1dba6a61…`),发布 `v1.3.8-notebook.6`。
- 发行说明:`fork/releases/v1.3.8-notebook.6.md`。
- 待办 P2:双击块源码编辑器/原位替换、结果缓存、深色 PDF 颜色实测。

---
## 2026-12-07 — **P21 P1:Markdown + KaTeX 粘贴块已实现**

- 新入口:**编辑 → 粘贴为 Markdown (KaTeX)** / **Ctrl+Shift+M**。
  剪贴板整段 Markdown(含 `$...$`)→ 无头 Edge + marked/KaTeX → 透明 PNG →
  一个标准 `<image>` 元素 + `xopp-md-source` 源码属性。
- 块内文字与公式自动排版;公式不是独立元素;块左对齐页边距,纵向跟随鼠标;
  整块移动/缩放/删除/撤销;不再手摆公式。
- 自动文字颜色:纯色页灰度、图片背景采样、PDF 背景 24×24 渲染采样,深色页自动浅色字;
  透明背景,网格/PDF 背景透出。
- 资源:`resources/markdown/`(marked 18、KaTeX、字体、许可证);CMake 安装到
  `share/xournalpp/resources/markdown`。
- 验证:浅色网格页、深色固体页、VSCode 剪贴板、Ctrl+Shift+M、插入/自动保存/Ctrl+Z、
  `all` selftest **26/26**;安装版随后部署。
- 待办 P2:双击块源码编辑器/原位替换(自定义 Undo)、选中块用剪贴板替换、结果缓存。

---
## 2026-12-07 — **发布 1.3.8-notebook.5 + Markdown/KaTeX 方案评估**

- GitHub Release 已发布:`v1.3.8-notebook.5`,安装包 64,661,168 B,
  SHA-256 `f40bdd39…`;包含 P20 持久化内核、P18 阅读位置、A4 即时保存、P17 侧栏细节。
- 新增 `fork/docs/15-markdown-katex.md`:评估「VSCode 写 Markdown → 粘贴 → KaTeX 渲染」。
  - 用户指出关键缺陷:公式/小图片作为自由元素必须手动摆放,无法进入文字流。
  - 方案修订为 **Markdown 文本块**:整段文字+内联公式作为一个块元素,块内自动排版,
    公式不是独立元素;整段粘贴/双击块编辑;标准 `<image>` + 源码属性兼容旧版。
  - 渲染层:WebView2/无头 Edge + 本地 KaTeX/marked;无 Edge 时回退现有 LaTeX 管线;
    不启动富文本内核改造。
  - 里程碑 P0 块排版 spike(2–3 天)→ P1 MarkdownBlock 整段粘贴/Text 转换(4–6 天)→
    P2 块编辑器(1–2 周)→ P3 画布内编辑器/打磨。
- 待拍板后开始 P0/P1。

---
## 2026-12-07 — **P20 已部署(M0 + M1 + 输入守卫)**

- 部署目标:`C:\Program Files\Xournal++ Notebook`;安装版 `xournalpp.exe`
  139,920,333 B,SHA-256 `8D5EAB789B4C2F40A34D12815B841DF12656E575FB828D6C320F6C4B769AD8BF`;
  P18 备份在 `D:\Temp\xournalpp-p18-backup.exe`。
- 隔离环境用安装版验证:journal 崩溃恢复(页笔数 861→862)、检查点重绑哈希、
  `all` selftest **26/26**;二进制无 `XOPP-PERSIST-TEST` 钩子。
- 证据:`build/evidence/P20-deploy-{recovery,selftest}.log`。
- 用户侧下一步:把自动保存设为「更改时」即可启用 journal+检查点新管线。
- 待办:M2 检查点序列化加速、fsync、M3 1000 点崩溃矩阵。

---
## 2026-12-07 — **P20 M1:页级持久化日志 + 崩溃恢复(已实现并验证)**

- 新增 `JournalManager`:状态目录下的页级 journal,头绑定基准 `.xopp` 的 SHA-256,
  记录含 CRC/seq/页码,逐条 flush;恢复时把基础 XML 的 `<page>` 替换为快照后加载。
- 接入点:`undoRedoPageChanged → markPage`;插入/删除/移动页 → `markStructureChanged`
  (丢弃 journal + 排队检查点);检查点成功 → 重置 journal 并重绑哈希。
- 自动保存 ON_CHANGE 语义改为「每次改动先写 journal;空闲 2 s / 日志满 8 MiB /
  距上次检查点 30 s 才做全量 `.xopp`」,不再每笔重写整篇。
- 恢复文件与原文件同目录,附带 PDF/图片资产一并复制、加载后清理;
  页快照附件编号按全局页序,避免串图。
- 验证:快照后杀进程→恢复笔数+1;检查点后再崩溃→恢复;合成第 1/2 页快照只改目标页;
  相对/绝对路径共用 journal;陈旧哈希日志丢弃;正常关闭删日志;插入页触发检查点;
  `all` **26/26**。
- 证据:`build/evidence/P20-M1-*.log`(待补)、`fork/diagnostics/`。
- 待办:M2 检查点序列化加速(~300 ms/4.3 MB)、fsync、M3 1000 点崩溃矩阵、
  恢复提示 UI。

### 2026-12-07 — 输入断点守卫(防「突然滑动/污渍」)

- `StrokeHandler`:记录 motion 时间戳/坐标;相邻事件 Δt>150 ms 且位移 >40 px 时,
  提交已画笔迹、抑制本次按压剩余事件,不再把停顿前后连成直线;日志
  `XOPP-INPUT: input gap ...`。
- 同时修复 autosave 后标题栏 `*` 不刷新的问题(`onAutosaveJobFinished → updateWindowTitle`)。
- `all` selftest **26/26**。
- 待办:M2/M3(见 14 方案)与安装包部署。

---
## 2026-12-06 — **P20:持久化内核重构方案(变更日志 + 后台检查点)**

- 用户明确要求:停止「调间隔/限频率」式补丁,直接从根源解决,允许改内核。
- 结论:**根因是「同步全量保存模型」**,不是触发频率。现有路径每次保存都重建整篇 XML、
  gzip、整文件拷 `.bak`、rename,并占用唯一渲染线程 → 任何文档/机器都会有临界点。
- 新架构(`fork/docs/14-persistence-architecture.md`):
  - **PersistenceService 专用线程**:UI 线程只做 O(1) 脏页记账,序列化/压缩/IO 全部离开
    UI 与渲染调度器(不变量 I1–I9);
  - **Journal(变更日志)**:每次修改只把受影响页序列化后 append(页级,典型 5–20 ms),
    CRC + seq + fsync ≤500 ms,崩溃后按 baseSeq 幂等重放;
  - **Checkpoint(后台检查点)**:逐页快照 + 1 MB 缓冲序列化 + gzip level 1 + ReplaceFile
    原子替换(不再整文件 copy),4.3 MB 文档目标 ≤100 ms;`.bak` 用 rename 保留一代;
  - **语义解耦**:四种自动保存模式只决定「何时 checkpoint」;「不丢数据」由 journal 立即保证。
- 里程碑 M0 骨架(2 天)→ M1 Journal(5–6 天)→ M2 Checkpoint(4–5 天)→
  M3 崩溃/边界强化(4–5 天)→ M4 交付(2–3 天),合计 18–24 工作日;M0 即可先消除
  「保存阻塞渲染 → 页面 Loading」。
- 明确不做:每页独立文件/自定义容器(破坏 `.xopp` 单文件可移植性)、SQLite 主存储
  (用户文件不再是 `.xopp`)。`.xopp` 永远是标准文件,journal 只是可安全删除的增量缓存。
- P19(`13-...diagnosis.md`)的 P0–P3 补丁式计划作废,诊断数据保留。
- **M0 已实施并验证**(2026-12-06):
  - 新增 `PersistenceService` 专用写盘线程,autosave 不再进 `XournalScheduler`;
  - `GzOutputStream` 加 256 KiB 输出缓冲 + gzip level 1;`ReplaceFileW` 原子替换
    (不再整文件 copy `.bak`);`Control::saveMutex` 串行化自动/手动保存;
  - 换文档 `clearPending()`、关闭 stop+join;
  - 实测 4.3 MB XML 文档保存 275–284 ms(此前 366–481 ms),UI stall **0**,
    `all` selftest **26/26**;文件仍为标准 gzip XML,`.bak` 为上一代;
  - 证据:`fork/diagnostics/m0-persistence-thread.log`、`build/evidence/P20-M0-*.log`。
  - **未部署**:M1 Journal 完成前不切默认后端,避免把 M0 当最终形态。

---
## 2026-12-06 — **P19:自动保存性能诊断 + 方案书(待拍板)**

- 用户反馈:自动保存时进入「加载状态」,打断书写;书写出现「突然滑动」并产生大量污渍;
  换其它自动保存模式仍出现。
- 诊断(隔离 XDG + 临时探针,不改 master 行为):
  - 全量保存:XML 1.1 MB ≈ 80–103 ms;XML 4.3 MB ≈ **354–468 ms**/次;
    `prepareSave` 仅 3–7 ms(持共享锁),写盘大头是逐节点 `gzwrite` + gzip;
  - `XournalScheduler` 单线程,autosave 运行时 Render/Preview 排队等待 **130–470 ms**
    → 页面 buffer 缺失就显示 `Loading...` 并等待,正是「加载状态」;
  - 每次保存还整文件拷 `.bak` + temp + rename,Defender 扫描面 ×3;
  - 本机鼠标合成输入下 autosave 期间主线程 stall=0(全程仅启动 1 次),
    「断笔/长直线污渍」需用户侧录屏 + 诊断日志锁定(OS/Defender 或数位板驱动);
  - 排除:页末 `onDrawOfLastPage` 追加页(`automatedInsertion=true` → 不滚动);
    P18 位置恢复不在保存路径;autosave 持锁 <7 ms。
- 方案:P0 空闲才写 + 2 s 最短间隔 + `.bak` 降频(当天可上线);
  P1 专用保存线程 + 合并写 + 缓冲序列化 + gzip level 1(预计 0.4 s → 60–100 ms);
  P2 笔画断点守卫(卡顿后不连线,防污渍);P3 内置诊断开关 + 10 分钟压测。
- 文档:`fork/docs/13-autosave-performance-diagnosis.md`;
  探针:`fork/diagnostics/autosave-probe.patch` + `probe-*.log`。
- 待用户确认:录屏/文档/设备;是否接受 P0 默认空闲写与 gzip level 1;是否立即实施 P0。

---
## 2026-12-06 — **P18:记住阅读位置(页 + 页内滚动)**

- 起因:用户要求「记住上次浏览的位置,不然每次都得翻很久」。侧栏 `openPage()` 把
  `scrollToPage` 写死为 `0`,打开 43 页的 `4.3-2.xopp` 永远落在第 1 页;metadata 也只存
  `page`/`zoom`,不存页内滚动。
- 实现:
  - `openPage()` 改传 `-1`(用 metadata 页号);点当前已打开文件直接返回,不再重载;
  - `MetadataEntry` 增加 `scrollX/scrollY`(页面坐标系文档单位),metadata 增加可选的
    `scroll_x=` / `scroll_y=` 两行(旧文件无此两行仍可读);
  - `Control::getViewportPageOffset()`:由 `Layout::getVisibleRect()` 和当前页
    `XojPageView` 的 x/y/zoom 算页内偏移;`updatePageNumbers()` / `close()` 一起写盘;
  - `loadMetadataCallback()`:`scrollToPage()` 后按「页左上 + offset*zoom」调
    `Layout::scrollAbs()`,日志 `XOPP-POSITION: restore ...`;
  - 侧栏高亮当前页后 `scrollToRow()`,长笔记本列表也能看到当前行;
  - 全量自检 26/26、旧格式 metadata 兼容、优雅关闭 exit 0。
- 实测(隔离 `XDG_CONFIG_HOME/XDG_CACHE_HOME/XDG_DATA_HOME`,副本 43 页 `4.3-2.xopp`):
  - 关闭写 `page=20 scroll=(0.0, 100.0)`;侧栏打开恢复 `current=20`、状态栏
    「第 21 页,共 43 页」、200% 缩放;
  - 旧格式 metadata(无 scroll 行)仍恢复 `page=5`。
- 证据:`build/evidence/P18-restore-page21.png`、`P18-restore.log`、
  `P18-old-metadata.log`、`P18-selftest.log`;设计见 `fork/docs/12-reading-position.md`。
- 安装:Program Files 已更新(`C:\Program Files\Xournal++ Notebook\bin\xournalpp.exe`,
  138,155,816 B,2026-12-06 15:08;用户已关闭运行实例)。
- 补充:显式 `--page N` / 任何 `scrollToPage >= 0` 仍以指定页为准,并从页首开始(清空存储的
  页内偏移);已实测 `-n 10` → page 9 无偏移恢复,普通打开 → page 20 + `scroll=(0,100)`。

---
## 2026-12-06 — **A4:「更改时」立即保存(事件驱动 + 0.3 s 节流)**

- 起因:用户要求「一更改就保存,或理解为间隔很短的自动保存」。A3 的 ON_CHANGE 是
  2 s poll + 2 s 节流,实测一次改动要等 2–4 s 才落盘。
- 实现:
  - ON_CHANGE 不再由 poll 决定:`undoRedoChanged()` 直接调用
    `Control::scheduleOnChangeAutosave()`;距上次写 ≥ 间隔则立即落盘,否则用
    `g_timeout_add` 精确等到间隔边界;连续改动最多每间隔写一次;
  - 实际入队改由 `g_idle_add` 延迟一轮主循环,避免在 selection action 内部
    (元素已从 page 摘下)取快照导致丢元素;此坑已用回归验证;
  - 额外的选区守卫:`setClipboardHandlerSelection()` 维护 `std::atomic<bool>`,job 开头
    发现选区仍在就 `skip reason=selection-active`,清选区后再补写 —— 不为落盘强行取消用户选区;
  - 新增 `autosaveOnChangeDelayMs`(50..10000,默认 300;Preferences 0.1–10.0 秒);
  - `AutosaveJob::afterRun()` 成功也回调,经 `AutosaveLifetime` 弱引用释放 in-flight
    槽并补写期间新增的改动;
  - 新纯函数 `Settings::autosaveOnChangeShouldWrite()`,selftest 矩阵改为断言新规则;
  - poll:ON_CHANGE 恢复 5 s(仅页刷新),AFTER_DELAY 保持 1 s。
- 实测(隔离 XDG_CONFIG_HOME,真实 selection + heading action):

  | 场景 | writes |
  |---|---:|
  | 1 次改动 | **1**,约 2 ms 后落盘 |
  | 40 次改动 / 100 ms | **17**(≈每 300 ms) |
  | 30 次改动 / 300 ms | **30**(每次改动) |
  | 保持选区 1.5 s 再取消 | 0 → 清选区后 1 |
  | A3 旧版 30 次 / 300 ms | 3(2 s 节流) |

- 回归:落盘后 5 页/元素完整;selection 改字号后文件仍含该 `<text>`;`.bak` 仍为上一代;
  优雅关闭 exit 0;`all` selftest **26/26 PASS**(含更新后的 `autosave-mode-matrix`)。
- 证据:`build/evidence/A4-preferences-on-change.png`、
  `build/evidence/A4-preferences-after-delay.png`、`build/evidence/A4-on-change-single.log`、
  `A4-on-change-40x100ms.log`、`A4-on-change-30x300ms.log`、`A4-on-change-selection-held.log`、
  `A4-selftest.log`。测试 hook:`XOPP_A3_HOLD_SELECTION_MS`(保持选区 N ms)。
- 安装:Program Files 已更新(`C:\Program Files\Xournal++ Notebook\bin\xournalpp.exe`,
  138,097,402 B,2026-12-06 14:36;glade 同步替换;用户已自行关闭两个实例)。

---
## 2026-12-06 — **P17:行尾计数移除、箭头右置、点击反馈**

- 去掉笔记本/分区行右侧的数字:它只统计根目录 .xopp,容易误解;页面的“分区 · N 页”元信息保留。
- 展开箭头从行首移到**行尾**,文本右侧获得更多空间;行左边距改为 8 px,图标/文字重新对齐。
- 点击反馈:左键按下给 header 加 lw-pressed(更深的 9%/13% 底色、箭头变 accent),
  release 或 180 ms 超时后移除;hover 时箭头从 faint 变 muted;保留 revealer 动画。
- 验证:ll 26/26(leading-centers、folder-tile、dpi 均过)、registry 19/19、create 9/9、
  click 1/1、dock 5/5;截图确认三个笔记本无右侧数字、箭头在行尾。
- 安装:Program Files 已更新(137,713,966 B)。

---
## 2026-12-06 — **P16:页面/分区/笔记本重命名**

- 右键菜单新增重命名:页面“重命名文件…”、分区“重命名分区…”、笔记本“重命名笔记本…”;
  对话框预填当前名称、校验非法字符,并明确提示“磁盘上的名称会被修改”。
- 后端 NotebookFs::renamePage() /
enameDirectory() 直接改磁盘文件名/目录名,不覆盖已有目标;
  页面保留 .xopp 扩展名。
- 分区/笔记本改名后同步更新
otebooks.ini 的绝对路径、分区记录、展开状态和颜色 override;
  笔记本改名还会更新其下所有分区路径。
- 如果当前打开页面位于要改名的页面/文件夹/笔记本内,拒绝改名并提示先打开其他页面,
  避免编辑中的文档路径失效。
- 实测:page2.xopp → renamed.xopp、SectionRename → SectionNew、NoteRename → NoteNew,
  磁盘与 registry 同步正确;all 26/26、registry 19/19、create 9/9、dock 5/5、click 1/1。
- 注意:分区/笔记本改名会移动整个目录;如果其中 .xopp 的 PDF 背景用相对路径引用外部 PDF,
  移动后相对路径可能失效(页面文件改名不受影响)。
- 安装:Program Files 已更新(137,705,584 B)。

---
## 2026-12-06 — **P15:新建页面支持从 PDF 创建 .xopp**

- “新建页面”对话框新增 **从 PDF 新建** 模式:选择 PDF、自动带入 PDF 文件名、可改输出名;
  新 .xopp 的每一页都以 PDF 对应页作为背景,创建后自动打开。
- 后端 NotebookFs::createPageFromPdf() 复用 Xournal++ 自己的 Document::readPdf() +
  SaveHandler,与 CLI saveDoc() 同一套序列化逻辑;PDF 以相对路径引用(不复制),
  对话框明确提示“新 .xopp 会引用所选 PDF 作为背景”。
- 实测:sample.pdf(1 页,508×725)生成 1 页;slides.pdf(13 页,960×540)生成 13 个
  PDF 背景页,窗口正常显示 PDF;输出名冲突自动加 “ (2)”。
- 新增中文:“从 PDF 新建/选择 PDF…/请选择 PDF 文件/新 .xopp 会引用所选 PDF…” 等。
- 验证:all 26/26、registry 19/19、create 9/9、dock 5/5、click 1/1;
  安装 Program Files(137,337,305 B)。

---
## 2026-12-06 — **P14:文件右键去掉“打开”,新增“删除文件”**

- 页面右键菜单去掉“打开”(单击页面仍然打开);保留“在此新建页面…”,新增分隔线后的
  “删除文件…”,使用新的 Fluent xopp-nb-trash-symbolic 图标(图标总数 16)。
- 删除前弹出“删除此文件?”确认,显示完整路径并说明会移到回收站;确认后通过 g_file_trash
  移入回收站、刷新树,文件仍可恢复。
- 如果目标正是当前打开的页面,拒绝删除并提示先打开其他页面,避免文档仍在编辑时底层文件被移走。
- 实测:右键 delete-me.xopp → 删除文件… → 确认 → 文件消失、行消失、日志记录 moved to recycle bin;
  all 26/26、registry 19/19、create 9/9、dock 5/5、click 1/1。
- 安装:Program Files 已更新(137,116,183 B)。

---
## 2026-12-06 — **P13:选中文件补回颜色强调**

- 当前打开的页面行不再只靠 2 px 细条:改为 4 px 彩色左轨(40 px 高)+ 页面色 13%
  (暗色 24%)的整行浅色底 + 页面图标染成该分区颜色;标题/行高/内边距完全不变,
  切换页面不会跳动。
- 验证:all 26/26、registry 19/19、create 9/9、dock 5/5、click 1/1;
  截图确认选中 `openme` 行为绿色底 + 绿轨 + 绿图标,未选中行保持原样。
- 安装:Program Files 已更新(137,060,742 B)。

---
## 2026-12-06 — **P12:侧栏整体再放大、右键改成可点击 Popover、双击不再刷新**

- 尺寸再上一档:header 52/title 17、search 44/16、folder 48、page 52、heading 40、
  icon slot 34、folder/page 图标 22、H 字形 24、title/meta 16/13、footer 48、选中条 2×36;
  默认宽度 340、最小 260。用户配置的宽度已改为 340。
- 右键菜单从 `GtkMenu` 改成 **`GtkPopover` + 真按钮**:20 px 图标、15 px 文案、hover/active
  高亮、圆角边框、向右弹出、右键行保持 context 高亮。实测点击“新建分区文件夹…”能打开
  “新建分区”对话框,说明按钮真正可点。
- 双击笔记本:删除原来的“双击打开第一个页面”分支,双击不再打开文件/重建树,只有单击的
  展开/收起;日志只有 expansion 状态保存,没有文档重新加载。
- 验证:all 26/26、registry 19/19、create 9/9、dock 5/5、click 1/1;
  实测 popover 点击、双击无 open、宽度 340。
- 安装:Program Files 已更新(137,046,096 B)。

---
## 2026-12-06 — **P11:分区改为手动添加/创建、字号图标放大、右键菜单重做**

- 分区不再扫描:新增 `notebooks.ini [sections]`(值 = 规范化笔记本键);只显示用户显式
  “添加已有分区”或“新建分区文件夹”的目录。旧的一键自动迁移已移除。
- 菜单:笔记本 → 展开/收起、新建分区文件夹、添加已有分区、新建页面、打开第一个页面、颜色、
  从列表移除;分区 → 展开/收起、新建页面、打开第一个页面、颜色、移除分区;页面 → 打开、在此新建页面。
  菜单项全部带 18 px 图标、分组和动态文案;新增 Fluent 颜色图标(共 15 个图标)。
- 尺寸:header 44/title 15、search 36/14、folder 40、page 44、heading 36、icon slot 28、
  folder/page 图标 18、H 字形 20、title/meta 14/12、footer 40、选中条 2×30。
- 验证:all 26/26、registry 19/19、create 9/9、dock 5/5、click 1/1;
  手工验证 NoteA 下的 SecA(已记录)显示、SecB(未记录)不显示;真实鼠标折叠/展开/打开页面。
- 安装:Program Files 版本已更新(136,903,599 B)。
- HUMAN:实际项目里需要把已有分区逐个“添加已有分区”;现有自动扫描出的分区不会自动迁移。

---
## 2026-12-06 — **P10.1 修复:笔记本/分区无法用鼠标折叠**

- 现象:点击笔记本/分区行、箭头都不展开/收起;页面行点击还会误折叠父分区。
- 根因:`button-press-event` 原先是挂在 `GtkListBoxRow`/GtkBox 上的,这些是**无 GdkWindow 的控件**;
  GTK3 实际把事件交给 `GtkListBox` 的窗口,row 回调从未被调用。旧自测直接调用 `toggleFolderRow()`,
  所以一直“通过”,把真实鼠标路径漏掉了。
- 修复:`NotebookRow` 的 header 改为 **GtkEventBox**(可见窗口、透明 CSS),每行有自己的点击窗口;
  事件处理挂到 header;页面/标题点击显式走 `activateRow()`(不再依赖嵌套 ListBox 的 row-activated 坐标)。
  同时保留 Ctrl+B/F12、右键菜单、hover、选中 2 px 色条。
- 验证:
  - 真实鼠标:NotebookA 展开/收起、Section1 展开、点击 openme 打开文档、标题区跳转;
  - 新增 `XOPP_NOTEBOOK_SELFTEST=click` 1/1(合成点击必须改变 revealer);
  - `all` 26/26 仍通过;Program Files 安装已更新。
- 提交:P10.1(见 git log)。

---
## 2026-12-06 — **P10 通过:笔记本库 + 新建动作**

- 提交:P10(本轮唯一 commit,hash 见 git log)。
- 结构:
  - 侧栏从“扫描当前文档所在目录”改为 **NotebookRegistry**:`notebooks.ini` 记录所有笔记本绝对路径;
    顶部 `+` = 打开笔记本(目录选择器),多本并列显示,可展开/收起;右键“从列表移除”只忘记录、不删文件。
  - 首次启动且已有文档、registry 为空时,把当前文档目录的直接子目录一次性记为笔记本;
    旧的相对 `[expanded]` 键转换为绝对路径(之后不再自动迁移)。
  - 展开状态改用绝对路径键;颜色键改为“笔记本路径 + 相对路径”;`notebook-ui.ini` 仍存 dock 可见/宽度。
- 新建:
  - 右键笔记本 → 新建分区 / 新建页面 / 打开第一个页面 / 从列表移除 / 颜色;
    右键分区 → 新建页面 / 打开第一个页面 / 颜色;右键页面 → 打开 / 在此文件夹新建页面。
  - 新建页面对话框两种模式:空白 `.xopp`(当前页纸张尺寸,否则 612×792;plain XML)和复制已有 `.xopp`
    (重名 ` (2)`、` (3)`;不移动原文件);创建后展开父级、打开并选中。
  - 双击笔记本/分区打开第一个 `.xopp`;空目录提示新建;对话框本地化。
- 外观(按 review 调整):
  - page/folder/heading 行高全部 **36 / 36 / 32**;page 两行压紧;
  - 当前页不再加 pill/底色/实心图标,只留 **2 px** 笔记本/分区色左条;与其它页同高;
  - 头部标题“笔记本”,新增 Fluent Add 图标;空状态提示 + 底部计数 `N 笔记本 · M 文件`;
  - 深色主题 token 不变。
- 测试:
  - `XOPP_NOTEBOOK_SELFTEST=all` **26/26**、`registry` **13/13**、`create` **9/9**、`dock` **5/5**;
  - 迁移实测(自动记录 NotebookA + 转换旧 expanded);空白 `.xopp` 能被 Xournal++ 正常打开;
  - 打开笔记本目录、空状态、选中行、多笔记本树均有截图证据;Ctrl+B/F12/A1/A3 不受影响。
- 上游 diff:新增 `NotebookRegistry/NotebookFs/NotebookDialogs` 3 组文件 + Fluent Add 图标 + po;
  `SidebarNotebook/NotebookRow` 改造;MainWindow/Control 沿用 P9 不动。
- 证据:`build/evidence/P10-*`、`fork/docs/phase0/p10-*.png`、`fork/docs/11-notebook-library.md`。
- 本地安装:`fork/scripts/install.sh` 打包完整运行时并（UAC）安装到 `C:\Program Files\Xournal++ Notebook`;`run.sh` 直接启动该二进制;旧的仓库内 `install/` 已废弃。
- HUMAN:真实目录选择器/网络盘/权限、超大笔记本数量、缺失目录(目前只保留记录、树中跳过)、
  字面“空白处右键”未做(由右键笔记本行覆盖)。

---

## 2026-12-05 — **P9 通过:独立 Notebook Dock + V2 外观**

- 提交:P9(本轮唯一 commit,hash 见 git log)。
- 结构:
  - notebook 从内置 Sidebar 的标签抽成独立 dock(`Sidebar` 只剩 4 个 tab);`Control` 持有
    `SidebarNotebook`,`MainWindow` 把它的根 widget 塞进同一个 `GtkPaned`。
  - 单侧槽位优先级 **dock > 内置侧栏 > 无**:`Ctrl+B` 只改 dock 可见性并写 `notebook-ui.ini`;
    关闭 dock 时按 `settings.xml showSidebar` 召回内置侧栏(菜单状态反映可见面板)。
  - F12 从 `win.show-sidebar` 移除(菜单项、动作、左右布局保留);新状态动作 `win.notebook-dock`
    绑定 `<Primary>b`,View 菜单显示 Ctrl+B,无需 accel 属性。
  - `notebook-ui.ini` 新增 `[dock] visible/width`:默认 true / 300,接受 200–640;
    `Control::saveSettings()` 通过 `MainWindow::saveSidePanelSize()` 持久化当前侧板宽度。
  - F11/F5 走 `MainWindow::applySidePanelRequest()`:dock 是侧板时视图模式只临时显示/隐藏,
    不覆盖 `[dock]` 持久化状态(退出视图模式后恢复)。
- 外观(V2):
  - 13 个 Fluent(MIT)图标装入 `ui/iconsNotebook`,在 `updateColorscheme()` 追加主题搜索路径;
  - folder 36 / page 40(两行 title 13/600 + meta 11 muted)/ heading 32;
    24 px 槽、24 px 缩进、1 px guide rail;
  - 24 px 柔和色块(浅 15% / 深 24%)、3 px 左条 + 9% selected wash、Fluent H1/H2/H3 字形;
  - 深色/浅色、200 px 窄宽(当前页保留 `3 页`,其余页隐藏 parent 行)。
- 测试:
  - `XOPP_NOTEBOOK_SELFTEST=all` **26/26 PASS**(重写 row-pitch/dpi-metrics/icon-present/folder-tile)。
  - `XOPP_NOTEBOOK_SELFTEST=dock` **5/5 PASS**(action、`<Primary>b`、F12 无绑定、toggle、width)。
  - 手工:F12 无作用;Ctrl+B 与内置侧栏互斥且可召回;编辑器内 Ctrl+B 只加粗不切 dock;
    F11 保留 dock;F5 临时隐藏并在退出后恢复;隐藏启动召回内置侧栏;暗色主题;200 px;关闭窗口 exit 0。
  - 无 A1/A3 代码改动,`autosave-mode-matrix` 在 all 中仍 PASS;插件正常加载。
- 上游 diff:`git diff --stat` **16 files, +1059 / −502**;0 个新 C++ 文件;新增 13 个 SVG + 文档。
- 证据:`build/evidence/P9-*.png|log`、`fork/docs/phase0/p9-*.png`、`fork/docs/10-notebook-dock-phase0.md`。
- HUMAN:真实 150%/200% DPI、拖拽手感、长名称截断观感、深色主题真实配色。

---

## 2026-12-05 — **A3 通过:VS Code 风格自动保存模式**

- 提交:`A3`（本轮唯一 commit,hash 见最终汇报/git log）。
- 最终决定:**实现模式选择,不是缩短 interval**。没有 A2(idle debounce),没有
  `setLastAutosaveFile` 防御式 guard,没有 UI 重设计。
- 模式:`OFF / ON_CHANGE / AFTER_DELAY / ON_WINDOW_CHANGE`;新配置默认 **AFTER_DELAY 5 s**。
- 调度:
  - 唯一 poll 是既有 `checkChangedDocument`;ON_CHANGE 2 s、AFTER_DELAY 1 s、其它 5 s;
  - ON_CHANGE 用距上次写入 ≥2 s 节流;AFTER_DELAY 用最后修改时间(既有 `undoRedoChanged`);
  - ON_WINDOW_CHANGE 只在主窗口 `focus-out-event` 写一次;
  - 所有模式都进既有 `AutosaveJob`,A1 的 in-place/.bak/sidecar 路径未改。
- 设置:
  - `autosaveMode` + `autosaveDelay`(1..600)持久化;旧 `autosaveEnabled`/`autosaveTimeout`
    只在迁移时读一次,迁移后写回新 key 并删除旧 key;
  - Preferences 用 combo + seconds spinner;spinner 仅 AFTER_DELAY sensitive;
  - help text 更正为原地写入 + `name.xopp.bak`;zh_CN 新 msgid 全部中文;
  - 截图 `build/evidence/A3-preferences.png`。
- 上游 diff(相对 P8 后 / 原 baseline):
  - `Control.cpp` **+85/-12**;
  - `Settings.h` **+20/-4**;
  - `Settings.cpp` **+62/-15**;
  - `SettingsDialog.cpp` **+23/-13**;
  - `ui/settings.glade` **+19/-30**;
  - `po/zh_CN.po` **+22/0**;
  - A3 总计 **+231/-74 = net +157**,新上游文件 0(均在既有允许文件内)。
- 实机写行为(真实文件 + 日志):

  | 模式 | 操作 | writes |
  |---|---|---:|
  | OFF | 编辑 1 次,等 15 s | **0** |
  | AFTER_DELAY=5 | 编辑 1 次 | **1**(~5.3 s);再等 10 s+ 无写入 |
  | ON_CHANGE | 编辑 2 次,间隔 3 s | **2** |
  | ON_CHANGE | 连续编辑 30 次 / 9 s | **3**(≤5) |
  | ON_WINDOW_CHANGE | 编辑后保持焦点 ~14 s | **0**;失焦后 **1** |
  | 迁移 old enabled=true/timeout=3 | load | mode=2, delay=180,新 key 写回 |
- 回归:`.bak` hash 等于编辑前原文件;自动保存后 timeout 关闭文件仍是有效 gzip XML;
  `.bak` 仍为上一代。
- selftest **26/26 PASS**(P8 的 25 项全绿 + 新增 `autosave-mode-matrix`);
  矩阵直接断言四个模式的 decision function,不依赖 wall clock。
- 测试 hook(仅测试):`XOPP_NOTEBOOK_SELFTEST=a3-edit` 通过真实文本选择 + heading action
  修改文档;`XOPP_A3_EDITS`/`XOPP_A3_EDIT_INTERVAL_MS` 控制次数/间隔。
- HUMAN:真实 UI 下切换 combo 后 spinner 灰化、键盘操作、不同 window manager 的
  focus-out 语义、OneDrive 等目录的写入噪音。

---## 2026-12-05 — **P8 通过:Notion 扁平通透侧栏**

- 提交:`P8`（本轮唯一 commit,hash 见最终汇报/git log）。
- 设计语言最终收敛为 **Notion flat**:无卡片、无阴影、无 accent bar、无 folder icon、无彩色方块;
  旧的 P2.7/P3.5 卡片 tokens 已从 07 删除,07 只剩这一套设计语言。
- 实现:
  - panel transparent + 8 px gutter;header 32;search 30/radius7;footer 34;
  - `NOTEBOOKS` / `ON THIS PAGE` section labels(10/600/uppercase/.08em,padding 12/6/6);
    唯一 hairline 在 ON THIS PAGE 上方;
  - rows 34 px flat/radius6/padding 0 8;folder `[chevron][dot][label][count]` 无 icon;
    page `[glyph18@55%][label][meta]`,label 去掉 `.xopp`,tooltip 保留相对文件名;
  - indent base8 + depth*16;page = folder depth+1;
  - hover .04;selected `#EDF2FE`/dark `rgba(88,166,255,.16)`,无 border/accent bar;
    selected page glyph + meta 变 accent;
  - meta 右对齐 11px/.65:folder 直接 `.xopp` 数、当前页 `<n> p`;
    width<240 时整体隐藏,从不 ellipsize;
  - heading rows 30,16px badge/border #C9CED6/9px号,weights 700/600/500,opacity 1/.86/.68,
    indent 12/38/56;collapse 行为不变(chevron 在右)。
- selftest **25/25 PASS**(原 23 项全绿 + `page-label-no-suffix` + `no-folder-icon`;
  第三项“exactly one selected class after expand/collapse”由既有 `selection-single-row` 覆盖):
  - `page-label-no-suffix`: `label="openme" tooltip="NotebookA/Section1/openme.xopp"`
  - `no-folder-icon`: `folderRows=2 folderIcons=none`
  - `row-pitch-uniform`: `pageRows=3 min=34 max=34 spread=0`
  - `dpi-metrics`: `minHeightToken=34 measuredHeader=34 folderIcon=none pageGlyph=18 labelsEllipsize=END`
  - `selection-single-row`: `1/1/1`
- 截图:`P8-300-light.png`、`P8-300-dark.png`、`P8-selected-300.png`、`P8-200-light.png`;
  额外 `P8-other-tabs.png` 证明其它四 tab 未变。
- 上游 baseline **不变**(Sidebar +2 / ActionDatabase +114 / mainmenubar +14 / AutosaveJob +136/-38);
  无新文件。
- HUMAN:真实 hover/点击手感、真实 150% DPI、200px 下内容取舍的观感、键盘 focus 观感。

---

## 2026-12-05 — **P6.3 通过:heading actions 不再静默**

- 提交:`77533f0` P6.3 heading actions report a missing target instead of silently changing the default font。
- `ActionDatabase.cpp`:目标判定 `selection` / `editor` / `none`;none 时不调用 `fontChanged`,
  改为非模态 GtkPopover 提示(`Select text or open a text editor before applying a heading`),
  并在 main window 上递增 `xopp-heading-hint-count` + 日志 `XOPP-HEADING-HINT: shown target=none count=N`。
- 有 target 时仍走 `Control::fontChanged()` 单 undo 步;每次 action 都记
  `XOPP-HEADING-ACTION: <name> target=<selection|editor|none>`。
- 选用 popover 的原因:`Control::statusbar` 无公开 API、项目无现成 infobar/toast;
  `XojMsgBox` 是模态的最后手段,故不用。
- selftest `heading-actions-no-target` 扩展为断言 hint 计数增加、默认字体不变、页数不变:
  `hintDelta=2 marker=XOPP-HEADING-HINT pages=5 fontUnchanged=yes` PASS;全表 23/23 PASS。

## 2026-12-05 — **A1 通过:in-place 自动保存**

- 提交:`0ee1635` A1 in-place autosave with one-generation `.bak`。
- `AutosaveJob.cpp`:
  - 有路径:`<doc>.xopp` → `<doc>.xopp.bak`(覆盖一代)→ `<doc>.xopp~` → `safeRenameFile` 覆盖;
    成功后 `UndoRedoHandler::documentSaved()`,不调用 `setLastAutosaveFile(doc)`。
  - 未命名:仍写 `Util::getAutosaveFilepath()` sidecar。
  - 失败回落到 sidecar;错误只报一次(static `std::atomic`);清理临时 `.xopp~`。
  - 测试 hook:`XOPP_AUTOSAVE_SELFTEST=run` 排入恰好一个 job,正常路径无行为。
- 验收 8 项:1/2/3/4/5/8 **PASS**;6(正常保存后无 stray)、7(autosave 后 Ctrl+Z)为 **HUMAN**。
  关键证据:hash changed / bak equals before / sidecar exists(untitled)/ read-only 原文件不变且错误 once /
  `documentSaved` 日志 / 硬关闭后 `.xopp` 仍存在。
- 偏差:`Control.cpp` setter guard 未加(会新增第二个上游文件,违反本轮 baseline);
  防护落在 AutosaveJob 调用点,回归测试 8 已 PASS。测试 hook 调用增加 ActionDatabase +1 行,
  故新基线 ActionDatabase **+114**、AutosaveJob **+136/-38**。

---

## 2026-12-05 — **P6 通过:row/children sibling + 可折叠标题大纲**

### 提交
- `2be6ca1` P6.1 row/children sibling split (fix selection bleed)
- `df80b8c` P6.2 collapsible hierarchical heading outline

### 完成内容
- **P6.1**:行结构固定为 `GtkListBoxRow > vbox > [.lw-row-header, .lw-row-children]`;
  children 不再是 header 的后代。选中/悬停只画 header;选中态改为显式 `.lw-selected`
  (任何时刻仅一个 header 持有),GTK `row:selected` 仅用于键盘状态、背景透明。
- **P6.2**:标题大纲按 y 构建父子栈树(父 = 最近的前一个严格更小 level;H1→H3 直接挂 H1,
  不造 phantom H2);**缩进来自树深度** 28/42/56,badge 仍显示 1/2/3;
  有子节点时 header 起点左移 18 px,12 px chevron 落在 gutter,badge/label 仍对齐 page text。
  chevron 用独立 12 px GtkEventBox 消费 press/release(GTK3 无 capture controller),
  click 不触发 jump;键盘 Left/Right 折叠/展开,Enter 仍跳转。
  折叠状态 in-memory,key = 当前页内 heading y;换页/换文档清空,不落盘;新节点默认展开。
  搜索仍只过滤文件树,不过滤标题区。
  间距/动效按用户要求冻结:pitch 32、gutter 8、header 32、既有 hover/revealer 时长不变,无新增动画。

### selftest 23/23 PASS(全部旧 19 项保持绿)
新增:
| case | 结果 |
|---|---|
| outline-nesting | PASS `y=80 level=1 depth=0 parentY=-1 | y=300 level=2 depth=1 parentY=80 | y=600 level=3 depth=2 parentY=300` |
| outline-skipped-level | PASS `level=1 depth=0 | level=3 depth=1 parentY=80` |
| heading-collapse | PASS `visibleBefore=3 visibleAfter=2 currentPage=1 h2Y=300`(chevron 真实合成点击) |
| heading-chevron-noleak | PASS `currentPage=1 (expected 1, no jump)` |
| selection-single-row | PASS `selectedBefore=1 afterCollapse=1 afterExpand=1` |
| **RESULT** | **pass=23 fail=0** |

### 证据
`build/evidence/P6-outline-expanded.png`、`P6-outline-collapsed.png`、`P6-selected-single.png`、
`P6.2-selftest.log`、`P6.1-selftest.log`。

### 上游 baseline
**P6 无新增上游 edit,也无新增文件**:仍是 `Sidebar.cpp +2` / `ActionDatabase.cpp +60` /
`mainmenubar.xml +14`,其它上游 0。P6 只在我们的 `notebook/` 文件内实现。

### 仍需 HUMAN
- 真实鼠标点击 heading chevron 的手感(selftest 用 GDK 合成事件,事件盒已消费 press/release)。
- 键盘 Left/Right/Enter 在真实焦点导航下的行为。
- 跳转后折叠状态的视觉节奏;搜索时标题区不过滤的观感。
- hover 手感与真实 150% DPI(延续 P5 的 HUMAN 项)。

---

## 2026-12-05 — **P5 通过:图标 / 搜索 / 展开持久化 / 行距与 DPI**

### 提交(按逻辑拆分)
- `2916872` P5.1 dedicated notebook/section icons
- `d2dfd71` P5.2 notebook search with debounce, shortcuts and result count
- `75cd035` P5.3 persist expansion state in notebook-ui.ini
- `9bde6c1` P5.4 uniform row pitch + DPI metrics + selftest instrumentation
- `ac64823` P5.5 搜索改用 GtkSearchEntry 原生 150 ms 防抖 + selftest 全表压进 timeout 12

### 完成内容
- **图标**:新增 `xopp-sidebar-notebook.svg` / `xopp-sidebar-section.svg` 于 4 个主题目录(共 8 个新文件);
  tab 图标改为 `iconName("sidebar-notebook")`;notebook/section 行加 16 px 类型图标,保留色点;page 仍 14 px
  `text-x-generic-symbolic`。light `#1F2328`,dark `#E6EDF3`,24×24 viewBox / 1.75 stroke。
- **搜索**:GtkSearchEntry(28 px min-height、6 px 上下 margin、clear button);使用其原生 `search-delay` 150 ms 防抖;page 按文件名、
  folder 按目录名匹配;命中页强制祖先可见+展开;`N results`;清空恢复展开状态。Ctrl+F 已被上游 Find
  占用,改用 **Ctrl+Alt+F** 聚焦,Esc 清空。320 行实测过滤 **29 ms**;all 内查询过滤 5–10 ms。
- **持久化**:`notebook-ui.ini` `[expanded]` + 共享 `normalizeRelativePath()`/`escapeKey()`;500 ms 防抖保存,
  文档关闭/析构保存;缺失或损坏→全折叠;不保存滚动位置。
- **行距/DPI**:实测发现 GTK 主题给 list row 的内边距造成 P3.5 截图里的不等 pitch(34/40/36);
  清零 `.lw-row`/`list > row` 的 margin/padding/border 后页面行 pitch **32/32/32,spread=0**。
  header 用 min-height(无固定高度);selftest 记录 header 30 token/实测 32、folder icon 16、page glyph 14、
  label ellipsize END。
- **F(标题颜色预设)**:跳过。颜色需要改 `Text` 的 Color,不能走 P4 的 `fontChanged` 单 undo 路径;
  为不启动文本编辑栈重构,本轮明确不做;07 仍保留预设表供后续。

### selftest 18/18 PASS
原 14 项(expand/open/refresh/override/reset/jump×2/empty/apply-heading-2/outline/no-target/search×2/centers)
全部 PASS;新增:
| case | 结果 |
|---|---|
| icon-present | PASS `theme=light notebook=yes section=yes rowIcon=yes`;dark 单独运行 PASS |
| row-pitch-uniform | PASS `pageRows=3 min=32 max=32 spread=0`(跨嵌套层级) |
| dpi-metrics | PASS `minHeightToken=30 measuredHeader=32 folderIcon=16 pageGlyph=14 labelsEllipsize=END fixedHeight=no` |
| new-file-report | PASS `newIcons=8 newSources=2 upstreamEdits=3 files unchanged` |
| **RESULT** | **pass=18 fail=0** |

两连跑持久化:`persist-save` PASS expanded=2 → `persist-verify` PASS notebook=expanded section=expanded;
文件内容 `notebooka=1` / `notebooka/section1=1`。搜索性能 320 行 29 ms;all 内 filter 5–10 ms;最终 18 项全表在 `timeout 12` 内完成(RC=124)。

### 证据
`build/evidence/P5-icons-light.png`、`P5-icons-dark.png`、`P5-search-active.png`、`P5-expanded-light.png`、
`P5-all-selftest.log`、`P5-search-perf.log`、`P5-row-metrics.log`、`P5-icons-dark-selftest.log`、
`P5-persist-save.log`、`P5-persist-verify.log`。

### 上游 baseline
**P5 未新增上游 edit**:仍只有 `Sidebar.cpp +2`、`ActionDatabase.cpp +60`、`mainmenubar.xml +14`;
8 个 SVG + `NotebookUiState.h/.cpp` 是新增文件,单独计数。README/02 §2/06 §5 已写明。

### 仍需 HUMAN
- 真实鼠标 hover 手感(仍用 `.lw-force-hover` 模拟)。
- 真实 150% Windows 显示器(本机 GDK_SCALE 被忽略;DPI 构造已有 selftest 数据)。
- Ctrl+Alt+F 聚焦、真实键盘打字/防抖 cadence、输入法中文。
- 搜索无结果/超长结果标签观感;右键色菜单。

---

## 2026-12-05 — **P4 通过:H1/H2/H3 标题动作**

### 完成内容
- 三个 action:`win.apply-heading-1/2/3` → 字号 26/20/15(与 P3 检测区间一致);
  快捷键 `<Ctrl><Alt>1/2/3`(确认无冲突);菜单位置在「文本字体...」下方。
- 应用语义选 **(a)**:走 `Control::fontChanged(XojFont)` —— 与字体对话框同一条路径:
  有 `EditSelection` 时 `sel->setFont()` 作为**一个 undo 步**;打开 `TextEditor` 时 `editor->setFont()`;
  同时更新默认文本工具字号。字号之外的**字重/颜色未应用**(`XojFont` 只有 name+size),已在 README/07 标注。
- 无选中/无编辑器时:action 只更新默认工具字号,不碰文档、不崩溃(selftest `heading-actions-no-target`)。
- 上游 diff 放宽(批准):**ActionDatabase.cpp +60**、**mainmenubar.xml +14**、Sidebar.cpp +2 不变;
  `ActionProperties.h` / `Action.enum.h` **0 行**(enum 是生成文件且不在允许清单,故在 ActionDatabase.cpp
  直接注册 `GSimpleAction`)。完整基线见 README、02 §2、06 §4。

### selftest 12/12 PASS
| case | 结果 |
|---|---|
| 原 9 项(expand / open / refresh / override / reset / jump×2 / empty / centers) | 全 PASS |
| apply-heading-2 | PASS `textSize=20 outlineLevel=2 undoable=yes`(选中 12pt 文本 → H2 出现在 outline) |
| outline-h1h2h3 | PASS `rows=3 levels=1,2,3`(26/20/15 共存,按 y) |
| heading-actions-no-target | PASS `pages=4, defaultFontSize=15`,无崩溃 |
| **RESULT** | **pass=12 fail=0** |

### 证据
`build/evidence/P4-menu.png`(菜单 + 快捷键)、`P4-selftest.log`。

### 仍需 HUMAN
- 真实键盘按 `Ctrl+Alt+1/2/3` 的手感/焦点(selftest 走 GAction 激活,未模拟按键)。
- 打开 TextEditor 时改字号后的光标/撤销观感(代码路径已接,未做 GUI 自动测试)。
- 字重/颜色预设:本轮明确未做(仅字号)。

### 下一个卡点
P5:精修(专用图标、搜索框、展开状态记忆、150% DPI 人工复核)。

---

## 2026-12-05 — **P3.5 通过:侧栏视觉修复**

按 `P3-headings.png` 的 7 个具体缺陷逐条修,不做泛化"美化":

| # | 缺陷 | 修法 | 证据 |
|---|---|---|---|
| 1 | 标题文字比页面文字左 20 px | 选 (a):标题行加 **12 px 等级 badge**(数字 1/2/3)+ 2 px margin + 6 px gap = 20 px,与 page glyph(14)+gap(6)同列 | 截图;像素目测 ~1 px 内 |
| 2 | "This page" 像禁用标签 | 改为 **THIS PAGE** 区头:11 px、uppercase、letter-spacing .06em、55% opacity、8 px gutter、top 8 / bottom 4、上方 1 px hairline | 截图 |
| 3 | 树与标题区无分隔 | 只保留区头 **上方一条** hairline(`.lw-heading-section` border-top),删掉第二条 | 截图 |
| 4 | header 像第 0 行 | header 加 3% 底 tint(light)/4%(dark)+ 保留底部 hairline;树 margin-top 6 px | 截图 |
| 5 | 行距不匀(嵌套 listbox 双间距) | 2 px 只加在 `.lw-row-header` 的 margin-bottom;删 child-list 的 margin-top 和 row 的 margin-bottom → 所有层级只有一次 2 px | 截图 |
| 6 | page glyph 与 folder dot 不共中心 | 都在 30 px header 内 valign=center;selftest 量到 offset 均 -1 px,delta **0 px** | `P3.5-selftest.log` |
| 7 | 标题行无 hover/selected | 同一 row factory/卡片 CSS;selftest 对 folder+heading 加临时 `.lw-force-hover` 并选中第二个标题行截图,8 s 后移除 | `P3.5-hover-light/dark.png` |

### selftest 9/9
新增 `leading-centers` PASS(dot/glyph 相对各自 header 中心均为 -1,delta=0);原 8 项全 PASS(见日志)。

### 文档更新
- 07 增补 header tint、THIS PAGE 区头、heading badge、2 px 行距口径。

### 下一个卡点
P4:三个标题动作(菜单 + 快捷键;上游 diff 允许放宽,需记录精确行数)。

---

## 2026-12-05 — **P3 通过:页内标题 + 按 y 跳转**

### 完成内容
- 只扫当前页文字元素:字号 25..<27 / 19..<21 / 14..<16 → H1/H2/H3;过滤空/全空白、多行、>120 UTF-8 字符。
- 标题行复用 `NotebookRow` factory(Kind::Heading),缩进 28/42/56、字重 700/600/500;树下方「This page」区,
  无标题时显示 muted「No headings on this page」。
- 跳转:复制 heading 的 page/y → `control->firePageSelected(pageNo)`(Control 无 setCurrentPage,
  这是 XournalView 更新 currentPage 的同一通知路径)→ `scrollAbs(currentX, view->getY()+y*zoom)`;
  不把当前页强行拉回,邻居副作用只记一次日志。
- 刷新:pageSelected / pageChanged / documentChanged / 手动刷新 / 每次树重建后都调用 `refreshHeadings()`。
- `XOPP_NOTEBOOK_SELFTEST=all` 全用例,跑真实 handler 路径(展开/打开/刷新/覆盖/重置/跳转/空状态),无对话框。

### 自测结果(8/8 PASS)
| case | 结果 |
|---|---|
| expand-collapse | PASS `before=expanded after=collapsed` |
| row-activate(openFile) | PASS 打开 `NotebookA/Section1/openme.xopp` |
| refresh | PASS `rows=3->3 folders=2 pages=3` |
| color-override | PASS `notebooka=#123456` |
| color-reset | PASS 移除 |
| heading-jump zoom1 | PASS `targetY=897 actualY=897 currentPage=1 (target)` |
| heading-jump zoom1.5 | PASS `targetY=2113 actualY=2113 currentPage=2 (neighbour)`;副作用日志恰好一次 |
| empty-heading-state | PASS `rows=0 emptyLabelVisible=yes` |
| **RESULT** | **pass=8 fail=0** |

### 证据
`build/evidence/P3-headings.png`、`P3-run.log`(无 Missing/CRITICAL)、`P3-selftest.log`。

### 仍需 HUMAN
- 标题行单击/双击跳转的节奏与动画手感(selftest 走代码路径,不是鼠标)。
- 悬停/选中/暗色观感、右键色菜单、150% DPI(P2.7 已列出)。
- 标题区与长标题省略的观感(截图仅 light)。

### 下一个卡点
P4:H1/H2/H3 一键套用标题样式(字号+字重+颜色预设,判定仍只看字号)。

---

## 2026-12-05 — **P2.7 通过:行卡片系统**

### 完成内容
- 新文件 `NotebookRow.{h,cpp}`:notebook/section/page/heading 全部走**同一个 row factory**;
  行 = `GtkListBoxRow` → vbox → `.lw-row-header`(30 px 卡片)+ (仅 folder)revealer/childList。
- `SidebarNotebook`:header 30 px(根目录派生色点 + basename + 折叠 chevron + hairline)、footer 32 px
  (16 px refresh + `N folders · M pages`)、卡片 CSS(radius 7 / hover / selected 3 px accent bar / expanded chevron)、
  14 px `text-x-generic-symbolic` page glyph;缩进 0/14/28。
- CSS 作用域:所有 selector 前缀 `.lw-notebook`;provider 逐个挂到**我们自己的 widget** context
  (GTK3 per-widget provider 不会继承,故每个自建 widget 都挂;从未 `add_provider_for_screen`),旧 4 个 tab 截图不变。
- 自检脚手架:`XOPP_NOTEBOOK_SELFTEST=othertab` 切换 Page Preview 标签用于截图;P3 扩展为 PASS/FAIL 全用例。

### 验证
| 项 | 结果 |
|---|---|
| 构建 | configure RC=0(新增 factory .cpp);build 5/5 → 4/4 RC=0;install RC=0 |
| 亮色 | `P2.7-after-light.png` |
| 暗色 | `P2.7-after-dark.png`;sidebar bg `#1C1C1C`;色点 contrast 3.18–13.70 |
| 其他 tab | `P2.7-other-tabs.png`(Page Preview 原样) |
| 300+ 行 | 320 页 + current 启动后 ~0.5 s 出树;footer `2 folders · 321 pages`;截图 `P2.7-300rows.png` |
| 长名省略 | 长文件夹名显示 `…`(light/dark 均有) |
| 选中态 | 像素采样:3 px accent bar(`#1F6FEB`)+ selected tint + 7 px radius,无原生蓝 |
| 行高/基线 | header `min-height:30px`;chevron 12 / dot 10/8 / glyph 14,全部 `valign=CENTER` |
| 悬停 | CSS 120 ms 已实现;本机前台锁导致鼠标注入不可靠,**截图未捕获 → HUMAN** |
| 150% DPI | `GDK_SCALE=1.5/2.0` 在 Windows GTK3 后端被忽略(bounds 仍 1280×1560);布局全 DIP,**真 150% 需人工** |

### 规格未覆盖的视觉决策
- page glyph 用 stock `text-x-generic-symbolic`;header 根目录点用 `NotebookColors` 对 key `.` 的派生色。
- 选中卡片画在 `.lw-row-header` 而非 `GtkListBoxRow`(展开行内含子树,不能整块高亮);
  为保 8 px gutter 用 `border-left 3px + padding-left 5px` 组合。
- 过渡曲线:GTK3 CSS 解析器对 `cubic-bezier()` 支持有限,selected 也用 `ease-out`。

### 下一个卡点
P3:页内标题 26/20/15 → H1/H2/H3 + `scrollAbs` 跳转 + DocumentListener 刷新 + 完整 selftest。

---

## 2026-12-05 — **P2.5 通过:哈希派生色 + 手动覆盖 + 色点**

### 完成内容
- 新文件 `NotebookColors.{h,cpp}`:手写 FNV-1a 64(注释说明 `std::hash` 不稳定)、GPL 调色板加载与彩色项过滤、
  同层冲突位移、GKeyFile `notebook-colors.ini`(只存手动覆盖)、最小百分号键转义、`temp + g_rename` 原子写、
  WCAG 对比度与仅渲染校正。
- `SidebarNotebook`:notebook 10 px / section 8 px 的 `GtkImage` + CSS 色点;右键(button 3)菜单
  「Change color…」(GtkColorChooserDialog)与「Reset to automatic」;page 行无菜单、无色点。
- **P2 漏洞修复**:页面允许任意深度;root 级 `.xopp` 与 notebook 根 `.xopp` 以 28 px 缩进显示,
  section 内页面 42 px;当前 root 级文档现在会高亮。

### 验证(日志/截图)
| 验收点 | 结果 |
|---|---|
| 1 派生稳定 | RUN1/RUN2 逐项颜色相同 |
| 2 插入稳定 | 加 `第9章` 后 5 个已有文件夹颜色全未变 |
| 3 兄弟分离 | 第1-3章 / 第4章 / 第9章 = `#FFA154 / #FFE16B / #3A9104` |
| 4 覆盖存活 | RUN4 写入 `#123456`,INI 131 B 一条;RUN5 重启后保留,其它仍派生 |
| 5 Reset | RUN6 删除条目,INI 98 B,组合逻辑回到 `#ED5353` |
| 6 root 级页面 | 截图 `P2.5-colors.png`:`current.xopp` 出现且高亮 |
| 对比度 | 全部 ≥ 3.43:1(light sidebar 背景 `#FFFFFF`) |
| 构建/运行 | configure RC=0;build 9/9 RC=0(最终 4/4);install RC=0;run RC=124 |

### 与 08 的偏差(已写回文档)
- GLib 2.90 **没有** `g_key_file_escape_string()/unescape_string()` → 最小百分号转义;已修正 08 §4.1/§6 与 02 §5.5。
- 调色板取 GPL 的彩色子集(8/11):白/灰/黑经对比度校正后趋同,不能作身份色;已记录 02 §5.5。
- 插入不变性只在新节点排序在后时严格成立;撞色且新节点排前时被撞者会位移(08 的 best-effort),已记录。

### 人工复核(右键/对话框未自动注入,**以下未实测**)
1. 右键「数字电路」→ 菜单出现两项;选 Change color… → 选色后色点立即变,INI 多一条。
2. 右键同一行 → Reset to automatic → 色点回到派生色,INI 条目消失。
3. 右键 page 行(如 `mux.xopp`)→ 不应出现菜单。
4. 双击 page 打开、刷新、打开 root 外文件等 P2 交互项仍待人工。
5. dark 主题:代码固定先提亮 15%(仅渲染)并保证对比度 ≥3:1,但本次只有 light 主题截图,未做实机 dark 观感确认。

### 下一个卡点
P3:页内标题扫描(26/20/15 → H1/H2/H3)+ `scrollAbs` 跳转 + DocumentListener 实时刷新。

---

## 2026-12-05 — **P2 通过:文件树**

### 完成内容
`SidebarNotebook` 从 P1 占位 label 换成三级 `GtkListBox` + `GtkRevealer` 文件树:
- 扫描 root 下 `notebook/section/*.xopp`(逐层 `directory_iterator`;跳过 `.` 开头;单目录 >500 项 `g_warning` 并停止该目录;`g_utf8_collate` 排序)
- 文件夹点击展开/收起(`SLIDE_DOWN`,180 / 140 ms),展开状态只在内存;首次建树默认展开第一个 notebook + 第一个 section
- 页面行双击 `Control::openFile(path, cb, 0, false)`;当前行用 `gtk_list_box_select_row()` 高亮
- 底部 flat `view-refresh` 刷新按钮;无文档时显示 `dim-label` 提示
- root 口径:取打开时文档目录;在树内打开页面时**保持不变**(否则树会塌、当前行无法高亮),只有从外部打开 root 外文件才重设(见 01 D4 / 02 §4)

### 验证
| 项 | 结果 |
|---|---|
| 配置/编译 | `configure.sh` RC=0;`build.sh` 3/3 RC=0;`install.sh` RC=0 |
| 运行 | `timeout 12 ...` **RC=124**;截图 `build/evidence/P2-notebook-tree.png`,日志 `build/evidence/P2-run.log` |
| 树 | 数字电路(展开)→ 组合逻辑(展开)→ mux.xopp;汇编语言(折叠);三级可见,刷新按钮可见 |
| 资源 | 无 `Missing`;仅已知 locale 警告 + 测试文档自身缺 `style` 属性的 Parser 警告 |

### 人工复核清单(本机无法可靠注入点击,**以下未实测**)
1. 单击「汇编语言」→ 展开出「第1-3章 / 第4章」,再单击收起;观察 180 / 140 ms 动画。
2. 双击「mux.xopp」→ 打开该文件(当前文档未改时不应弹保存框);打开后树保持同一 root,该行应高亮。
3. 打开后点刷新按钮 → 树重建,高亮仍在。
4. 打开 root 之外的文件 → 树切换到新 root。

### 下一个卡点
P2.5:自动配色(FNV-1a 派生 + 手动覆盖 INI + 色点)。

---

## 2026-12-05 — **P1.5 通过:scrollAbs 实测**

### 结论(已写入 04,关闭待验证 #1)
| 问题 | 答案 |
|---|---|
| Q1 原点 | y 是**文档布局顶部**起的绝对像素(不是当前页顶部,也不是相对滚动) |
| Q2 公式 | `scrollAbs(x0, pageView(page)->getY() + text->getY() * zoom)`;实际值再夹到 `[0, upper − pageSize]` |
| Q3 当前页 | scrollAbs 本身只设滚动条;但会经 value-changed → `updateVisibility()` 间接改当前页,取「可见面积最大页」,**不保证等于目标页** |

### 怎么测的
临时探针(调试按钮 + 自动一次性)放在 `SidebarNotebook` 内;4 页 612×792 测试 `.xopp`(每页 y=60/300/700 文字),
zoom=1.0 与 1.5 各测一轮。日志 `build/evidence/P1.5-scrollabs.log`。
- zoom1:页视图 y=`10/817/1624/2431`;文本目标 877/1117/1517,actual 全等,`screenOffset=0`
- zoom1.5:页视图 y=`10/1213/2416/3619`;文本目标 1303/1663/2263,actual 全等,`screenOffset=0`
- 越界目标 5817 → actual **3438 = upper 4817 − pageSize 1379**
- page1 的 y=300 → `current=2`(下一页可见面积更大);回到 0 后 `current=0`

### 文档更新
- `04`:滚动/跳转表改为 ✅;新增「P1.5 实测」节;待验证 #1 标记已验证,写公式 + `file:line`。
- `02`:P3 跳转代码改为实测公式;风险表 scrollAbs 行改为已验证;补两条约束(越界夹取、当前页副作用)。
- 调试代码已删除;`build.sh` 4/4 RC=0、`install.sh` RC=0;二进制回到 P1 大小 126,891,572 B。

### 下一个卡点
P2:文件树(`GtkListBox` + `GtkRevealer`,三级、双击打开、当前行高亮、刷新按钮)。

---

## 2026-12-05 — **P1 通过**

### 做了什么
新增空标签 `SidebarNotebook`(临时复用 `sidebar-page-preview` 图标),`Sidebar::initTabs()` 最前加 1 行注册。
放在最前是刻意的:`updateVisibleTabs()` 选中第一个 `hasData()` 为真的标签,因此启动时默认打开 Notebook 页
—— 这正是目标形态,不是副作用。

### 结果
| 项 | 证据 |
|---|---|
| 新增文件 | `src/core/gui/sidebar/notebook/SidebarNotebook.{h,cpp}`(45 + 39 行) |
| 上游改动 | `src/core/gui/sidebar/Sidebar.cpp` **+2 行**(include + addTab) |
| 配置 | `configure.sh` RC=0(GLOB 收录新 `.cpp`);`build.sh` **10/10** RC=0,21 s |
| 安装 | `install.sh` RC=0,`install/bin/xournalpp.exe` 126,891,572 B |
| 运行 | 侧栏第 1 个标签显示 `Notebook sidebar placeholder`;截图 `build/evidence/P1-notebook-tab.png` |
| 无资源告警 | 启动日志无 `Missing` 资源文件告警;唯一告警是已知 mingw locale 问题 |

### 验证方式说明
本机 `%LOCALAPPDATA%\xournalpp\settings.xml` 是 `showSidebar=false`、`sidebarWidth=50`,
截图时**临时**改成 `true` / `300`,并把 P0 留下的空 `emergencysave.xopp` 挪开(否则先弹恢复对话框);
验证后按字节还原(`Get-FileHash` 一致),`xournalpp` 进程已退出。

### 文档更新
- `02` §4 收敛到 `GtkListBox` + `GtkRevealer`;§5.5 改为 08 的哈希派生 + GKeyFile(去掉 JSON / `GtkCellRendererPixbuf`);§8 验收 7/8、§9 风险同步。
- `01` 新增 D7(控件选型)。
- `04` 新增 P1 运行时事实、侧栏显隐 F12、`updateVisibleTabs` 默认选中顺序。
- `05` 本条 + 待办更新。

### 下一个卡点
**P1.5**:临时调试输出测 `scrollAbs` 坐标原点与页面偏移(04 待验证 #1),结论写回 04 后删除调试代码。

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
- [x] P1:`SidebarNotebook` 空标签出现在侧栏(截图 `build/evidence/P1-notebook-tab.png`)
- [x] P1.5:调试探针 — 实测 `scrollAbs` 坐标语义(结论见 04,日志 `build/evidence/P1.5-scrollabs.log`)
- [x] P2:文件树(笔记本/分区/页面)+ 双击打开 + 当前文件高亮(截图 `build/evidence/P2-notebook-tree.png`;交互待人工复核)
- [x] P2.5:自动配色(笔记本/分区色点、哈希派生 + INI 仅存手动覆盖、手动改色)(截图 `P2.5-colors.png`;右键对话框待人工)
- [x] P2.7:行卡片系统(header/footer、卡片、选中覆盖、暗色、长名省略)(截图 `P2.7-*.png`;hover/150% 需人工)
- [x] P3:页内标题扫描(字号分级)+ 点击按 y 跳转 + DocumentListener 实时刷新(selftest 8/8;截图 `P3-headings.png`)
- [x] P3.5:侧栏视觉修复(标题对齐、THIS PAGE 区头、header 卡片、统一 2px 间距、hover 伪状态截图)(selftest 9/9;截图 `P3.5-*.png`)
- [x] P4:H1/H2/H3 一键标题动作(菜单 + 快捷键)(selftest 12/12;截图 `P4-menu.png`;字重/颜色未做)
- [x] P5:图标 / 搜索 / 展开持久化 / 行距与 DPI(selftest 18/18;截图 `P5-*.png`)

## A 线(与侧栏无关,可并行/独立分支)

- [x] A1:**真自动保存** —— 就地原子覆盖原文件,不再生成 `.autosave.xopp` 副文件。
      见 `09-autosave.md`。⚠️ `deleteLastAutosaveFile()` 会无条件删文件,
      就地模式下**绝不能**调用 `setLastAutosaveFile(doc->getFilepath())`。
- [x] A3:VS Code 风格四模式(off / on change / after delay / on window change)。
- [x] A4:「更改时」事件驱动即时保存 + 0.1–10 s 可调节流(默认 0.3 s)。
- [-] A2:空闲防抖(编辑停止后 3 秒保存)—— 已被 A4 + `AFTER_DELAY` 覆盖,不做。

