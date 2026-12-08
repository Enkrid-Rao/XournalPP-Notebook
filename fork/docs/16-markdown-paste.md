# Markdown + KaTeX 粘贴块(P1 实现)

> 状态(2026-12-07):已实现、部署到 Program Files,并随 **v1.3.8-notebook.6** 发布。
> 入口:**编辑 → 粘贴为 Markdown (KaTeX)** / **Ctrl+Shift+M**。
> **已被 `17-markdown-rewrite.md`(P22)取代**:每次粘贴冷启动 Edge、位置无锚点、结果不可编辑,
> 下一构建将移除菜单入口,直到 M1 新管线完成。

## 1. 用户流程

1. 在 VSCode 写好整段文字(标题、列表、公式都可以);
2. 复制;
3. 回到 Xournal++,鼠标指向要放置的位置,**Ctrl+Shift+M**;
4. 约 1–1.5 秒后,整段作为一个块插入页面;文字在页面左边距对齐,
   纵向位置跟随鼠标;块内公式自动排版;
5. 块是普通元素:整块移动/缩放/删除/撤销;不会出现单独的公式图片需要拖动。

## 2. 实现结构

| 组件 | 作用 |
|---|---|
| `src/core/markdown/MarkdownRenderer.{h,cpp}` | 生成 HTML,调用无头 Edge,截图、裁切透明边、返回 PNG |
| `Control::pasteMarkdownBlock()` | 快捷键/菜单入口:读剪贴板文本 |
| `Control::pasteMarkdownSource()` | 采集目标页/位置/背景亮度,异步渲染 |
| `Control::insertMarkdownBlock()` | 按 CSS:文档 96:72 比例插入 `<image>` 元素 + Undo |
| `ui/mainmenubar.xml` | 编辑菜单项 + 加速键 |
| `ActionDatabase` | 注册 `win.paste-markdown` GAction |
| `Image::markdownSource` | 保存 Markdown 源码(私有属性) |
| `resources/markdown/` | marked 18 + KaTeX(JS/CSS/fonts);安装到 `share/xournalpp/resources/markdown` |

### 渲染流程

```
剪贴板文本
  → Control:选目标页(指针下的页,否则当前页)、尺寸、自动文字颜色
  → 后台线程 MarkdownRenderer::render()
      生成临时 HTML(本地 file:// 资源,透明背景,CSP 限制)
      msedge --headless=new ... --screenshot=block.png
      读取 PNG,按 alpha 裁掉透明边,拒绝触边(内容过大)
  → UI 线程:Image 元素(PNG + xopp-md-source),InsertUndoAction
```

- 后台线程渲染,UI 只显示等待光标;不阻塞保存/渲染;Edge 超过 20 s 自动终止并报错;
  Edge 偶尔在截图落盘前以 0 退出(尤其已有 Edge 进程时),因此退出后最多轮询 10 s 等待 PNG 出现。
- 同一时刻只允许一个 Markdown 渲染。
- 文字颜色:按页面背景亮度自动选深/浅色:
  - 纯色页用背景色灰度;
  - 图片背景取缩放后 24×24 平均亮度(透明处按白纸合成);
  - PDF 背景用 poppler 渲染 24×24 缩略图取平均亮度;
  - 亮度 <0.5 用 `#f2f2f2`,否则 `#111111`。
- 像素尺寸换算:CSS 96 dpi → 文档 point,`docWidth = pxWidth / scale * 72/96`;
  字号保持 18 CSS px ≈ 13.5 pt,不随内容长短拉伸。
- 放置:块左边缘固定在页边距;纵向位置取鼠标位置(指针不在页上时取可见区域中心)。

## 3. 数据格式与兼容性

```xml
<image left="30.5" top="191" right="478" bottom="375"
       xopp-md-source="<base64 Markdown>">
  <base64 PNG>
</image>
```

- 仍是标准 `<image>` 元素;**旧版/上游 Xournal++ 忽略未知属性**,正常显示图片;
- 本 fork 读取 `xopp-md-source`,为后续双击编辑/重渲染保留源码;
- 不新增 XML 元素类型,不改变 `.xopp` 文件版本;
- journal 页快照会带上该属性,崩溃恢复后源码仍在。

## 4. 背景与可见性

- 渲染使用**透明背景**,页面横线/网格/PDF/图片背景会透出,不会出现白色矩形;
- 文字颜色自动对比(见上);深色页面用浅色字;
- 2x 快照,普通缩放/打印清晰;极端放大或高 DPI 打印需要重渲染(P2);
- Markdown 代码块的灰色底是内容样式,不是整块背景;可按主题调整。

## 5. 已验证

- 浅色纸(带网格):插入后文字/公式与网格正常叠加,无白框;
- 深色纯色页:自动浅色字,公式正确;
- 行内公式 `$E=mc^2$`、块公式、标题、粗体、列表、中文/CJK 正常;
- VSCode 剪贴板 → Ctrl+Shift+M → 约 1.1–1.6 s 插入;
- 自动保存/检查点正常(块作为普通 Image 写入 `.xopp`);
- Ctrl+Z 可撤销插入,撤销后自动保存;
- 旧版兼容性:自定义属性不改变 XML 结构;
- `all` selftest **26/26**。

## 6. 已知限制(P2 待做)

- 目前只有**插入**,还没有双击编辑/替换已有块;源码已保存,下一阶段做块编辑器;
- 块是页面元素,块与块之间不会像 Word 自动重排;一个块适合一段/一页文字;
- 文字在画布上是 PNG,不可直接选中/搜索;公式本来也不可选;
- KaTeX 不支持完整 LaTeX(tikz/任意宏包);超出的内容会显示 KaTeX 错误/原文;
- 远程图片不加载(离线/CSP);本地图片后续支持;
- 依赖本机 Microsoft Edge(Windows 10/11 自带);没有 Edge 时提示安装;
- 首次渲染启动 Edge 约 1–2 s;后续可升级常驻 WebView2。

## 7. 下一步

1. P2:双击 Markdown 块 → 源码编辑器(实时 KaTeX 预览)→ 原位替换(自定义 Undo);
2. 选中块后 Ctrl+Shift+M 直接“用剪贴板替换”;
3. PDF/图片背景的颜色采样已实现,继续验证深色 PDF;
4. 结果缓存(相同源码/宽度/颜色)避免重复启动 Edge;
5. 高 DPI 打印/导出时按目标 DPI 重渲染。



