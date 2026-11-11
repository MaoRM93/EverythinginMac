# 搜索结果文件图标方案（评估结论）

> 状态：仅设计评估，未改动任何产品代码。
> 图标素材：**自绘**，视觉语言参考 [Koala UI 文件图标](https://www.koalaui.com/docs/foundations/file-icons)，但未使用其任何原始文件（该页面属 Pro 付费授权，见 §5）。
> 仓库内素材：`docs/research/file-icons/`（239 个 SVG + 96px/44px PNG + `index.tsv`）。

![图标映射预览](icon-set-koala.png)

![搜索结果行内实拍](icon-rows-koala.png)

## 1. 结论

可以实现，工作量 1 天量级（核心 2–3 小时 + 设置页可选项）。方案不依赖系统文件关联，因此能同时解决"epub 显示文件夹图标"和"图标被其他 App 劫持"两类问题。

素材侧已全部就绪：239 个常见后缀各有独立图标，随 App 内置，**三种产物合计 1.12 MB，实际只打包其中一套**。

## 2. 三类异常的根因

### (1) 同后缀共享缓存，一个坏文件污染一整类

`MacEverything/App/ResultRow.swift:66-69`：

```swift
} else if item.type == 1 {
    let ext = (item.name as NSString).pathExtension.lowercased()
    key = "ext:" + (ext.isEmpty ? "__no_ext__" : ext)
}
```

缓存 key 只按扩展名，`NSCache` countLimit 500。第一次 `epub` 命中一个异常样本，整类 epub 就都跟着错。

### (2) epub 为什么会拿到文件夹图标

两条独立路径都会导致：

- **目录形态的 epub**：epub 规范允许未压缩的目录包（内含 `mimetype` + `META-INF`）。扫描器把它判成目录（`type != 1`），走文件夹分支，图标自然是文件夹。
- **无 UTI 注册**：`UTType(filenameExtension: "epub")` 在未安装阅读器时返回 `nil`，`icon(forFile:)` 只能给通用文档图标；系统默认文档图标与文件夹图标视觉相近，看起来就像文件夹。

`epub` 在本方案里被硬编码进覆盖表，两条路径都被兜住。

### (3) 流氓软件劫持图标

`NSWorkspace.shared.icon(forFile:)`（`ResultRow.swift:81`、`:93`）走 LaunchServices，取的是**当前系统对该类型/该文件的关联处理程序**的图标。谁把自己注册成 `.pdf` 或 `public.data` 的默认打开方式，搜索结果里就全变它的图标。这是 API 语义决定的，不是偶发 bug。

## 3. 方案：四层兜底

按优先级逐层取，命中即返回：

| 层 | 来源 | 说明 |
|---|---|---|
| 1 | 内置 `ext → 内置图` 覆盖表 | 239 个后缀全部离线命中，**完全不查系统**，劫持无效 |
| 2 | `UTType(filenameExtension:)` → `NSWorkspace.shared.icon(for: utType)` | 已知类型走系统图标，比 `icon(forFile:)` 少受第三方注册污染 |
| 3 | 目录/包形态识别 | `.epub`、`.app`、`.bundle` 等先按扩展名覆盖表判定，再判 `isDirectory`，避免误走文件夹分支 |
| 4 | 通用文档图 | 未知后缀统一兜底，不再回落到文件夹图标 |

缓存改为双轨 key，避免不同来源互相污染：

- 内置图标：`"builtin:" + ext`
- 系统/UTI 图标：`"uti:" + uti.identifier`
- 目录：`"dir:"`（全局单例，不再按路径缓存）

## 4. 图标设计与落地

### 4.1 设计

统一的"纸张 + 折角 + 底部彩色药丸标签"结构，viewBox `40×48`，只在标签文字与色调上区分类型：

- 纸张白底、描边 `#0000001F`（1.6 单位）、折角填充 `#0000000F`。
- 正文两条浅灰横线（`#00000021`，alpha 0.13）暗示文本内容。
- 药丸 `y=26.5 h=13 rx=3`，宽度由**真实字体度量**决定（`SFProText-Bold`，从 9.5pt 递减取第一个文字宽度 ≤ 25.5 的值），不是按字数估算——所以 `PDF` 与 `SKCH` 视觉重量一致。
- 不超过 4 字符的后缀直接大写；更长的走短标签表（`pages`→PAGES、`numbers`→NUM、`markdown`→MD、`mobileprovision`→MOB、`sqlite`→SQLite、`torrent`→TORR…），全表见 `docs/research/file-icons/index.tsv`。

### 4.2 尺寸与打包

| 产物 | 尺寸 | 用途 | 总计 |
|---|---|---|---|
| `svg/` | — | 任意分辨率、可再生成 | 139 KB |
| `png96/` | 80×96 | @3x 或设置页大图 | 599 KB |
| `png44/` | 37×44 | `ResultRow.swift:146` 的 `.frame(width: 22, height: 22)` @2x | 381 KB |

行内展示建议直接打包 `png44`（Retina 恰好 1:1，无插值模糊），设置页/预览用 `png96` 或 SVG。三者不重复打包，实际增量 = 381 KB（仅 `png44`）。

### 4.3 运行时

- 系统能直接 `NSImage(contentsOf:)` 读 SVG（实测 macOS 27.2.1 走 `_NSSVGImageRep`），但每次解码有开销，行内列表不建议用。
- PNG 走 `Assets.xcassets`，运行时零解码；或读 bundle 内文件 + `NSCache`。
- `template` 不要开启，图标自带配色。

## 5. 许可证

| 项目 | 结论 |
|---|---|
| 本方案素材 | 自绘，无第三方来源，随本项目 MIT 发布 |
| Koala UI file-icons | 页面标注 **Pro**；其 Pro 层为付费授权，只有 Free 层与 `koalaui` CLI 是 MIT → **不复制任何原始 SVG**，只借鉴"纸张+药丸"这一通用视觉母题 |
| 早期备选 material-icon-theme | MIT，但不采用（视觉风格被否） |

## 6. 映射表（49 组 / 239 后缀）

完整带色值的表在 `docs/research/file-icons/index.tsv`（列：`ext`、`label`、`#hex`、`pillWidth`）。分组如下：

| 类别 | 后缀 |
|---|---|
| PDF 文档 | pdf |
| 文字文档 | doc · docx · docm · dot · dotx · rtf · odt · pages |
| 表格 / 电子表格 | xls · xlsx · xlsm · xlsb · csv · tsv · ods · numbers |
| 演示文稿 | ppt · pptx · pptm · pps · ppsx · ppsm · pot · potx · potm · odp · key |
| 纯文本 | txt · text · nfo |
| Markdown | md · markdown · mdx · rst · textbundle |
| LaTeX 源码 | tex · latex · sty · cls · bibtex |
| 参考文献库 | bib |
| 电子书 | epub · mobi · azw · azw3 · fb2 · lit · prc · ibooks · djvu · cbz · cbr · cb7 |
| 位图 / RAW | png · jpg · jpeg · gif · bmp · tiff · tif · heic · heif · webp · ico · icns · tga · exr · hdr · cr2 · cr3 · nef · arw · dng · raf · rw2 · orf · srw · eps · xcf · afphoto · cdr |
| 矢量图 SVG | svg |
| Photoshop | psd · psb |
| Illustrator | ai |
| Sketch | sketch |
| Figma / XD | fig · xd · afdesign |
| 3D 模型 / CAD | obj · fbx · stl · glb · gltf · 3mf · skp · dwg · dxf · usdz |
| Blender | blend · blend1 |
| 音频 | mp3 · m4a · m4b · m4p · aac · flac · wav · aiff · alac · ogg · opus · wma · mid · midi · amr · caf |
| 视频 / 剪辑工程 | mp4 · mov · mkv · avi · wmv · flv · webm · m4v · mpg · mpeg · 3gp · rmvb · vob · aep · prproj |
| 字体 | ttf · otf · woff · woff2 · ttc · eot |
| 字幕 | srt · vtt · ass · ssa · sub |
| 数据库 | db · sqlite · sqlite3 · sql · mdb · accdb |
| JSON | json · jsonc · json5 · jsonl · ndjson · geojson |
| YAML | yaml · yml |
| TOML | toml |
| XML / plist | xml · plist · xsd · xsl |
| 配置文件 | ini · conf · cfg · env · properties · editorconfig |
| Jupyter Notebook | ipynb |
| 日志 | log |
| 锁文件 | lock |
| 密钥 | pem · gpg · asc · pub |
| 证书 / 描述文件 | crt · cer · cert · der · p12 · pfx · mobileprovision · entitlements |
| 可执行 / 安装包 | exe · msi · pkg · mpkg · com · appimage |
| 动态库 | dll · so · dylib |
| 静态库 | a · lib |
| Java 归档 | jar · war |
| Java 字节码 | class |
| WebAssembly | wasm |
| 安卓安装包 | apk · aab · dex |
| iOS 包 / 脚本 | ipa · scpt · applescript |
| 压缩包 | zip · rar · 7z · tar · gz · bz2 · xz · zst · lz4 · lzma · deb · rpm |
| 磁盘镜像 | dmg · iso · img · toast · vcd |
| 种子 / 磁力 / 链接 | torrent · magnet · webloc · url · webarchive |
| 邮件 / 名片 | eml · msg · mbox · vcf |
| 补丁 / 差异 | diff · patch |
| 许可证 | license · licence · copying |
| README | readme |
| CHANGELOG | changelog |
| 待办 | todo |

## 7. 可选增强

- 设置页开放"自定义后缀 → 图标"，用户可导入自己的 SVG / PNG（走用户目录，不进仓库）。
- 兼容安卓图标包：`res/xml/appfilter.xml` 是"组件名 → drawable"映射，思路与扩展名覆盖表一致，可作为导入格式参考。
- 未覆盖后缀的监测量点：命中第 4 层时记一条 `unmatched_ext` 日志，后续按实际使用补齐。
