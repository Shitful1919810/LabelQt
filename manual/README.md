# LabelQt 中文使用手册

两本手册以同一份译稿为例，分别介绍电脑端和移动端的操作。示例中，第 5 条译文及其校对批注可在两端查看。

| 手册 | 主要内容 | Typst 入口 | 输出文件（`dist/`） |
| --- | --- | --- | --- |
| 电脑端 | 打标、查找替换、页序与缺图、校对、工程比对、图校和返稿 | [main.typ](main.typ) | `LabelQt-desktop-zh_CN.pdf` |
| 移动端 | 导入、触摸编辑、校对与分享、图校记录交接 | [mobile.typ](mobile.typ) | `LabelQt-mobile-zh_CN.pdf` |

两本手册共用[版式文件](style.typ)和[截图素材](assets/)。构建过程不依赖外部图床、Qt 或 CMake。

## 本地生成

构建需要 Python 3.10 及以上版本、Typst 0.14 及以上版本（已验证 0.14.2），以及静态版思源黑体和思源宋体（Source Han Sans、Source Han Serif）。拉丁字符的备用字体为 DejaVu Sans 和 DejaVu Serif，等宽字体为 DejaVu Sans Mono。可使用 `typst fonts` 检查已安装的字体。

在仓库根目录执行以下命令：

```sh
python scripts/build_manual.py
```

脚本默认构建两本手册。若引用的截图缺失，脚本会在生成 PDF 前停止。单独构建时使用 `--edition` 指定版本：

```sh
python scripts/build_manual.py --edition desktop
python scripts/build_manual.py --edition mobile --output dist/phone.pdf
```

仅指定 `--output` 时默认构建电脑端手册。也可直接执行 `typst compile --root . manual/main.typ desktop.pdf` 或 `typst compile --root . manual/mobile.typ mobile.pdf`。

## 更新

- [style.typ](style.typ) 从仓库根目录的 [version.json](../version.json) 读取软件版本。直接调用 Typst 时请将仓库设为根目录。
- 截图来源和采集步骤见[截图说明](SCREENSHOTS.md)。`--list-missing-screenshots` 列出缺失的截图，`--with-screenshots` 允许在编写期间使用占位图。
- 发布前运行 `python scripts/build_manual.py --require-screenshots`，检查两本 PDF 的目录、分页和截图清晰度。生成的 PDF 位于 `dist/`，无需提交。
