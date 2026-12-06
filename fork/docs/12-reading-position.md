# P18:记住阅读位置(页 + 页内滚动)

> **状态(2026-12-06):完成。**
> 打开任何 `.xopp` 都回到**上次关闭时的页**和**页内滚动位置**;从笔记本侧栏打开也一样。
> 位置存在既有的 metadata 目录里,格式向后兼容(旧 metadata 没有滚动字段也能读)。

---

## 1. 问题

上游已经有「每文件记住页码」的 metadata 机制,但这个 fork 的笔记本侧栏把它绕过了:

```cpp
// SidebarNotebook::openPage() —— 修改前
this->control->openFile(path, [](bool) {}, 0, false);
//                                       ^ scrollToPage = 0
```

`Control::fileLoaded(scrollToPage)` 里只要 `scrollToPage >= 0` 就覆盖 metadata 中的页号,
所以从侧栏点开 43 页的 `4.3-2.xopp` 永远落在第 1 页,用户得重新翻到第 21 页。

另外,metadata 只存 `page` + `zoom`,**不存页内滚动**:A4 页在 100% 以上时视口只盖住页的
一部分,重开只能回到页首。

## 2. 行为

- 打开任意 `.xopp`(侧栏/文件关联/最近文件/`--page` 缺省):恢复到该文件上次关闭时的:
  - **页号**(既有能力,本轮把侧栏的 `scrollToPage=0` 修掉);
  - **页内滚动位置**(新增,`scroll_x` / `scroll_y`);
  - **缩放**(既有能力)。
- 位置在**关闭文档/切换文档/退出应用**时写入(`Control::close()`),页内坐标以「页左上角
  → 视口左上角」的文档单位表示,因此换缩放/换布局后仍落在同一相对位置。
- 侧栏点**当前已打开**的页面不再重新加载(避免把刚看到的位置重置)。
- 当前页面所在行如果不在侧栏可视区,`updateCurrentRow()` 会把它滚进视野
  (只在「选中文档变化」时触发,不跟页内滚动抢滚动条)。

## 3. 存储格式(metadata)

路径:`<state dir>/xournalpp/metadata/<timestamp>.metadata`,Windows 上 state dir 与 data dir
相同(`%LOCALAPPDATA%`);测试时可用 `XDG_DATA_HOME` 完全隔离。

```
XOJ-METADATA/1.0
"D:\\Temp\\NotebookA\\Section1\\openme.xopp"
page=20
zoom=2
scroll_x=0
scroll_y=100
```

- `scroll_x` / `scroll_y`:页内偏移,文档单位(= 布局像素 / zoom),夹在 `[0, pageWidth/Height]`。
- 旧文件只有前 4 行,解析时缺省 `scroll=0`;新文件多两行,旧版 Xournal++ 也能忽略它们。
- metadata 仍按**文件路径**索引:`rename/move` 后位置不会跟着走(与上游行为一致)。

## 4. 代码落点

| 位置 | 改动 |
|---|---|
| `MetadataManager.h/.cpp` | `MetadataEntry` 增加 `scrollX/scrollY`;`storeMetadata(..., scrollX=0, scrollY=0)`;解析可选行、写出两行 |
| `Control::getViewportPageOffset()` | 用 `Layout::getVisibleRect()` 与当前页 `XojPageView::getX()/getY()`、`getZoom()` 计算页内偏移并 clamp |
| `Control::updatePageNumbers()` / `Control::close()` | 把偏移一起写入 metadata;`close()` 额外打印 `XOPP-POSITION: store ...` |
| `Control::loadMetadataCallback()` | `scrollToPage(page)` 后按 `page 左上 + offset*zoom` 调 `Layout::scrollAbs()`,打印 `XOPP-POSITION: restore ...` |
| `SidebarNotebook::openPage()` | `scrollToPage` 由 `0` 改为 `-1`(用 metadata);同一文件直接返回 |
| `SidebarNotebook::updateCurrentRow()` | 高亮当前页后 `scrollToRow()` |

## 5. 验证

测试环境:副本 `4.3-2.xopp`(43 页,PDF 背景)+ 隔离 `XDG_CONFIG_HOME/XDG_CACHE_HOME/XDG_DATA_HOME`,
不碰用户配置与真实 metadata。

| 项 | 结果 |
|---|---|
| 关闭时写位置 | `XOPP-POSITION: store page=20 scroll=(0.0, 100.0)`,metadata 文件同值 |
| 侧栏打开恢复页 | `XOPP-POSITION: restore page=20 scroll=(0.0, 100.0) abs=(17, 57541)` → `current=20`,状态栏「第 21 页,共 43 页」,缩放 200% |
| 旧格式 metadata(无 scroll 行) | 仍恢复 `page=5`,无崩溃 |
| 侧栏行定位 | 打开后 `openme` 行高亮并滚动到可视区 |
| 全量自检 | `all` **26/26 PASS** |
| 优雅关闭 | WM_CLOSE exit 0 |

证据:`build/evidence/P18-restore-page21.png`、`P18-restore.log`、`P18-old-metadata.log`、
`P18-selftest.log`。

## 6. 已知限制

- metadata 按路径索引:重命名/移动文件后位置从 0 开始。
- 页内偏移只存「视口左上角」;多列/双页布局下若视口跨页,恢复以当前页为基准、偏移夹在页内,
  可能不是逐像素一致。
- 演示模式下 `Layout::scrollAbs()` 不生效,只恢复页号。
- 页号超出文件实际页数时(`scrollToPage` 越界)保持第 1 页,不崩溃。
- 显式指定页(`--page N`,以及任何 `scrollToPage >= 0` 的调用)以指定页为准并从页首开始,
  忽略存储的页内滚动偏移。
- 位置在关闭时落盘;进程被强杀时保留上一次关闭的位置。
- 「启动时自动加载上次打开的文件」仍是上游设置(默认关);配合本功能即可整段恢复上次会话。
