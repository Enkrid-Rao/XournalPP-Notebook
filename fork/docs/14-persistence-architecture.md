# 持久化内核重构方案(P20):变更日志 + 后台检查点

> **状态(2026-12-07 21:40):M0 + M1 + 输入守卫已部署到 `C:\Program Files\Xournal++ Notebook` 并验证。**
> **M0**:`PersistenceService` 专用写盘线程、缓冲序列化 + gzip 1、`ReplaceFileW` 原子替换。
> **M1**:页级持久化日志(journal)已实现:页快照 + CRC + seq + 基准文件 SHA-256 绑定,
> 崩溃后打开文档自动重放;结构变化(插入/删除/翻页)使日志失效并改走检查点;
> 日志超 8 MiB 自动触发检查点;恢复临时文件与附带 PDF/图片资产一起复制、加载后清理。
> **输入守卫**:相邻 motion 时间差 >150 ms 且位移 >40 px 时,提交已画笔迹并抑制本次按压的
> 剩余事件,不再把停顿两端连成长直线(日志 `XOPP-INPUT: input gap ...`)。
> **部署验证**:安装包 `xournalpp.exe` 139,920,333 B / SHA-256 `8D5EAB78…`;隔离环境用安装版
> 可复现崩溃恢复(页笔数 861→862),`all` selftest **26/26**;无探针/测试钩子残留。
> 自动保存 ON_CHANGE 现在是「每次改动写 journal,空闲 2 s 再做全量 checkpoint」。
> **尚未完成**:检查点序列化加速(仍约 300 ms–1.4 s/4.3 MB,后台线程)、fsync 策略、
> 1000 点崩溃矩阵;M3 完成前不宣称最终交付。
> 本方案取代 `13-autosave-performance-diagnosis.md` 里的 P0–P3 补丁式计划。
> 不再「缩短定时器 / 调小间隔 / 限制频率」,而是把**整个持久化路径**从
> 「UI 触发 → 全文档序列化 → 共享渲染线程写盘」改成
> 「变更捕获 → 独立持久化服务 → 增量日志 + 后台检查点」。
> `.xopp` 仍是磁盘上的标准文件;新增的 journal 是对崩溃安全的增量层。

---

## 0. 一句话结论

**问题的根源不是「自动保存太频繁」,而是「保存模型是同步全量的」。**
只要每次保存都必须重建整篇 XML、gzip、拷贝 `.bak`、rename,并且跑在渲染线程上,
无论怎么调节流/模式,都会在某个文档大小、某台机器上复现卡顿与输入断裂。

根治方案:**把「保存」拆成两层**——

1. **Journal(变更日志,毫秒级、O(变化量))**:每次修改只把**受影响的页**序列化后
   append 到独立日志文件,由专用线程完成,UI/渲染线程完全不参与;
2. **Checkpoint(后台检查点,分钟级、O(文档))**:在空闲/定期/手动保存时,
   用**快照**在后台重建完整 `.xopp`,原子替换,然后回收日志。

自动保存的所有模式今后只决定「何时 checkpoint」;而「写入安全」由 journal 立即保证。
这样无论文档多大,书写时都不会因为保存而加载、掉帧或断笔。

---

## 0.1 M0 已落地(基础设施层,非最终形态)

已实现并验证(2026-12-06):

| 项 | 实现 | 实测 |
|---|---|---|
| 保存线程 | 新 `PersistenceService` 专用 GThread + 队列;autosave 不再进 `XournalScheduler` | 保存期间渲染线程无排队 |
| 序列化 | `GzOutputStream` 256 KiB 缓冲 + gzip level 1 | 4.3 MB XML:366–481 ms → **275–284 ms** |
| 原子替换 | Windows `ReplaceFileW(temp,target,bak)`;不再整文件 copy `.bak` | `.bak` 为上一代,主文件有效 gzip XML |
| 并发写 | `Control::saveMutex` 串行化自动保存与手动 `SaveJob` | 两路径不会同时写同一文件 |
| 生命周期 | `clearPending()` 在换文档时丢弃未运行任务;关闭时 stop+join | 换文档/退出无残留任务 |
| 回归 | 全量 selftest | **26/26 PASS**,UI stall **0** |

> M0 只移除了「保存阻塞渲染/UI」与「整文件拷贝」;单次保存仍是全量的(约 275 ms/4.3 MB),
> 且没有崩溃日志。**O(变化量)与崩溃安全由 M1/M2 完成,不能把 M0 当作最终交付。**

## 0.2 M1 已落地:页级持久化日志

实现(`src/core/control/JournalManager.{h,cpp}` + `SaveHandler::savePageSnapshot`):

- **日志位置**:`<state>/xournalpp/journals/<sha256(规范化文档路径)>.journal`
  (状态目录,不污染用户文档目录;删除不影响 `.xopp`)。
- **头**:`XOPPJNL 1 <sha256(基准 .xopp 原始字节)>`;恢复前重新计算基准哈希,不匹配即丢弃,
  避免把旧改动套到被外部修改的文件上。
- **记录**:`u32 len | u32 crc32 | u64 seq | u32 pageIndex | <page> XML`;逐条 flush,
  尾部撕裂/CRC 错只丢弃该条及之后。
- **写入时机**:每次撤销栈变化 → `markPage(index)` → 持久化线程 `flush()` 序列化该页
  (普通页约 1.1 MB XML)并追加;同一时刻只允许一个 flush 任务,连续改动自动合并。
- **恢复**:打开文档前读出最新页快照,把基础 `.xopp` 解压成 XML,按页码替换
  `<page>...</page>` 后写临时 `.xopp`;加载后把文件路径改回原文件、加
  `EmergencySaveRestore` 撤销动作标记为已修改,并清理临时文件。
- **资产**:恢复文件与原文件同目录;附带 PDF/图片按 `<原文件>.bg*` 复制为 `<临时文件>.bg*`,
  页快照的附件编号按全局页序计算,避免把别的页图片套过来。
- **结构变化**:插入/删除/移动页无法用页快照表达 → 丢弃日志 + 立即排队全量检查点;
  撤销/重做导致的页数变化也会在 flush 时通过页数比较检测。
- **容量**:日志超过 8 MiB 自动请求检查点,避免「窗口切换时」模式无限增长。
- **检查点语义**:ON_CHANGE 每次改动先写日志;空闲 2 s 或日志满 8 MiB 或距上次检查点
  30 s 才做全量 `.xopp` 检查点。AFTER_DELAY/ON_WINDOW_CHANGE 仍按各自时机检查点。

已验证(2026-12-07,隔离配置):

| 场景 | 结果 |
|---|---|
| 笔迹后、检查点替换前 `kill -9` | 重新打开:日志重放 1 页,标题为已修改,检查点后笔数 +1 |
| 检查点完成后再崩溃 | 新基准 + 新日志恢复,笔数正确 |
| 合成页快照替换第 1/2 页 | 仅目标页笔数 +1,其它页不变 |
| 相对路径启动、绝对路径恢复 | 规范化哈希命中同一日志 |
| 伪造/陈旧日志(哈希不符) | 日志被丢弃,正常打开,不套用旧改动 |
| 正常关闭 | 日志文件被删除,下次不触发恢复 |
| 结构变化(插入页) | 日志删除 → 检查点 → 文件页数 +1、日志重置 |
| `all` selftest | **26/26 PASS** |

> 仍是 M1:日志按「整页」粒度,超大单页文档的日志写入仍随页大小增长(M5 可做元素级);
> 检查点整篇序列化仍约 300 ms(后台线程,不阻塞 UI),M2 再优化。

---

## 1. 设计不变量(必须全部满足,验收即测这些)

| # | 不变量 | 量化 |
|---|---|---|
| I1 | 持久化代码**绝不运行在 UI 线程或渲染调度线程** | debug 构建断言 + 线程白名单 |
| I2 | 输入到绘制的延迟不受保存影响 | p99 相对无保存基线偏差 ≤1 ms;文档 1–100 MB 不变 |
| I3 | 单次变更的持久化成本与文档总大小无关 | 典型笔迹 ≤2 ms 后台 CPU;页级 journal ≤10 ms(700 KB 页) |
| I4 | 渲染/预览任务不会被持久化任务排队 | Render/Preview 因持久化等待 <20 ms(目标 0) |
| I5 | 崩溃丢数据窗口有上限且可解释 | ≤500 ms 或 ≤1 个操作(默认);fsync 策略可配 |
| I6 | `.xopp` 始终是标准 gzip XML,外部工具可打开 | 每次 checkpoint 后用 `gzip -t` + 上游 LoadHandler 校验 |
| I7 | 任何异常(日志损坏、磁盘满、进程被杀、外部改文件)都不产生更坏的数据 | 见 §6 失败矩阵;`.bak` 语义保留 |
| I8 | 内存/磁盘占用有界 | 队列 ≤32 MB;journal ≤8 MB 或 60 s 触发 checkpoint |
| I9 | 可观测、可回滚 | 指标/日志 + `persistenceBackend=legacy|journal` 开关 |

---

## 2. 目标架构

```
┌──────────────────────────── UI 线程 ────────────────────────────┐
│ 输入/UndoRedo/PageController                                    │
│   │ 变更完成(笔画结束、删除、改字号、翻页结构变化…)              │
│   ▼                                                             │
│ ChangeCapturer: 标记 dirty page / 记录结构事件(只做 O(1) 记账)   │
│   │  (不序列化、不写盘、不持锁)                                  │
└───┼─────────────────────────────────────────────────────────────┘
    │ 无锁队列(SPSC/MPSC,有界,合并)
    ▼
┌────────────────── PersistenceService(专用线程) ──────────────────┐
│  JournalWriter                     CheckpointEngine              │
│   - 取 dirty 页,短锁 clone        - 页级快照(逐页 clone)        │
│   - 序列化该页 XML                 - 缓冲序列化整篇 + gzip(level 1)│
│   - append 记录 + CRC + seq        - temp → ReplaceFile 原子替换  │
│   - 每 ≤500 ms fsync              - 回收 journal(≤seq 的记录)    │
│   - 结构事件按序追加               - 完成后通知 UI(仅状态显示)   │
└───────────────────────────────┬──────────────────────────────────┘
                                ▼
        `<doc>.xopp`(标准文件) + `<cache>/xournalpp/journals/<hash>.journal`
```

关键:UI 线程只做「哪页脏了」的记账;真正序列化、压缩、磁盘 I/O、快照拷贝
全部在 PersistenceService 线程。渲染/预览仍用原 `XournalScheduler`,两者零共享。

### 2.1 为什么是「页级 journal」而不是「元素级」

| 粒度 | 每次变更成本 | 实现风险 | 说明 |
|---|---|---|---|
| 整篇(现状) | O(doc),0.4 s @4 MB | 低 | 不可接受 |
| **页级** | **O(页),典型 5–20 ms** | **中低** | 本方案采用;页是最小可独立校验/重放的单元 |
| 元素级 | O(元素),<1 ms | 高 | 需要稳定 element id、所有 undo action 映射;留作 M5 可选优化 |

页级已经能把 4.3 MB 文档的单次持久化从 366–481 ms 降到 **5–20 ms**,且完全后台化;
元素级只是进一步压低 CPU,不是解决症状的必要条件。**不做过度设计。**

### 2.2 页身份与顺序

- 加载 `.xopp` 时按 **(pageIndex, layerIndex, elementIndex)** 枚举,给每页分配会话内稳定
  `PageId`(u32,从 1 递增);结构事件(插入/删除/移动页)按 PageId 记录。
- Journal 里的页快照带 `PageId`;页移动只记结构事件,不重发内容。
- 新页创建记录 `PAGE_INSERT(pageId, afterPageId, pageXml)`。
- 删除页记录 `PAGE_DELETE(pageId)`;之后的页快照若属于已删页,恢复时忽略。
- 恢复完成后按当前页顺序重建 Document;顺序与崩溃前一致(结构事件按 seq 应用)。

---

## 3. Journal 格式与写入协议

### 3.1 文件布局

- 位置:`<state>/xournalpp/journals/<sha1(docPath)>.journal`(不进用户文档目录,
  不干扰 OneDrive/git;路径与基准文件绑定)。
- Header(32 B):
  ```
  magic "XJNL" | u16 version=1 | u16 flags | u32 baseSeq | u64 baseSize | u64 baseMtimeNs | u32 baseHash32
  ```
  `baseHash32` = 基准 `.xopp` 前/中/后采样 CRC,用于检测外部改文件。
- Record:
  ```
  u32 length | u32 crc32(payload) | u64 seq | u8 type | u8 reserved[3] | payload
  ```
  type:`PAGE_SNAPSHOT=1`、`PAGE_INSERT=2`、`PAGE_DELETE=3`、`PAGE_MOVE=4`、
  `DOC_META=5`(背景/PDF 附件等)、`CHECKPOINT_MARK=6`、`JOURNAL_END=7`。
- payload 使用与 SaveHandler 相同的 XML 片段(页节点/事件参数),可读可测;
  journal 不整体 gzip,单条 payload 可选 deflate(flag),保持 append 速度。

### 3.2 写入与 fsync

1. JournalWriter 收到 dirty page → 在 **短锁** 下 clone 该页(仅该页,几毫秒),
   释放锁后序列化/压缩;
2. 按 seq 顺序 append;写满一个 record 后更新内存 `durableSeq`;
3. fsync 策略:`fsync` 线程每 250 ms 或积压 ≥1 MB 时执行一次;关闭/失焦/切文档强制 fsync;
4. 若 append 失败(磁盘满/权限):service 进入 `DEGRADED`,通知 UI 显示一次错误,
   继续在内存中保留 dirty 页并降级到「关闭时全量保存」;不阻塞输入。

### 3.3 与 checkpoint 的并发

- CheckpointEngine 取 **快照点 seq = S**(原子读),逐页 clone(每页短锁),后台写
  `temp.xopp`;写完后 `ReplaceFile(temp, target)`。
- 写基文件期间 journal 继续 append(seq > S);replace 成功后删除 ≤S 的记录
  (逻辑截断:重写剩余记录到新 journal 文件再原子替换,避免原地搬移)。
- 崩溃发生在 replace 前后任一时刻:
  - replace 前:基文件还是旧版,journal 含 >旧 baseSeq 的全部记录 → 可恢复;
  - replace 后、journal 截断前:新基文件已含 ≤S 的修改,journal 里 ≤S 的记录会被
    恢复逻辑按 `baseSeq` 过滤掉(幂等);不会重复应用。
- 恢复逻辑因此是幂等的:`journal` 只应用 `seq > baseSeq` 且属于当前 doc 的记录。

---

## 4. 生命周期与触发策略

```
打开文档
  → 读 .xopp → 读 journal(若 hash 匹配)
      → 有有效记录:重放 → 标记 dirty → 静默恢复(状态栏/日志提示)
      → 无/不匹配:丢弃(或询问用户) 
  → PersistenceService.start()
书写
  → 每笔结束只 markDirty(pageId) → 队列(合并同页)
  → JournalWriter 200 ms 内 coalesce 并 append
空闲/定时/手动保存
  → checkpoint(后台;默认:空闲 2 s 且最近 1 次 checkpoint ≥5 min,或 journal ≥8 MB)
关闭/失焦/崩溃
  → 关闭:强制 checkpoint + fsync + 删除 journal
  → 失焦:可选 checkpoint(由 autosave 模式决定)
  → 崩溃:下次打开按 journal 恢复
```

**autosave 模式的语义重定义**(设置项文案不改,行为变清晰):

| 模式 | 新语义 |
|---|---|
| 关闭 | 不写 journal、不 checkpoint;仅手动保存 |
| 更改时 | 变更立即进 journal(≤500 ms 持久);后台 checkpoint 按空闲/定期 |
| 延迟后 | journal 仍立即写;checkpoint 在停止修改 N 秒后 |
| 窗口切换时 | journal 始终写;checkpoint 仅在窗口失焦时 |

—— 也就是说「立即保存」不再等于「立即全量写盘」,两者彻底解耦。

---

## 5. 快照与序列化(性能部分)

1. **页快照**:clone `XojPage`(共享底层元素?元素可变,必须深拷贝该页元素)。
   逐页 clone,单页典型 <5 ms;大页(>10 k 元素)可退化为「该页脏,checkpoint 直接读」。
2. **整篇 checkpoint 序列化**:
   - 给 `OutputStream` 增加 **1 MB 写缓冲**(或先写 `std::string`,再一次 `gzwrite`),
     消除逐节点小写开销(实测这是 354–468 ms 的主因);
   - gzip 级别 = 1(实测 4.3 MB:17 ms vs 40 ms;体积 2.17 vs 1.35 MiB,设置项可切换);
   - 目标:4.3 MB XML 整篇保存 **≤100 ms**(后台线程,不占渲染)。
3. **原子替换**:Windows 用 `ReplaceFileW`;POSIX 保持 `rename`。不再整文件拷贝 `.bak`。
4. `.bak` 语义改为:**每次 checkpoint 前把旧文件重命名为 `.bak`**(rename 而非 copy),
   零额外 I/O,保留一代回滚。

---

## 6. 失败矩阵(必须实现并测试)

| 场景 | 行为 | 数据结果 |
|---|---|---|
| 进程被 kill -9 | journal 有 ≤250 ms 未 fsync 部分可能丢 | 恢复到最后一个完整 record;已 fsync 的不丢 |
| Record 撕裂/CRC 错 | 忽略该 record 及之后(日志尾部) | 恢复到前一条;记录 corrupted 指标 |
| journal header 与 `.xopp` 不匹配(外部改文件) | 丢弃 journal,正常打开 `.xopp` | 不覆盖外部修改 |
| 磁盘满/写 journal 失败 | DEGRADED;关闭时尝试 checkpoint;UI 提示一次 | 内存中继续编辑,不阻塞 |
| checkpoint 失败 | 保留 journal;下个周期重试;`.bak` 不受影响 | 可恢复 |
| replace 失败(Permission) | 同 checkpoint 失败;保留 temp 供诊断 | 原文件不变 |
| 崩溃后 journal 重放异常 | 保留 journal 副本,提示用户,回退 `.bak` | 不静默丢数据 |
| 关闭时 journal 删除前崩溃 | 下次打开按 baseSeq 幂等重放 | 无重复修改 |

---

## 7. 可观测性与诊断(内核自带,不是临时探针)

- 指标(每 60 s 一条 `XOPP-PERSIST` 日志 + 可选 JSON):
  `journal.bytes/s`、`journal.fsyncMs`、`checkpoint.count/ms`、`queue.depth`、
  `ui.stallMs`(50 ms 心跳)、`render.waitMs`(调度器回调)、`recovery.records`。
- Debug 构建断言:持久化函数被 UI 线程调用 → `g_error`(直接暴露回归)。
- UI 状态:状态栏小图标(写入中/已持久/降级),不做模态提示。

---

## 8. 验收标准

1. **性能**(`笔记.xopp` 4.3 MB、10 万笔压测文档):
   - 连续书写 10 分钟:UI stall >100 ms 次数 **0**;Render/Preview 因持久化等待 **<20 ms**;
   - 单次 journal append p99 **≤10 ms**;checkpoint 后台 CPU **≤100 ms**;
   - `.xopp` 打开/导出结果与旧路径逐字节语义等价(元素/页/背景/附件)。
2. **崩溃恢复**:随机 1000 个 kill 点(含 journal 写、checkpoint replace、截断),
   恢复成功率 **100%**,丢失 ≤500 ms;恢复后文档树 hash == 预期状态 hash。
3. **兼容**:旧版本 Xournal++ 可打开 checkpoint 后的 `.xopp`;删除 journal 后文件仍完整;
   外部修改 `.xopp` 后 journal 被安全丢弃。
4. **边界**:100 MB / 10 万笔画文档;磁盘满;只读目录;网络盘;两个实例同一文件。
5. **回归**:原 `all` selftest 26/26;手动保存/另存/关闭/恢复对话框路径不变。

---

## 9. 里程碑与工作量(单工程师估算)

| 里程碑 | 内容 | 工期 | 可验证产出 |
|---|---|---|---|
| **M0 骨架** | `PersistenceService` 线程/队列/生命周期;现有全量保存迁出 `XournalScheduler`;debug 线程断言;指标 | 2 天 | 渲染不再被保存排队(止血,但不是最终形态) |
| **M1 Journal** | 页脏标记、页快照、journal 格式/CRC/fsync、崩溃恢复、`baseSeq` 绑定 | 5–6 天 | kill -9 测试通过;书写时保存成本 O(页) |
| **M2 Checkpoint** | 后台全量快照、缓冲序列化、gzip1、ReplaceFile、`.bak` 改名、journal 回收 | 4–5 天 | 4.3 MB 文档 checkpoint ≤100 ms;`.xopp` 兼容 |
| **M3 强化** | 失败矩阵全实现、模糊/撕裂测试、1000 点崩溃测试、边界压测、线程断言 CI | 4–5 天 | §8 全绿 |
| **M4 交付** | 设置项/状态 UI/日志、feature flag 默认切换、文档、安装包 | 2–3 天 | 默认启用 journal 后端,可一键回滚 |

合计 **18–24 个工作日**(约 4 周)。可选 M5 元素级 journal(+1–2 周,非必需)。

> 与 P19 的补丁方案相比:不再依赖「调间隔 / 限制频率 / 猜触发时机」;
> 症状由架构消除,而不是被压制。M0 已能先消除「渲染排队 → Loading」,
> 但真正的数据安全与 O(变化) 成本在 M1/M2。

---

## 10. 为什么不做另外两种「更彻底」的存储

| 方案 | 内容 | 结论 |
|---|---|---|
| 每页独立文件 / 自定义容器 | 每页一个文件或 zip 条目,只改脏页 | 破坏 `.xopp` 单文件可移植性;需要导入/导出与全量迁移;对用户分享、云盘、旧版本不友好。**不采用** |
| SQLite 作为主存储 | ACID、O(变化)、天生崩溃安全 | 用户文件不再是 `.xopp`,外部工具/上游/网盘全部失效;需要长期迁移策略。**不采用**(可作为未来只读缓存) |

本方案保留 `.xopp` 作为唯一可移植真相,journal 只是**崩溃安全的增量缓存**,
删掉 journal 不会损坏文档——这是数据安全上最保守的选择。

---

## 11. 与现有代码的接缝(实施落点)

| 模块 | 改动 |
|---|---|
| `Control` / `Document` 生命周期 | 创建/销毁 `PersistenceService`;打开时恢复 journal;关闭时 checkpoint |
| `UndoRedoHandler` / 页面操作 | 变更后 `markPageDirty(pageId)` 或提交结构事件(唯一变更入口) |
| `SaveHandler` / `XmlNode` | 抽出「序列化到缓冲」接口;gzip level 配置 |
| `AutosaveJob` | 退役:由 PersistenceService 的 checkpoint 取代(保留手动保存 SaveJob) |
| `XournalScheduler` | 持久化任务不再进入;只保留 render/preview |
| `StrokeHandler` | 保留撤销入口,不参与保存;加输入断点守卫(§12) |
| Settings | `persistenceBackend`(legacy/journal,默认 journal)、`journalFsyncMs`、`gzipLevel`、`checkpointIdleS` |
| 测试 | `test/persistence/` 新目录:格式/恢复/撕裂/kill 模拟;CI 线程断言 |

### 12. 输入断点守卫(内核级防御,不是补丁)

即使持久化完全后台化,OS/驱动仍可能偶发停顿。输入层增加不变量:

- 记录每次 motion 的 `GdkEvent time` 与坐标;若相邻事件 `Δt > 150 ms` 且 `Δs > 40 px`,
  **结束当前笔画并丢弃连接段**(记一条 `input.gap` 指标),绝不把停顿两端连成直线。
- 这是通用的「输入不连续保护」,对保存、缩略图、Defender 卡顿都有效;
  阈值可配置,默认不影响正常书写(正常相邻笔迹事件 Δt < 20 ms)。

---

## 13. 立即执行建议

1. **批准架构**:按 M0→M4 实施;`.xopp` 保持标准文件,journal 放缓存目录。
2. **M0 先上线**(2 天):把现有全量保存迁到独立服务线程——先消除「保存 → 渲染排队 →
   Loading」;数据格式不变,可随时回滚。
3. **M1+M2 完成后再改默认**:崩溃恢复与增量日志一起启用,旧路径保留 feature flag。
4. **用户侧证据**(可选但强烈建议):录屏 + 出问题文档,填进 §8 的压测矩阵;
   若确认是 Defender/驱动停顿,§12 的输入守卫会直接兜底。

> 本方案不做「再调一个参数」式的修改:持久化路径、线程模型、数据格式、触发语义、
> 失败处理、验收方法全部重新定义。实施后,自动保存对书写体验应当是**不可感知**的。
