# 存储格式决策:参考业界实践

> 触发原因:原 D6 用 JSON 存配色,我此前主张因为「项目没有 JSON 库」而换 TSV。
> 这两种都是**从手边有什么倒推**,没有参考成熟项目怎么做。本文补上这一步,并给出结论。

---

## 1. 结论(先给答案)

| 维度 | 决定 | 依据 |
|---|---|---|
| **格式** | **GKeyFile(INI)**,文件名 `notebook-colors.ini` | GLib 原生、零新依赖;Xournal++ 自己就用它读 `toolbar.ini` / `pagetemplates.ini` |
| **默认颜色** | **稳定哈希(path → 调色板槽位)派生**,不存 | 插入新节点不会让其它节点变色;换机器/重装后颜色自动一致 |
| **手动覆盖** | 只存用户改过的项,写进同一个 ini | 常见情况零存储;文件极小,格式风险趋近于零 |
| **位置** | 仍放**配置目录**(沿用 D6),不往笔记目录塞文件 | 因为默认色是派生的,「换机器丢色」问题已基本消失 |
| **不用** | 手写 JSON、TSV、SQLite | 见 §3 |

一句话:**别把「颜色分配」当成要持久化的数据,把它当成可以从路径推导出来的函数;只有人工干预才需要落盘。**

---

## 2. 业界实际怎么做

### 2.1 GTK/GLib 世界:配置文件就用 KeyFile
GTK 应用的通行做法是在用户配置目录放一个 key-file,而不是 JSON:
> "If you want something simpler, just store a key-file in the user config directory."
> — [How To store user config for a gtk app](https://stackoverflow.com/questions/26606852/how-to-store-user-config-for-a-gtk-app)

`GKeyFile` 是 GLib 的一等 API,支持分组、注释、类型化取值、本地化字符串:
[GLib.KeyFile 文档](https://docs.gtk.org/glib/struct.KeyFile.html)。
它的限制也写在同一页:**不允许无分组的键**,**分组是扁平的、不能嵌套** —— 这点影响我们的键设计(见 §4)。

### 2.2 需要在项目内共享的配置:放进项目里的隐藏目录
- **VS Code**:工作区设置放项目根的 `.vscode/settings.json`,目的就是**能被 git 带着走**
  — [VS Code: User and workspace settings](https://code.visualstudio.com/docs/configure/settings.md)
- **Obsidian**:在仓库根创建 `.obsidian/` 目录,存主题、快捷键、插件与布局
  — [Obsidian 的储存机制](https://obsidian.md/zh/help/data-storage)

这条路径的动机和我们 R5(换机器丢色)完全一样:**配置要跟着内容走**。

### 2.3 按路径索引的「每个文件的状态」:放配置目录,键用哈希
- **mpv**:每个文件的播放进度存在 `~/.config/mpv/watch_later/` 里
  — [mpv(1) man page](https://man.freebsd.org/cgi/man.cgi?query=mpv&sektion=1#8)

这是「内容在别处、状态在我这」的标准解法,也正是原 D6 想做的事。

### 2.4 身份色的分配:哈希派生 + 冲突位移,而不是存表
> "A hash gives the same key the same colour in every document... **separation is the guarantee; stability is best-effort**. So: hash for the preferred hue, **displace on collision**."
> — [rastrillo `ui` package](https://pkg.go.dev/amadan.net/rastrillo/rastrillo@v0.28.0/ui)

还有专门的库把这件事做成通用能力("stable, hash-based color selection from ordered color palettes... deterministic across processes and platforms"):
[`palette` package](https://pkg.go.dev/github.com/gechr/x@v0.5.2/palette)。

**这直接印证了 D6 里「禁止用序号取模」的直觉**:哈希对插入天然免疫,取模不免疫。

### 2.5 什么时候才该上 SQLite
一条实用的经验法则:JSON/INI 适合「启动全读、退出全写」、体量几百 KB 以内;
一旦需要**持续追加的历史**或**按记录检索**,就该换 SQLite
— [Windows 应用本地存储决策表](https://zenodo.org/records/21614705/preview/2026-07-01-001-windows-app-local-data-storage-decision-table-en-2026-07-27.jekyll-source.md)。

我们的配色表是几十到几百条、只在改动时写 → **远未到 SQLite 的量级**。

---

## 3. 三个候选方案对比

| | 手写 JSON | 行文本 TSV | **GKeyFile INI** |
|---|---|---|---|
| 新依赖 | 需要自己写解析/序列化 | 无 | **无**(GLib 自带) |
| 转义风险 | **高**(Windows 反斜杠 `\` 必须 `\\`) | 低(路径不含 `\t`) | 低(KeyFile 负责转义) |
| 人能改 | 差(无注释、语法严格) | 一般(无注释) | **好**(有 `#`/`;` 注释) |
| git diff 友好 | 一般(逗号/括号噪声) | 好 | **好** |
| 与项目风格一致 | ✗(项目到处是 GKeyFile) | ✗(项目没有 TSV 惯例) | **✓**(`toolbar.ini`、`pagetemplates.ini`) |
| 类型化值 | 要自己实现 | 全字符串 | 内建(int/bool/list/本地化串) |
| 上游可接受度 | 中 | 低 | **高** |

结论:JSON 与 TSV 都不差,但**只有 GKeyFile 同时满足「零依赖 + 无转义坑 + 项目同构 + 可读可注释」**。

> 关于 JSON 是「可选的额外依赖」:[JSON-GLib](https://gitlab.gnome.org/GNOME/json-glib/) 需要单独引入,
> 为一个颜色映射增加编译依赖不划算。
> 关于人类编辑:JSON 无注释且语法严格,对非程序员不友好 —— 同一讨论里明确建议「要给人改就用 INI」
> ([python-list](https://mail.python.org/archives/list/python-list@python.org/message/CAMIA3TXJQ3IUPHB4GIKZRCDEY3ECK2X/))。

---

## 4. 具体设计

### 4.1 文件与位置
```
<Settings::getSettingsFile().parent_path()>/notebook-colors.ini
```
内容示例:

```ini
# 笔记本/分区的固定颜色。只有手动改过的项才会出现在这里。
# 键 = 相对根目录的路径,统一用 / 分隔;值 = #RRGGBB
[colors]
第1-3章/汇编.xopp = #0E9F6E
第4章 = #8B5CF6
```

**为什么是单组扁平键**:GKeyFile 的分组不能嵌套(见 §2.1),所以层级直接编码在路径键里。
`/` 在键名中是允许的;`=` 与换行不允许(路径里本来也不会有)。

> **实现修正(2026-12-05,P2.5)**:GLib 2.90 **并没有** `g_key_file_escape_string()` /
> `g_key_file_unescape_string()`(本文 §4.1/§6 原文写了一个不存在的 API)。实现改为最小百分号转义:
> `%`、`=`、CR/LF/TAB、首尾空格、行首 `#`/`;` 编码为 `%XX`,UTF-8/中文路径保持可读;
> 读写两侧对称。详见 `02-sidebar-change-plan.md` §5.5。

### 4.2 默认色 = 稳定哈希(关键)
```
slot = fnv1a64(normalizedRelativePath) % palette.size()
color = palette[slot]
colored = 用 hash 的下一段做「冲突位移」,直到与同层其它兄弟节点不同
```
**必须用稳定哈希**:`std::hash<std::string>` 在不同标准库/版本间**不保证一致**,会导致同一台机器升级编译器后颜色全变。指定 **FNV-1a 64**。

同层冲突处理沿用 §2.4 的结论:**哈希给首选色,冲突时位移**,不落盘。

### 4.3 覆盖
- 用户手动改色 → 写一条 `path = #RRGGBB`
- 「恢复自动色」→ 删除该条
- 读不到文件 / 解析失败 → 全部按哈希派生,只记日志(不弹窗)

### 4.4 为什么这样就不用把文件塞进笔记目录
D6 拒绝在笔记目录放隐藏文件(不污染),代价是换机器丢颜色。
**哈希派生把这个代价消掉了**:只要文件夹名不变,新机器上算出来的颜色完全一致。
只有「手动改过色」的少数条目会丢 —— 而这部分可选地支持一个项目内覆盖文件(Phase P5),不默认开启。

---

## 5. 对 D6 的修订条款

1. 格式:`notebook-colors.json` → **`notebook-colors.ini`(GKeyFile)**
2. 分配规则:「同层取未使用色」→ **「路径稳定哈希派生,冲突位移」**,不落盘
3. 落盘内容:只有手动覆盖项;「同层已用」不需要持久化
4. 键:相对根目录、`/` 分隔、大小写归一(保留 D6 原条款)

---

## 6. 风险与未决

| 风险 | 说明 | 处置 |
|---|---|---|
| 重命名文件夹 | 哈希基于路径 → 颜色变 | 已知代价,与 D6 原条款一致;可后续加稳定 ID |
| 哈希分布不均 | 少量节点撞色 | 冲突位移;并在 P5 提供「重新分配本层」 |
| GKeyFile 组名/键名边界 | 极端路径(含 `=`、以空格结尾) | 最小百分号转义(实现修正:GLib 无 `g_key_file_escape_string()`),读写对称 |
| 调色板耗尽 | 同层 > 调色板容量 | 位移到下一个可用;否则降饱和 |
