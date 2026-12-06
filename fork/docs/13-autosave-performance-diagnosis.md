# 自动保存性能诊断与优化方案书(P19)

> **状态(2026-12-06 22:40):诊断完成。**
> **⚠️ 本文的 P0–P3 是「诊断阶段的补丁式计划」,已被 `14-persistence-architecture.md`(P20)
> 的持久化内核重构方案取代。用户明确要求停止补丁式修改、直接根治;本文的诊断数据、
> 实测结论与证据仍然有效,方案部分仅作历史记录。**
> 结论:自动保存的代价是「每次重建整篇 XML + gzip + 整文件 `.bak` 拷贝 + rename」,
> 单次耗时随文档大小线性增长(实测 XML 1.1 MB ≈ 90 ms,XML 4.3 MB ≈ **370–480 ms**),
> 而且跑在**唯一的后台任务线程**上——渲染、侧栏预览都必须排在它后面。
> 「加载状态 / 掉帧 / 页面 Loading」有明确的代码与实测证据;「突然滑动 + 长直线污渍」
> 需要一次带诊断日志的用户侧复现来锁定最后一环(见 §4.2、§6),本机合成输入未复现主线程卡顿。
> 方案分 P0 止血 / P1 核心 / P2 防污渍 / P3 诊断与回归,详见 §5。

---

## 1. 问题描述(用户反馈)

1. 自动保存发生时界面进入「加载状态」,直接打断书写;
2. 书写出现「突然滑动」,并产生大量污渍(疑似长直线);
3. 把自动保存换成其它模式(延迟后 / 窗口切换时)仍出现同类现象。

涉及设置(用户当前 `%LOCALAPPDATA%\xournalpp\settings.xml`):

```xml
<property name="autosaveMode" value="0"/>            <!-- 截稿时已被用户关成 OFF -->
<property name="autosaveDelay" value="180"/>
<property name="autosaveOnChangeDelayMs" value="300"/>
<property name="emptyLastPageAppend" value="onDrawOfLastPage"/>
<property name="eagerPageCleanup" value="true"/>
<property name="pdfPageCacheSize" value="10"/>
<property name="preloadPagesBefore" value="3"/>
<property name="preloadPagesAfter" value="5"/>
```

## 2. 诊断方法

在**未改动的 master + 临时探针**上做隔离复现(探针已归档,见 §7):

- 探针点:`AutosaveJob` 各阶段耗时、`Document::lock/lock_shared` 等待、`XournalScheduler`
  队列等待与执行耗时、UI 主循环 50 ms 心跳(>120 ms 记 stall)、
  `Layout` 滚动事件/`scrollAbs`、`drawLoadingPage`、笔画 press/release、`emptyLastPageAppend` 判定。
- 配置隔离:`XDG_CONFIG_HOME/XDG_CACHE_HOME/XDG_DATA_HOME` 指向临时目录,不碰用户配置。
- 文档:两份真实文件副本 —— `4.3-2.xopp`(43 页,XML 1.1 MB)与
  `笔记.xopp`(6 页,3381 笔,6 张内嵌图,XML **4.3 MB**)。
- 输入:鼠标合成笔画(数位板驱动无法自动化);高频 undo/redo 制造连续 autosave。

## 3. 实测数据

### 3.1 单次 autosave 的耗时构成(核心证据)

| 文档 | XML 大小 | `prepareSave`(持共享锁) | `saveTo`(XML 序列化 + gzip) | 备份+rename | autosave job 总计 |
|---|---:|---:|---:|---:|---:|
| `4.3-2.xopp` | 1.1 MB | 0.6–2.7 ms | **80–103 ms** | ~5 ms | **86–109 ms** |
| `笔记.xopp` | 4.3 MB | 2.6–6.6 ms | **354–468 ms** | ~5 ms | **366–481 ms** |

- 同一份 4.3 MB XML 用 Python zlib(level 6)单次压缩只要 **40 ms**;level 1 只要 **17 ms**
  (压缩后 2.17 MiB vs 1.35 MiB)。
- 因而 C++ 侧 354–468 ms 的大头不是压缩本身,而是 `XmlNode::writeOut` **逐节点、逐属性**
  调用 `GzOutputStream::write`(4 MB XML ≈ 上百万次小写)的调用/开销,加上 gzip。
- 每次保存还额外做一次**整个文件拷贝**生成 `.xopp.bak`(4.3 MB XML 的 .xopp 约 1.4 MB)。

### 3.2 后台任务被 autosave 独占

`XournalScheduler` 只有**一个**工作线程,autosave 与 `RenderJob`(页面 buffer)、
`PreviewJob`(侧栏预览)共用。实测:

- `笔记.xopp` 保存一次 366–481 ms 期间,渲染/预览任务在队列里等待 **130–470 ms**
  (`job type=2 waited ...` / `type=1 waited 191.4ms`)。
- 启动时即使没有 autosave,渲染任务也互相排队 60–130 ms(说明该线程本身就是瓶颈)。
- 页面 buffer 不存在时 UI 会先画 `Loading...` 并排一个 RenderJob 等它;
  这个「Loading」的持续时间 ≈ 排在前面的 autosave 时长。
  这就是「自动保存时会处于加载状态」的直接来源(A2)。

### 3.3 主线程是否被 autosave 卡住?

- 全程 UI 心跳 >120 ms 仅出现 **1 次**(启动/首次大页面渲染),autosave 期间 **0 次**。
- `Document::lock()` 等待 >20 ms 的次数:**0**(准备阶段持共享锁 3–7 ms,更新信息持排它锁 <1 ms)。
- 长笔画(1.7 s)期间叠加 autosave,笔迹仍连续,未产生长直线。

即:**本机、鼠标输入下,autosave 不会直接阻塞主线程**。
「打断书写 + 突然滑动/污渍」若真实存在,更可能来自 OS 级停顿(Defender 实时扫描、
文件系统/同步盘)或数位板驱动在进程短暂挂起后的坐标回放(见 §4.2)。

### 3.4 排除项:页末自动追加页

用户开了 `emptyLastPageAppend=onDrawOfLastPage`。实测在最后一页画一笔:

```
onDraw append check pdfPages=0 current=5 last=5
onDraw appended new page after 5      → 页数 6 → 7
```

但上游实现里 `automatedInsertion=true` → `shouldScrollToPage=false`:
**页面不会滚动**、当前页不变(日志与截图确认)。
因此「突然滑动」**不是**页末追加页导致(**C1 排除**)。
(副作用:每在最后一页写一笔会多出一个空白页,增加渲染任务,但对滚动无影响。)

### 3.5 其它已确认事实

- 所有模式共用同一条写盘路径,模式只改变「何时写」,不改变「写多贵」——所以换模式
  (延迟后/窗口切换)依旧会卡:只是频率不同。
- 位置记忆(P18)只在打开文档时恢复,保存路径不会调用 `scrollAbs`(**C3 排除**)。
- `.bak`、temp 文件、rename 三次文件事件放大了 Windows Defender 实时扫描的触发面。

## 4. 根因分级

### 4.1 已确认(高置信,有实测)

| 编号 | 根因 | 证据 | 影响 |
|---|---|---|---|
| A1 | 每次保存都**全量重建 XML + gzip**,成本随文档线性增长 | §3.1 表 | 4 MB 文档 ≈ 0.4 s/次 |
| A2 | autosave 与页面渲染、侧栏预览共用**唯一**后台线程 | §3.2 队列等待 130–470 ms | 保存期间渲染排队 → 页面 Loading、掉帧 |
| A3 | 每次保存写三个文件(temp / `.bak` 整文件拷贝 / rename) | `AutosaveJob::writeTo` | I/O 放大,Defender 扫描面 ×3 |
| A4 | 自动保存由笔画结束(undo 栈变化)触发,`ON_CHANGE` 默认 300 ms 节流 | A4 设计/日志 | 连续书写时后台几乎持续在保存 |
| A5 | 最后页书写会自动追加空白页 | §3.4 | 页数增长、渲染任务增多(不是滚动) |

### 4.2 高度可疑(需用户侧复现日志锁定)

| 编号 | 假设 | 机理 | 如何确认 |
|---|---|---|---|
| B1 | Defender/文件系统在写盘时把**整个进程**短暂挂起 | 笔事件积压,恢复后一次性回放 → 长直线「污渍」 | 内置诊断日志 + 录屏;对比关闭实时保护/换目录 |
| B2 | 页面 buffer/PDF cache 清理与保存叠加 | `eagerPageCleanup=true`、`pdfPageCacheSize=10`;滚动/切页触发同步重渲染,排在 autosave 后面 → Loading 更久、手感断档 | 诊断日志中 `drawLoadingPage` 与保存时间相关性;临时关 eagerPageCleanup 对比 |
| B3 | 数位板/Windows Ink 在进程挂起期间的坐标跳变 | 驱动按绝对坐标续传,应用恢复后把跨距连成线 | 换鼠标/换另一台板/驱动模式复现 |

> **说明**:本机合成输入(鼠标)没有复现主线程卡顿,所以不能把「打断/滑动」100% 归因于
> autosave 代码本身;但 A1–A4 是确凿的性能缺陷,且被 autosave 频率放大。
> 方案同时覆盖「消除 autosave 的所有可避免停顿」和「即使发生停顿也不产生污渍」。

### 4.3 排除项

- C1 页末追加页滚动 —— 实测不滚动(§3.4)。
- C2 autosave 持文档锁阻塞 UI —— 锁等待 0 次,准备阶段仅 3–7 ms。
- C3 P18 位置恢复 —— 只在打开文档时执行。

## 5. 方案书

### 5.1 目标与验收标准

| 指标 | 当前 | 目标 |
|---|---:|---:|
| UI 线程因 autosave 阻塞 | 0(本机) / 未知(用户) | **0**,任何情况下 <16 ms |
| 渲染/预览任务被 autosave 排队的等待 | 130–470 ms | **<20 ms**(autosave 不再共享线程) |
| 4.3 MB XML 文档单次保存 | 366–481 ms | **≤100 ms** |
| 自动保存期间连续画线 | 可能断点 | 无断点、无长直线、无 Loading |
| 崩溃丢失窗口 | ≤0.3 s(频繁写) | ≤2 s + 空闲触发,可配置 |

### 5.2 P0 止血(0.5–1 天,低风险,建议立即做)

1. **空闲才写**:记录最近一次输入事件/笔按下状态;有笔按下或最近 800 ms 内有输入 → 推迟;
   停止输入 ≥1.5 s 才真正排入保存。保留「失焦/关闭/切换文档」强制写。
2. **最短间隔**默认从 300 ms 提到 **2000 ms**;同一时刻最多 1 个 pending(现有 `writeQueued`
   改成「合并」而不是补写)。
3. **`.bak` 降频**:每会话第一次保存或每 10 分钟一次,其余只写 temp + rename(或改用
   `ReplaceFile` 原子替换,不整文件 copy)。
4. 保存逻辑仍走现有 `AutosaveJob`,不改写盘格式,风险最小。

预期:正常书写时几乎不会在笔画进行中保存;最坏情况每 2 s 一次。
风险:崩溃时最多丢「1.5 s 空闲 + 2 s」的改动;提供开关可回到旧行为。

### 5.3 P1 核心(2–3 天)

1. **专用保存线程**:`AutosaveJob` 不再 `addJob` 到 `XournalScheduler`,改为独立
   `GThread`/`std::thread` + 单槽队列(或 GTask 线程池);渲染线程永远不被保存占用。
2. **合并写**:保存中若又 dirty,只置位;完成后最多再写一次(避免连续 undo 产生写风暴)。
3. **序列化加速**:给 `XmlNode::writeOut` 加 1 MB 输出缓冲(或先序列化到内存再一次写),
   消除百万次 `gzwrite` 小调用;gzip 级别降到 1–3(实测 4.3 MB:17 ms vs 40 ms,
   文件 2.17 MiB vs 1.35 MiB,可提供设置)。
4. **原子替换**:Windows 用 `ReplaceFileW`(或先 rename 旧→bak,再 rename temp→target),
   去掉整文件拷贝。
5. 保存完成回调保持经主循环(现有 `AutosaveLifetime` 已做安全析构)。

预期:4.3 MB 文档保存 366–481 ms → **60–100 ms**,且完全离开渲染线程。

### 5.4 P2 防污渍(1 天,防御性)

1. **笔画断点守卫**:在 `StrokeHandler::onMotionNotify` 记录上一事件的 `GdkEvent` 时间/坐标;
   若相邻事件时间差 >150 ms 且位移 >阈值(如 40 px),则结束当前笔画/丢弃连接段,
   不把停顿前后的两点连成直线。任何主线程停顿都不会再产生「长直线污渍」。
2. 页面 buffer 保护:保存进行中不执行 `cleanupBufferCache`(或把清理定时器延后到保存完成)。
3. 可选:诊断模式下把被丢弃的段记录到日志,便于后续调阈值。

### 5.5 P3 诊断与回归(0.5–1 天)

1. **内置诊断开关** `XOPP_AUTOSAVE_DIAG=1`:把 §2 的探针输出写到
   `~/.cache/xournalpp/autosave-diag.log`(默认关闭,不影响性能)。
2. 压测:生成 10 万笔画 / 20 MB XML 文档;连续画线 + undo/redo + 滚动 10 分钟;
   断言 UI stall=0、render wait<50 ms、无 Loading、无断笔。
3. 验收表 + 用户侧一次复现(见 §6)。

### 5.6 方案对比与推荐

| 方案 | 做法 | 收益 | 风险/成本 | 结论 |
|---|---|---|---|---|
| A 仅空闲触发 | P0 | 立即止血,书写中几乎不写 | 丢失窗口变大;不解决单次 0.4 s | 先做 |
| **B 专用线程 + 加速 + 合并** | P0+P1+P2 | 保存快 4–5 倍且不占渲染;防污渍 | 改动中等,需回归写盘/备份 | **推荐主线** |
| C 增量保存 | 只重序列化修改页 | 理论最优 | .xopp 是单 gzip 流,需改格式/兼容读取,风险高 | 不做 |

实施顺序:**P0 → P1 → P2 → P3**,P0 可当天上线。

## 6. 需要用户确认/提供

1. 出问题时的一段**屏幕录屏**(或截图):确认「加载」是页面里的 `Loading...` 白块,
   还是 Windows 的转圈/未响应?这决定是 A2 还是 B1。
2. 出问题时的**文档**(哪个 `.xopp`、多大)与**输入设备**(Gaomon 板?鼠标?)。
3. 是否接受 P0 默认开启(空闲 ≥1.5 s 才写、最短 2 s)?
4. 是否接受 gzip 级别 1(文件体积约 +40%,保存快一倍以上)?
5. 是否现在就实施 P0(可当天验证),P1 随后?

## 7. 附录:探针与原始证据

- 探针补丁:`fork/diagnostics/autosave-probe.patch`(只加日志,不改行为)
- 过滤后的原始日志:
  - `fork/diagnostics/probe-bigdoc.log`(4.3 MB XML 文档,含保存阶段/队列等待)
  - `fork/diagnostics/probe-43p.log`(1.1 MB XML 文档)
  - `fork/diagnostics/probe-onDrawAppend.log`(页末追加页实测)
- 复现命令(隔离配置):

```powershell
$env:XDG_CONFIG_HOME='D:\Temp\xopp-diag\config'
$env:XDG_CACHE_HOME='D:\Temp\xopp-diag\cache'
$env:XDG_DATA_HOME='D:\Temp\xopp-diag\data'
build\dist\bin\xournalpp.exe D:\Temp\xopp-diag\doc\big.xopp
# 日志:build\dist\bin\..\ 侧 stderr 重定向 / autosave 诊断开关(P3 落地后)
```

### 7.1 关键日志摘录

```
XOPP-DIAG: autosave lock_shared_wait=0.0ms prepare=2.8ms (pages walk) gzip=467.6ms xml~
XOPP-DIAG: autosave excl_lock_wait=0.5ms update=0.0ms
XOPP-DIAG: job type=3 ran 480.6ms
XOPP-DIAG: job type=1 waited 191.4ms in queue          # 侧栏预览被 autosave 堵住
XOPP-DIAG: job type=2 waited 130.4ms in queue          # 启动渲染排队
XOPP-DIAG: UI stall 166.1 ms                           # 全程唯一一次(启动)
XOPP-DIAG: onDraw appended new page after 5            # 页末追加页(不滚动)
```
