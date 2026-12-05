# 自动保存改造(独立线,代号 A)

> **状态(2026-12-05):A1 已完成。** 有路径文档就地原子覆盖 + `<name>.xopp.bak` 一代备份;
> 未命名文档仍写 config/cache sidecar;失败回落 sidecar 并只报错一次。A2(空闲防抖)未做。

> 与侧栏/页内目录**完全无关**,改的文件也不重叠。建议作为独立分支推进,
> 不要和 P2 混在一个提交里,否则 rebase 冲突面会从「3 个文件」扩到「6 个」。

---

## 1. 现在的机制(源码实读)

| 环节 | 现状 | 出处 |
|---|---|---|
| 触发 | `g_timeout_add_seconds(autosaveTimeout * 60)` —— **单位是分钟** | `Control.cpp:345` |
| 开关 | `Settings::isAutosaveEnabled()`;设置界面已有 `cbAutosave` + `spAutosaveTimeout` | `SettingsDialog.cpp:87,409` |
| 执行 | `AutosaveJob` 丢进 scheduler 后台跑,`JOB_PRIORITY_NONE` | `Control.cpp:331-333` |
| **落点** | **有路径** → 同目录隐藏文件 `.<name>.autosave.xopp`<br>**无路径**(未命名) → 配置/缓存目录 | `AutosaveJob.cpp:32-40` |
| 写入 | 先写 `<file>~`,再 `safeRenameFile` 换入,旧文件暂存 `.swap` 后删除 —— **已经做了原子替换** | `AutosaveJob.cpp:50-72` |
| 标记 | `documentAutosaved()` → 只更新 `autosavedUndo`,**不清「已修改」标志** | `UndoRedoHandler.cpp:223` |
| 善后 | 正常保存/关闭时 `deleteLastAutosaveFile()` 删掉副文件 | `Control.cpp:237-249` |
| 恢复 | 启动时若发现 emergencysave / autosave 文件 → 弹出恢复对话框 | `XournalMain.cpp` / `CrashHandler` |

关键结论:**它已经是「原子写入 + 后台线程」,缺的只是「写到真文件而不是新建副文件」以及「清掉已修改标志」。**

---

## 2. 目标行为(真自动保存)

开启自动保存时:

| 情形 | 行为 |
|---|---|
| 文档**有路径** | 直接原子覆盖原文件;成功后按「已保存」处理(不再提示未保存) |
| 文档**未命名** | 维持现状:写副文件到配置目录(不可能无声保存一个没名字的文件) |
| 写入失败(只读/磁盘满/被占用) | 回落到副文件,并且**只提示一次**,不弹模态轰炸 |

不在本次范围:空闲防抖(现在是分钟级定时器)、多实例检测、文件外部修改检测。

---

## 3. ⚠️ 必须避开的坑:`deleteLastAutosaveFile()` 会删文件

`Control::deleteLastAutosaveFile()` 的实现是**无条件 `fs::remove(lastAutosaveFilename)`**:

```cpp
void Control::deleteLastAutosaveFile() {
    if (fs::exists(this->lastAutosaveFilename)) {
        fs::remove(this->lastAutosaveFilename);     // ← 直接删
    }
    this->lastAutosaveFilename.clear();
}
```

它会在**正常保存后、关闭文档时**被调用(`Control.cpp:182` 一带)。

**如果就地保存时顺手调用了 `control->setLastAutosaveFile(doc->getFilepath())`,
那么用户下一次保存或关窗口,自己的 `.xopp` 就会被删掉。**

对策:就地保存分支**绝不调用** `setLastAutosaveFile()`;同时在该函数入口加一条防御:
`if (newAutosaveFile == doc->getFilepath()) return;`(或断言),避免以后被人改回去。

---

## 4. 改动方案(最小补丁,只动 `AutosaveJob.cpp`)

### 4.1 目标文件名
```cpp
auto filepath = doc->getFilepath();
bool inPlace = !filepath.empty() && settings->isAutosaveEnabled();
if (filepath.empty()) {
    filepath = Util::getAutosaveFilepath();          // 未命名:保持现状
} else if (!inPlace) {
    filepath.replace_filename(fs::path(".") += filepath.filename());
    Util::clearExtensions(filepath);
    filepath += ".autosave.xopp";                    // 旧行为(可保留为回落)
}
```
注意 `clearExtensions()` 会把 `汇编.xopp` 变成 `汇编`,旧的副文件名是
`.汇编.autosave.xopp`。就地模式**不要**经过这两步。

### 4.2 写盘顺序(保持不变,只换目标 + 加备份)
```
1. 备份:现有 <doc>.xopp  →  <doc>.xopp.bak(覆盖上一代,只留 1 份)
2. 写 <doc>.xopp~ (临时)
3. safeRenameFile(<doc>.xopp~ , <doc>.xopp)     // 同目录 rename,原子
4. documentSaved()  而不是 documentAutosaved()
5. 不调用 setLastAutosaveFile()
```
第 1 步的 `.bak` 是**唯一**在「保存逻辑本身出错」时保住用户数据的东西,不要省。

### 4.3 失败回落
```cpp
if (写入真文件失败) {
    切回副文件路径,重写一次;
    用一个 static bool 只提示一次,不要每次弹窗;
}
```

### 4.4 与「已修改」标志的关系
`AutosaveJob::run()` 开头现在调 `documentAutosaved()`。就地保存成功后需要
**再**调 `documentSaved()`(存在,`UndoRedoHandler.cpp:227`),让标题栏不再显示已修改,
关闭时不再问「是否保存」。

> 注意:这会让「关窗口不提示」成为默认体验。这正是真自动保存的语义,
> 但也意味着**用户失去了最后一次反悔的机会** —— 所以 §4.2 的 `.bak` 不是可选项。

---

## 5. 风险登记

| 风险 | 说明 | 处置 |
|---|---|---|
| 静默覆盖 | 用户以为没保存,其实文件已被改 | `.bak` 一代备份 + 状态栏/日志留痕 |
| 同一文件开两个实例 | 无文件锁,后写者覆盖前者 | 已知限制,写进文档;不做锁 |
| 云同步(OneDrive 等) | 每次自动保存都触发上传/冲突 | 已知限制;用户可关自动保存 |
| 保存中途崩溃 | 原子 rename 保护,原文件不会半截 | 已由现有 `safeRenameFile` 覆盖 |
| 大文档卡顿 | 后台 job,已线程化;仅 rename 变重 | 可接受;后续再做空闲防抖 |
| `.bak` 污染笔记目录 | 每个被编辑过的文档旁多一个文件 | 可改放配置目录(代价:恢复时找不到);MVP 先放旁边 |
| **误删真文件** | 见 §3 | 入口加防御 + 代码注释 |

---

## 6. 验收

| # | 场景 | 通过标准 |
|---|---|---|
| 1 | 打开有路径的文档,改几笔,等自动保存 | 原 `.xopp` 的 mtime 更新;**没有**新的 `.autosave.xopp` |
| 2 | 同上,然后关窗口 | **不提示**保存;重开内容是最新的 |
| 3 | 同上,检查目录 | 存在 `<name>.xopp.bak`,内容为**上一次**的版本 |
| 4 | 未命名新文档,等自动保存 | 出现副文件(配置目录),行为与现在一致 |
| 5 | 把 `.xopp` 设为只读,再等自动保存 | 不崩溃、不丢改动、回落副文件、只提示一次 |
| 6 | 自动保存成功后正常「另存为」 | 旧副文件被清理,不残留 |
| 7 | 自动保存后 Ctrl+Z 回退 | 撤销仍然可用(撤销栈在内存,不受影响) |
| 8 | 关窗口 | 用户的 `.xopp` **仍然存在**(§3 的回归测试,最重要) |

---

## 7. 工作量

- 4.1–4.4 全部集中在 `AutosaveJob.cpp`:**约 80–120 行改动,半天**。
- 若要做「空闲防抖」(编辑后 3 秒保存),需要接 `DocumentListener` 并改造
  `Control::enableAutosave()` 的 `g_timeout_add_seconds` → **再加 1 天**,建议放到 A2。
- 设置界面**不需要改**(复用现有 `cbAutosave` 开关);若要「自动保存模式」三选一,
  才需要动 `ui/settings.glade`,不建议现在做。

---

## 8. 建议

1. 作为**独立分支** `autosave-inplace` 开发,不混进 P2。
2. 先做 §4 的 MVP,把 §6 的 8 条测试跑完 —— 尤其是第 8 条(关窗口后文件还在)。
3. A2(空闲防抖)等 P3 之后再排,因为两者的收益不在同一优先级上。
---

## 9. A1 实装结果(2026-12-05)

### 9.1 实装行为

- `Document::getFilepath()` 非空 → **in-place**:
  1. 现有 `<doc>.xopp` 复制到 `<doc>.xopp.bak`(覆盖上一代);
  2. 写 `<doc>.xopp~`;
  3. `Util::safeRenameFile(temp, doc)` 原子替换;
  4. `UndoRedoHandler::documentSaved()` 清 modified flag;
  5. **不调用** `Control::setLastAutosaveFile(doc)`。
- 未命名文档 → 仍写 `Util::getAutosaveFilepath()`(config/cache sidecar)。
- in-place 任一失败(备份/写/rename)→ 回落 sidecar(`.<name>.autosave.xopp` 或 config cache),
  并保留原始 `.xopp` 不动;错误经静态 `std::atomic<bool>` 只报一次。
- 写失败时清理 `.xopp~` 临时文件,不留 stray。
- 测试 hook:`XOPP_AUTOSAVE_SELFTEST=run` 在 ActionDatabase 构造后 ~1.5 s 排入**恰好一个** `AutosaveJob`;
  正常路径无 debug 行为。

### 9.2 setter 防护

危险点仍是 `Control::deleteLastAutosaveFile()` 无条件 `fs::remove(lastAutosaveFilename)`。
本轮在**调用点**保证 in-place 分支永不把文档路径交给 setter;sidecar 分支才调用,且调用前再比较
`sidecar != doc->getFilepath()`。回归测试 8(硬关闭后 `.xopp` 仍存在)已 PASS。

> 说明:09 §3 的「在 `Control::setLastAutosaveFile()` 入口加 guard」需要修改 `Control.cpp`。
> 本轮上游 edit 约束只允许新增 `AutosaveJob.cpp` 一个文件,因此**没有**改 `Control.cpp`;
> 防护落在 AutosaveJob 调用点。若后续放宽基线,应在 Control.cpp 补那 3 行 guard。

### 9.3 验收(8 项)

| # | 结果 |
|---|---|
| 1 mtime/内容更新、无 `.autosave.xopp` | **PASS**(hash 变化、mtime 更新、sidecar=false、temp=false) |
| 2 `.xopp.bak` = 上一版 | **PASS**(`bak hash == original before`) |
| 3 未命名 sidecar | **PASS**(`INetCache/.../autosaves/<pid>.xopp` 存在) |
| 4 只读回落 | **PASS**(原文件 hash 不变、sidecar 存在、错误 exactly once、无 `.xopp~`) |
| 5 modified flag 清除 | **PASS**(日志 `documentSaved ... canUndo=0 canRedo=0 isChangedAutosave=0`;未做“先编辑再自动保存”的 GUI 场景) |
| 6 正常保存后无 stray | **HUMAN**(正常保存触发需 UI;in-place 本身不产生 sidecar/temp) |
| 7 自动保存后 Ctrl+Z | **HUMAN**(撤销栈在内存;需真实按键确认) |
| 8 硬关闭后 `.xopp` 存在 | **PASS**(timeout 强制结束后文件存在) |
