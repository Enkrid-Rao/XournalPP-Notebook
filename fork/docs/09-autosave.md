# 自动保存(A 线:A1 写盘 + A3 模式 + A4 立即保存)

> **状态(2026-12-06):A1 + A3 + A4 完成。**
> A1 的写盘路径不变:有路径文档就地原子覆盖 + `<name>.xopp.bak`;未命名文档写
> `~/.cache/xournalpp/autosaves/<pid>.xopp`;失败回落 sidecar 且只报错一次。
> A3 增加「何时触发」的四模式;A4 把 **更改时(ON_CHANGE)** 从「2 s poll + 2 s 节流」
> 改成 **事件驱动 + 0.1–10 s 可调节流(默认 0.3 s)**:第一次改动 ~毫秒级落盘,
> 连续改动按间隔最多写一次。AFTER_DELAY / ON_WINDOW_CHANGE / OFF 行为不变。
> **没有** `setLastAutosaveFile(docPath)` 防御式 guard,因为 A1 已确认不调用它。

---

## 1. 模式模型(最终)

```cpp
enum class AutosaveMode : int {
    OFF = 0,
    ON_CHANGE = 1,
    AFTER_DELAY = 2,
    ON_WINDOW_CHANGE = 3,
};
```

| 模式 | combo 文案 | 行为 |
|---|---|---|
| `OFF` | Off / 关闭 | 永不自动保存 |
| `ON_CHANGE` | On change / 更改时 | **改动后尽快保存**:第一次改动(或距上次写入已过节流间隔)立即写;连续改动期间最多每 `autosaveOnChangeDelayMs`(默认 **300 ms**,范围 50..10000,UI 0.1..10.0 秒)写一次 |
| `AFTER_DELAY` | After delay / 延迟后 | 最后一次修改后 `autosaveDelay` 秒保存;默认 **5 s**,范围 **1..600** |
| `ON_WINDOW_CHANGE` | On window change / 窗口切换时 | 主窗口失焦时,若 modified 则保存一次 |

所有模式共用 A1 的 `AutosaveJob::run()`:
- 有路径:备份 `<name>.xopp.bak` → 写 `<name>.xopp~` → `safeRenameFile` 覆盖;
- 成功调 `documentSaved()`(清 modified)且不调用 `setLastAutosaveFile()`;
- 失败回落 sidecar;错误只弹一次;
- 未命名文档继续写 `Util::getAutosaveFilepath()`。
- `afterRun()` 现在**成功也会回调**(以前只有错误路径才调),用来释放 ON_CHANGE 的
  「写入进行中」槽;回调经 `AutosaveLifetime` 弱引用检查,窗口销毁后不会再碰 `Control`。

---

## 2. 设置持久化 / 默认值 / 迁移

`settings.xml` 写三个 key:

```xml
<property name="autosaveMode" value="1"/>
<property name="autosaveDelay" value="5"/>
<property name="autosaveOnChangeDelayMs" value="300"/>
```

| 情形 | 结果 |
|---|---|
| 新配置(文件不存在) | `AFTER_DELAY`,delay **5 s**,on-change 间隔 **300 ms** |
| 文件有 `autosaveMode`/`autosaveDelay`/`autosaveOnChangeDelayMs` | 直接使用;delay clamp 1..600,on-change clamp 50..10000 |
| 文件缺 `autosaveMode` | 显式迁移:`autosaveEnabled ? AFTER_DELAY : OFF` |
| 文件缺 `autosaveDelay` | 显式迁移:`clamp(autosaveTimeout * 60, 1, 600)` |
| 文件缺 `autosaveOnChangeDelayMs`(A3 旧配置) | 用默认 300 ms,**不触发**迁移写盘 |
| 迁移后 | 立即 `save()` 写新 key;之后 `save()` 不再写 `autosaveEnabled` / `autosaveTimeout` |

A3 旧配置迁移实测:`autosaveEnabled=true, autosaveTimeout=3` → `mode=2, delay=180`,
旧 key 消失;A4 新增 key 在下次 `save()` 时写入。

---

## 3. 调度实现(Control.cpp)

### 3.1 poll 只负责页刷新与 AFTER_DELAY / 失焦

| 模式 | `checkChangedDocument` poll 间隔 | 决策 |
|---|---:|---|
| `ON_CHANGE` | 5 s(仅页面预览刷新) | 不参与;写入由 `undoRedoChanged()` 事件驱动 |
| `AFTER_DELAY` | **1 s** | modified && 距最后修改 ≥ delay |
| `ON_WINDOW_CHANGE` | 5 s(仅为页面刷新) | 只在主窗口 `focus-out-event` 决策 |
| `OFF` | 5 s(仅为页面刷新) | 不进入 autosave |

「最后修改时间」来自既有 `Control::undoRedoChanged()`(每次 undo 栈变化),没有新增
document modification hook。

### 3.2 ON_CHANGE 事件驱动(核心)

`undoRedoChanged()` → `scheduleOnChangeAutosave()`:

1. `writeQueued`(已有 idle/job 在路上)则直接返回,由写完成回调补写;
2. 距上次写 ≥ 间隔(或从未写过)→ `flushOnChangeAutosave()`;
3. 否则用 `g_timeout_add` 精确等到「上次写 + 间隔」再 flush。

`flushOnChangeAutosave()` 满足条件时**不直接入队 job**,而是:
- 置 `writeQueued = true`、`writeUs = now`;
- `g_idle_add(onAutosaveOnChangeIdle)`;idle 里再确认 modified 后 `queueAutosave()`。

**为什么必须走 idle**:`undoRedoChanged()` 会在 selection action 内部触发,而
Xournal++ 的 selection 会把元素**暂时从 page 的 layer 摘下**,action 结束、清掉 selection
后才放回。A4 初版直接入队,调度线程在一个 action 中间取快照,曾把刚改字号的那条 text
整个漏掉(文件变成空 page)。改成 idle 后快照发生在 action 结束之后,实测文件保留 text。

**选区守卫**:idle 之后仍可能有一个长期存在的 EditSelection(用户选中文字后不取消)。
`Control::setClipboardHandlerSelection()` 维护一个 `std::atomic<bool>`,job 线程在
`AutosaveJob::run()` 开头检查 `isAutosaveSnapshotSafe()`;选区存在就**跳过本轮写**
(`action=skip reason=selection-active`),等 `clearSelection()` 把元素放回、同一个 hook
再调 `scheduleOnChangeAutosave()` 补写。这样不会为了落盘而强行取消用户选区。
测试 hook:`XOPP_A3_HOLD_SELECTION_MS=<ms>` 让 a3-edit 保持选区 N ms,专门验证这条路径。

`AutosaveJob::afterRun()`(UI 线程)→ `onAutosaveJobFinished()`:
- 清 `writeQueued`;
- 若期间又有修改,重新 `scheduleOnChangeAutosave()`(仍受同一节流约束)。

`AutosaveLifetime`(shared/weak token)保证 job 的 afterRun idle 即使在窗口销毁后才执行,
也不会解引用已析构的 `Control`。

### 3.3 判定函数(selftest 不依赖 wall clock)

```cpp
Settings::autosaveShouldWrite(mode, modified,
                              secondsSinceChange,
                              secondsSinceWrite,
                              windowFocused,
                              delay)              // ON_CHANGE 分支恒 false(不再由 poll 决定)
Settings::autosaveOnChangeShouldWrite(modified,
                                      writeQueued,
                                      msSinceWrite,   // <0 = 从未写过
                                      intervalMs)
```

ON_CHANGE 规则:`modified && !writeQueued && (从未写过 || 距上次写 >= interval)`。

selftest `autosave-mode-matrix` 直接断言这两组纯函数(首改、到达间隔、未到间隔、
写入中、未修改,以及 OFF/AFTER_DELAY/ON_WINDOW_CHANGE)。

### 3.4 日志格式

```
XOPP-AUTOSAVE: schedule mode=<mode> poll=<n>s throttle=<n>ms
XOPP-AUTOSAVE: mode=<off|on-change|after-delay|on-window-change> action=write reason=<...>
```

ON_CHANGE 只在真正写时输出 `write reason=on-change`;被节流时不再刷屏。
写 job 内部继续打印 `writing in-place` / `backup` / `in-place success`。

---

## 4. 设置界面

`Save/Load` 页「自动保存」:

- `GtkComboBoxText comboAutosaveMode`:关闭 / 更改时 / 延迟后 / 窗口切换时;
- `spAutosaveDelay`:1..600 秒,只在 `AFTER_DELAY` sensitive;
- `spAutosaveOnChange`:0.1..10.0 秒(step 0.1),只在 `ON_CHANGE` sensitive;
- help text 未变:自动保存**原地**写入,旁边保留一代 `name.xopp.bak`;未命名写
  `~/.cache/xournalpp/autosaves`;
- 截图:`build/evidence/A4-preferences-on-change.png`(更改时 0.3 可编辑、延迟后灰)、
  `build/evidence/A4-preferences-after-delay.png`(切到延迟后 5 可编辑、更改时灰)。

---

## 5. 为什么仍然不做 A2(空闲防抖)

A4 的 ON_CHANGE 已经是「有修改就尽快写,最多每 0.3 s 一次」:
- 首次改动毫秒级落盘,**没有**「等停手」延迟;
- 连续输入时写次数有上界,不会每个事件写一次。

再叠一个「停手 N 秒才写」的 idle debounce 只会:
1. 与 `AFTER_DELAY` 的语义重叠;
2. 让「连续写 10 分钟、中间不停手」时完全无法保证落盘;
3. 让「修改后多久落盘」变得不可解释。

所以 **A2 仍然不做**。需要「停手后再存」的用户选 `AFTER_DELAY`。

---

## 6. 实机行为(证据)

测试环境:`XOPP_NOTEBOOK_SELFTEST=a3-edit` 走真实 selection + heading action,
`XOPP_A3_EDITS` / `XOPP_A3_EDIT_INTERVAL_MS` / `XOPP_A3_HOLD_SELECTION_MS` 控制次数/间隔/
选区保持时长;配置文件用 `XDG_CONFIG_HOME` 隔离,不碰用户配置。

| 模式 / 场景 | 操作 | 结果 |
|---|---|---|
| OFF | 编辑 1 次,等 15 s | **0** writes;文件 hash 不变 |
| AFTER_DELAY=5 | 编辑 1 次 | **1** write at ~5.3 s;再等 10 s+ 无写入 |
| ON_CHANGE(300 ms),A3 旧版 | 编辑 2 次,间隔 3 s | 2 writes,~2 s 节流 |
| **ON_CHANGE(300 ms),A4** | **编辑 1 次** | **1 write,改动后约 2 ms**(日志 `edit=1` 与 `action=write` 同一毫秒级) |
| **ON_CHANGE(300 ms),A4** | 40 次编辑 / 100 ms 间隔 | **16 writes**(≈每 300 ms 一次,不是每事件一次) |
| **ON_CHANGE(300 ms),A4** | 30 次编辑 / 300 ms 间隔 | **30 writes**(每次改动都落盘) |
| **ON_CHANGE(300 ms),A4** | 保持选区 1.5 s 再取消 | 选区期间 **0 writes + `skip reason=selection-active`**;清选区后 ~9 ms **1 write**,文件含该 text |
| ON_WINDOW_CHANGE | 编辑后保持焦点 ~14 s | **0** writes;切走焦点后 **1** write |

回归:
- `.bak` 保存前版本(hash 与编辑前原文件一致);
- 自动保存后硬 timeout 关闭,文件仍是有效 gzip XML,5 页/元素完整;
- **A4 专项**:selection 改字号后落盘文件仍包含该 `<text>`(初版曾丢失,见 §3.2);
  保持选区 1.5 s 时先 `skip`、清选区后补写(日志 `A4-on-change-selection-held.log`);
- 迁移:mode=2 delay=180,新 key 写回,旧 key 移除;
- Preferences 打开/切换模式无 GtkBuilder 警告,spinner 敏感态正确;
- 优雅关闭(WM_CLOSE)exit code 0。

---

## 7. 已知限制

- 云同步目录会看到更频繁的写入(A4 默认 0.3 s);用户可提高间隔、切 OFF 或 AFTER_DELAY。
- 间隔很小时,大文档(几十 MB)会频繁 gzip/写盘;建议 100 MB 级文档把间隔调到 1 s+。
- 同一文件多实例无文件锁,后写覆盖先写。
- ON_WINDOW_CHANGE 依赖主窗口 focus-out;某些窗口管理器把焦点给子窗口时行为需人工确认。
- 未命名文档仍只能写 sidecar,不会被静默命名。
- 自动保存成功会清 modified,关窗口不再提示;`.bak` 是最后一代反悔点。
