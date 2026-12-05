# 自动保存(A 线: A1 写盘 + A3 模式)

> **状态(2026-12-05): A1 + A3 完成。**
> A1 的写盘路径不变:有路径文档就地原子覆盖 + `<name>.xopp.bak`;未命名文档写
> `~/.cache/xournalpp/autosaves/<pid>.xopp`;失败回落 sidecar 且只报错一次。
> A3 只增加「何时触发」的模式选择;所有模式最终都进同一个 `AutosaveJob`。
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
| `ON_CHANGE` | On change / 更改时 | 修改后尽快保存;节流:同一文档最多每 **2 s** 一次,且只在确实 modified 时 |
| `AFTER_DELAY` | After delay / 延迟后 | 最后一次修改后 `autosaveDelay` 秒保存;默认 **5 s**,范围 **1..600** |
| `ON_WINDOW_CHANGE` | On window change / 窗口切换时 | 主窗口失焦时,若 modified 则保存一次 |

所有模式共用 A1 的 `AutosaveJob::run()`:
- 有路径:备份 `<name>.xopp.bak` → 写 `<name>.xopp~` → `safeRenameFile` 覆盖;
- 成功调 `documentSaved()`(清 modified)且不调用 `setLastAutosaveFile()`;
- 失败回落 sidecar;错误只弹一次;
- 未命名文档继续写 `Util::getAutosaveFilepath()`。

---

## 2. 设置持久化 / 默认值 / 迁移

`settings.xml` 只写两个新 key:

```xml
<property name="autosaveMode" value="2"/>
<property name="autosaveDelay" value="5"/>
```

| 情形 | 结果 |
|---|---|
| 新配置(文件不存在) | `AFTER_DELAY`,delay **5 s** |
| 文件有 `autosaveMode`/`autosaveDelay` | 直接使用;delay clamp 1..600 |
| 文件缺 `autosaveMode` | 显式迁移:`autosaveEnabled ? AFTER_DELAY : OFF` |
| 文件缺 `autosaveDelay` | 显式迁移:`clamp(autosaveTimeout * 60, 1, 600)` |
| 迁移后 | 立即 `save()` 写新 key;之后 `save()` 不再写 `autosaveEnabled` / `autosaveTimeout` |

旧 key 只在这一次迁移中读取;新配置/迁移后文件里只有 `autosaveMode` + `autosaveDelay`。
实测:
`autosaveEnabled=true, autosaveTimeout=3` → `mode=2, delay=180`,旧 key 消失。

---

## 3. 调度实现(Control.cpp)

**唯一调度器是既有的 changed-document poll**:
`changeTimout = g_timeout_add_seconds(..., checkChangedDocument)`。

| 模式 | poll 间隔 | 决策 |
|---|---:|---|
| `ON_CHANGE` | **2 s** | modified && 距上次写入 ≥ 2 s |
| `AFTER_DELAY` | **1 s** | modified && 距最后修改 ≥ delay |
| `ON_WINDOW_CHANGE` | 5 s(仅为页面刷新) | 只在主窗口 `focus-out-event` 决策 |
| `OFF` | 5 s(仅为页面刷新) | 不进入 autosave |

- 「最后修改时间」来自既有 `Control::undoRedoChanged()`(每次 undo 栈变化),不新增
  document modification hook。
- ON_CHANGE **没有**新增 notification hook,只是把既有 poll 从 5 s 降到 2 s。
- ON_WINDOW_CHANGE 只增加一个 `focus-out-event` 连接;无其它窗口事件。
- 每次真正写都 `new AutosaveJob(control)` 走既有 scheduler/A1 写盘。

### 判定函数(selftest 不依赖 wall clock)

```cpp
Settings::autosaveShouldWrite(mode, modified,
                              secondsSinceChange,
                              secondsSinceWrite,
                              windowFocused,
                              delay)
```

规则:
- OFF → false;
- ON_CHANGE → `modified && secondsSinceWrite >= 2`;
- AFTER_DELAY → `modified && secondsSinceChange >= clamp(delay,1,600)`;
- ON_WINDOW_CHANGE → `modified && !windowFocused`。

selftest `autosave-mode-matrix` 直接断言这四条路径。

### 日志格式

```
XOPP-AUTOSAVE: mode=<off|on-change|after-delay|on-window-change> action=write|skip reason=<...>
```

每次 poll 在 modified 时输出 skip/write;focus-out 每次输出 write/skip。写 job 内部继续打印
`writing in-place` / `backup` / `in-place success`。

---

## 4. 设置界面

`Save/Load` 页:

- `GtkComboBoxText comboAutosaveMode`:Off / On change / After delay / On window change;
- `GtkSpinButton spAutosaveDelay`:1..600, step 1, label `seconds`;
- spinner 只在 `AFTER_DELAY` sensitive,其它模式灰掉;
- help text 更正为:自动保存**原地**写入,旁边保留一代 `name.xopp.bak`;未命名写
  `~/.cache/xournalpp/autosaves`;
- zh_CN 全部新 msgid 有中文;截图 `build/evidence/A3-preferences.png`。

---

## 5. 为什么不做 A2(空闲防抖)

`ON_CHANGE` 已经是「有修改就尽快保存,最多 2 s 一次」;它天然覆盖了 A2 想解决的
「连续输入时不要每个事件都写」问题。再叠一个 idle debounce 只会:
1. 与 `AFTER_DELAY` 的语义重叠;
2. 增加一个额外 timer/状态机;
3. 让「修改后多久落盘」变得不可解释。

所以 **A2 明确不做**。需要「停手后 N 秒再存」的用户选 `AFTER_DELAY`。

---

## 6. 实机行为(证据)

| 模式 | 操作 | 结果 |
|---|---|---|
| OFF | 编辑 1 次,等 15 s | **0** writes;文件 hash 不变 |
| AFTER_DELAY=5 | 编辑 1 次 | **1** write at ~5.3 s;再等 10 s+ 无写入 |
| ON_CHANGE | 编辑 2 次,间隔 3 s | **2** writes |
| ON_CHANGE | 连续编辑 30 次 / 9 s | **3** writes(≤5,不是每事件一次) |
| ON_WINDOW_CHANGE | 编辑后保持焦点 ~14 s | **0** writes;切走焦点后 **1** write |

回归:
- `.xopp.bak` 保存前版本(hash 与编辑前原文件一致);
- 自动保存后硬 timeout 关闭,文件仍是有效 gzip XML;
- 迁移:mode=2 delay=180,新 key 写回,旧 key 移除。

---

## 7. 已知限制

- 云同步目录会看到频繁写入;用户可切 OFF/ON_WINDOW_CHANGE。
- 同一文件多实例无文件锁,后写覆盖先写。
- ON_WINDOW_CHANGE 依赖主窗口 focus-out;某些窗口管理器把焦点给子窗口时行为需人工确认。
- 未命名文档仍只能写 sidecar,不会被静默命名。
- 自动保存成功会清 modified,关窗口不再提示;`.bak` 是最后一代反悔点。
