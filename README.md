# LabelQt

LabelQt 是一个使用 C++ 和 Qt 6 开发的跨平台 LabelPlus 文本工程编辑器，支持漫画翻译标注、译文校对和成图检查。桌面端支持 Windows 和 Linux，Android 端目前为技术预览版。

程序可以从图片目录新建工程，也可以打开已有的 LabelPlus `.txt` 工程。译文、分组和标注位置保存在工程文件中，不会直接写入原图。

![桌面端主界面：图像标记、标签列表与译文编辑区](manual/assets/main-window.png)

阅读长页时，可在画布底栏选择“适应宽度”，再将“拖动方向”设为“仅纵向”。[查看 1.2.0 更新说明](releases/v1.2.0.md)

## 功能概览

- **翻译标注**：在图像预览区添加、移动和删除标签，双击标记或列表中的文字编辑译文。支持多选、分组筛选、撤销和重做。列表可保留原始换行，分组标记提供五种形状。
- **特殊符号**：桌面端编辑译文时按 `Alt+A` 选择符号，默认用 `Alt+H` 插入 ♡、`Alt+O` 插入 ♥。也可在偏好设置中自定义符号库和直接插入快捷键。
- **查找与替换**：按页码和分组查找译文，定位到对应的图像标记。批量替换前可逐条预览并选择需要修改的内容。
- **页面管理**：在列表或缩略图中单选一页，点击“跳转到此页”回到编辑器。还可以调整页序、移除页面，按指定格式批量重命名图片，或为缺图页重新指定图片。
- **工程合并**：按页合并多份工程。对于重复页面，可对照预览选择保留的内容，并在保存前调整页序。
- **译文校对**：保留本轮校对开始时的译稿，记录修改内容，支持为标签或整页添加批注并跟踪处理状态。
- **差异对比**：查看本轮校对的修改，或比对两份独立工程。支持按页面和变更类型筛选，导出 PDF 或 HTML 报告。
- **图校**：按文件名、编号或自然顺序自动配对原图与成图，可在缩略图列表中调整。支持并排或切换对照、联动缩放与平移、框选问题区域、导出报告和复查返稿。

![桌面端图校：左侧为原图，右侧为成图](manual/assets/review.png)

<details>
<summary>页面管理、校对变更与图校配页截图</summary>

![页面管理：缩略图视图与页序调整](manual/assets/page-manager.png)
![校对变更：原译稿、校对稿及批注](manual/assets/proofread-diff.png)
![调整配页：左侧显示配对关系和未配对成图，右侧预览选中的两页](manual/assets/pair.png)

</details>

## Android 技术预览

Android 端适用于 Android 9 及以上的 ARM64 手机和平板。支持导入工程压缩包或 TXT，也可从仅包含原图的压缩包新建工程。应用在本机保存独立副本，不会修改导入的文件。

<p align="center">
  <img src="manual/assets/phone-editor.png" width="31%" alt="移动端译文编辑">
  <img src="manual/assets/phone-proof.png" width="31%" alt="移动端校对变更">
  <img src="manual/assets/phone-marked.png" width="31%" alt="移动端图校问题标注">
</p>

移动端支持编辑译文、查找标签、添加校对批注、检查成图及分享 PDF 报告。通过“分享 ZIP”导出的工程包含译稿、图片和校对记录，可在桌面端解压后继续编辑。图校记录需与原图、成图单独传递。页面管理、批量替换、工程合并和独立工程比对目前仅在桌面端提供。

两端均可在图校中搜索页码、交换成图、固定配对或从指定页开始顺序配页。含新版配页信息的图校记录需要使用 1.1.0 或更新版本打开。LabelPlus 工程 TXT 格式不变。

截图采集于 Fedora 45 的 Qt 离屏窗口。桌面端使用 Qlementine 浅色配色，移动端截图来自 Qt Quick 前端的主机构建，并非 Android 真机截屏。示例漫画[《天狗の新聞屋さん》](https://www.pixiv.net/artworks/53746064)由 **ベルの巣** 制作，首发于 2015 年 5 月 10 日。

## 桌面外观

桌面端统一使用 Qlementine，默认在启动时跟随系统明暗。也可在“偏好设置 → 外观”中固定使用浅色或深色。更改配色后，重启 LabelQt 生效。

## 环境要求

- 支持 C++23 的编译器，CMake 3.25 及以上版本（使用仓库预设），Ninja 或 Visual Studio 2022。
- 桌面端需要 Qt 6.9 及以上版本的 Core、Gui、Widgets、Concurrent、Svg 模块，以及 Qt6Keychain 和 zlib。运行测试需要 Qt Test，Release 构建还需要 LinguistTools。
- libarchive 3.6 及以上版本。桌面端可选，用于图校时读取压缩包；移动端必需。
- 开发和打包脚本需要 Python 3.10 及以上版本。常规桌面编辑功能不依赖 Python。

## 从源码构建

### 获取源码和子模块

项目通过 Git 子模块引入 `diff-match-patch` 和桌面端使用的 `Qlementine`。首次获取源码时，请递归克隆仓库：

```bash
git clone --recurse-submodules https://github.com/Shitful1919810/LabelQt.git
cd LabelQt
```

已有本地仓库时，在仓库根目录执行 `git submodule update --init --recursive` 即可同步子模块。

### Linux

Debug 构建与测试：

```bash
cmake --preset linux-debug
cmake --build --preset linux-debug
ctest --preset linux-debug
```

Release 构建：

```bash
cmake --preset linux-release
cmake --build --preset linux-release
```

生成 RPM（以 Fedora 45 为例，需安装 `rpm-build`）：

```bash
cmake --preset linux-release -DLABELQT_RPM_DIST_TAG=fc45 -DLABELQT_INSTALL_OFFICIAL_AUTOMATION_SCRIPTS=OFF
cmake --build --preset linux-release
cpack --config build/linux/release/CPackConfig.cmake -G RPM -B dist
```

正式 Linux 附件包括 Fedora 45 x86_64 RPM 和 Ubuntu 26.04 amd64 DEB。请分别在目标系统上构建，Ubuntu 使用 `cpack --config build/linux/release/CPackConfig.cmake -G DEB`。Linux 静态构建仍为实验性目标。

[自动发布流程](docs/release-checklist.md)从 `version.json` 读取版本号。GitHub Actions 中手动运行 LabelQt Release 可并行测试所有平台并下载 `verified-bundle`。其中 Android APK 未签名，需自行签名才能安装。

### Windows

以下使用 Visual Studio 2022 的 x64 开发者 PowerShell。若使用 Ninja，将预设名中的 `windows-vs-` 替换为 `windows-` 即可。

Debug 构建与测试：

```powershell
cmake --preset windows-vs-debug
cmake --build --preset windows-vs-debug
cmake --build --preset windows-vs-debug --target deploy_windows
ctest --preset windows-vs-debug
```

Release 构建：

```powershell
cmake --preset windows-vs-release
cmake --build --preset windows-vs-release
cmake --build --preset windows-vs-release --target deploy_windows
```

动态构建使用 `deploy_windows` 部署 Qt 运行库和平台插件。配置前请确保可以从 `PATH` 找到对应版本的 `windeployqt`。

静态 Release 构建需要静态版 Qt 及其依赖。以 vcpkg 为例：

```powershell
cmake --preset windows-vs-static-release `
  -DCMAKE_TOOLCHAIN_FILE="$env:VCPKG_ROOT/scripts/buildsystems/vcpkg.cmake" `
  -DVCPKG_TARGET_TRIPLET=x64-windows-static
cmake --build --preset windows-vs-static-release
```

如需按 GitHub Actions 的方式生成内嵌许可的 Windows 单文件 EXE、便携 ZIP 和配套源码包，参见 [Windows 静态重链接说明](docs/windows-static-relinking.md)。

### Android

移动端使用 Qt 6.9 及以上版本的 Qt Quick。配置好 Android 构建环境后，按需选择以下命令生成 ARM64 APK：

```bash
# Debug
python scripts/devtool.py build-android --preset arm64-debug

# Release
python scripts/devtool.py build-android --preset arm64-release
```

Release APK 需签名后才能安装。工具链配置、主机调试和签名步骤见 [Android 构建说明](docs/android-build.md)。

## 用户手册

电脑端和移动端中文手册使用 Typst 编写，源码和截图位于 `manual/`，不参与 CMake 构建。安装 Typst 0.14 及以上版本、静态版思源黑体和思源宋体后，执行：

```bash
python scripts/build_manual.py --require-screenshots
```

| 手册 | 源文件 | 输出文件 |
| --- | --- | --- |
| 电脑端 | [main.typ](manual/main.typ) | `dist/LabelQt-desktop-zh_CN.pdf` |
| 移动端 | [mobile.typ](manual/mobile.typ) | `dist/LabelQt-mobile-zh_CN.pdf` |

## 开发检查

快速检查和 Linux 回归测试：

```bash
python scripts/devtool.py check --mode fast
python scripts/devtool.py check --mode all --preset linux-debug
```

修改界面翻译后，检查翻译文件并重新生成语言资源：

```bash
python scripts/check_translations.py
cmake --build --preset linux-debug --target release_translations
```

桌面端的外部 Python 自动化接口仍在开发中，相关说明见 [脚本 SDK](sdk/README.md)。

开发约定及项目结构见[贡献指南](CONTRIBUTING.md)、[架构说明](docs/architecture.md)和[代码导览](docs/code-walkthrough.md)。测试及发布流程见[开发工具](docs/devtools.md)、[测试说明](tests/README.md)和[发布检查清单](docs/release-checklist.md)。

## 致谢与许可

LabelQt 的早期交互设计参考了 [LabelMinusinWPF](https://github.com/Yilibala-kid/LabelMinusinWPF)。本项目为独立实现，不包含原 WPF 项目的源代码，也不是 LabelPlus 或 LabelMinus 的官方项目。

LabelQt 自有代码采用 [MIT 许可证](LICENSE.txt)。本程序使用 Qt 6，相关 Qt 库遵循 [LGPLv3](LICENSES/Qt/LGPL-3.0-only.txt)，随包提供 [Qt 声明](LICENSES/Qt/NOTICE.txt)及 LGPLv3、[GPLv3](LICENSES/Qt/GPL-3.0-only.txt) 全文。Windows 和 Android 所用的 Qt 对应源码及重建说明见同版本发行页的 `compliance` 压缩包。

桌面端可在“帮助 → 开源许可”中离线查看许可正文，也可通过 `--licenses` 输出。其他依赖见[第三方声明](THIRD_PARTY_NOTICES.md)。截图中的示例漫画和译文不属于软件源码许可范围，详见[素材说明](manual/SCREENSHOTS.md)。
