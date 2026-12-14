# LabelQt 中文使用手册

两本手册以同一份译稿为例，分别介绍电脑端和移动端的操作。示例中，第 5 条译文及其校对批注可在两端查看。

| 手册 | 主要内容 | Typst 入口 | 输出到 dist/ |
| --- | --- | --- | --- |
| 电脑端 | 打标、查找替换、页序与缺图、校对、工程比对、图校和返稿 | [main.typ](main.typ) | `LabelQt-desktop-zh_CN.pdf` |
| 移动端 | 导入、触摸编辑、校对与分享、图校记录交接 | [mobile.typ](mobile.typ) | `LabelQt-mobile-zh_CN.pdf` |

PDF 随版本在 [Releases](https://github.com/Shitful1919810/LabelQt/releases) 单独提供时可直接下载。源码、[共用版式](style.typ)和 [PNG 素材](assets/) 都在这里，不依赖外部图床。

## 本地生成

在仓库根目录运行。需要 Typst 0.14 以上（验证版本 0.14.2）、Python 3.10+、思源黑体和思源宋体的静态字体（字体族 Source Han Sans、Source Han Serif）。拉丁字符备选 DejaVu Sans、DejaVu Serif，等宽用 DejaVu Sans Mono。可用 `typst fonts` 核对。不需要 Qt 或 CMake。

```sh
python scripts/build_manual.py
```

默认检查两本书引用的截图，缺图会在写入 PDF 前停止。只编译一本，任选一条：

```sh
python scripts/build_manual.py --edition desktop
python scripts/build_manual.py --edition mobile --output dist/phone.pdf
```

只给 `--output` 时按电脑端处理。也能直接用 `typst compile manual/main.typ desktop.pdf` 或 `typst compile manual/mobile.typ mobile.pdf`。

## 更新

- 版本号和版式集中在 [style.typ](style.typ)。换版先核对软件版本；这里的版本号不会修改程序或安装包。
- 画面、文件来源和复拍步骤见 [截图说明](SCREENSHOTS.md)。用 `--list-missing-screenshots` 查缺图，写作时用 `--with-screenshots` 允许缺图占位。
- 发布前运行 `python scripts/build_manual.py --require-screenshots`，翻看两本 PDF，检查目录、换页与截图清晰度。生成物留在 `dist/`，无需提交。
