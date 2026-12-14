# LabelQt

LabelQt 是一个使用 C++ 和 Qt 6 开发的跨平台 LabelPlus 文本工程编辑器，支持漫画翻译标注、译文校对和成图检查。桌面端支持 Windows 和 Linux，Android 端目前为技术预览版。

程序可以从图片目录新建工程，也可以打开已有的 LabelPlus `.txt` 工程。译文、分组和标注位置保存在工程文件中，不会直接写入原图。

![桌面端主界面：图像标记、标签列表与译文编辑区](manual/assets/main-window.png)

## 功能概览

- **翻译标注**：在图像预览区添加、移动和删除标签，双击标记或列表中的文字编辑译文。支持多选、分组筛选、撤销和重做。
- **查找与替换**：按页码和分组查找译文，定位到对应的图像标记。批量替换前可逐条预览并选择需要修改的内容。
- **页面管理**：在列表或缩略图视图中调整页序、移除页面，按指定格式批量重命名图片，或为缺图页重新指定图片。
- **工程合并**：按页合并多份工程。对于重复页面，可对照预览选择保留的内容，并在保存前调整页序。
- **译文校对**：保留本轮校对开始时的译稿，记录修改内容，支持为标签或整页添加批注并跟踪处理状态。
- **差异对比**：查看本轮校对的修改，或比对两份独立工程。支持按页面和变更类型筛选，导出 PDF 或 HTML 报告。
- **图校**：并排显示原图与成图，或在单图模式下切换对照。支持联动缩放与平移、手动配页、框选问题区域、导出报告和复查返稿。

![桌面端图校：左侧为原图，右侧为成图](manual/assets/review.png)

<details>
<summary>页面管理与校对变更截图</summary>

![页面管理：缩略图视图与页序调整](manual/assets/page-manager.png)
![校对变更：原译稿、校对稿及批注](manual/assets/proofread-diff.png)

</details>

## Android 技术预览

Android 端适用于 Android 9 及以上的 ARM64 手机和平板。支持导入工程压缩包或 TXT，也可从仅包含原图的压缩包新建工程。应用在本机保存独立副本，不会修改导入的文件。

<p align="center">
  <img src="manual/assets/phone-editor.png" width="31%" alt="移动端译文编辑">
  <img src="manual/assets/phone-proof.png" width="31%" alt="移动端校对变更">
  <img src="manual/assets/phone-marked.png" width="31%" alt="移动端图校问题标注">
</p>

移动端支持编辑译文、查找标签、添加校对批注、检查成图及分享 PDF 报告。通过“分享 ZIP”导出的工程包含译稿、图片和校对记录，可在桌面端解压后继续编辑。图校记录需与原图、成图单独传递。页面管理、批量替换、工程合并和独立工程比对目前仅在桌面端提供。

截图采集于 Fedora 45 KDE。移动端截图来自 Qt Quick 前端的主机构建，并非 Android 真机截屏。示例漫画[《天狗の新聞屋さん》](https://www.pixiv.net/artworks/53746064)由 **ベルの巣** 制作，首发于 2015 年 5 月 10 日。

## 从源码构建

以下命令默认在仓库根目录执行。Linux 示例使用 Bash，Windows 示例使用 Visual Studio 开发者 PowerShell。

- [源码与依赖](#源码与依赖)
- [Linux 桌面端与 RPM](#linux-桌面端与-rpm)
- [Windows 桌面端](#windows-桌面端)
- [Android 与 APK](#android-与-apk)
- [用户手册](#用户手册)
- [开发检查](#开发检查)

### 源码与依赖

`third_party/diff-match-patch` 以 Git 子模块引入。GitHub 提供的源码 ZIP 不包含完整子模块，建议使用以下命令克隆仓库：

```bash
git clone --recurse-submodules https://github.com/Shitful1919810/LabelQt.git
cd LabelQt
```

已有本地仓库时，或切换分支后子模块版本发生变化时，执行：

```bash
git submodule update --init --recursive
git submodule status --recursive
```

状态行以 `-` 开头表示子模块尚未初始化。请使用主仓库指定的子模块提交。

| 依赖 | 要求 |
| --- | --- |
| 编译器 | 支持 C++23 |
| CMake | 工程最低要求 3.24，使用仓库中的 v6 预设需要 3.25 或更高版本 |
| 桌面 Qt | Qt 6.5 及以上，包含 Core、Gui、Widgets、Concurrent；测试需要 Test，Release 构建还需要 Svg 和 LinguistTools |
| 桌面依赖 | Qt6Keychain、zlib |
| libarchive | 3.6 及以上。桌面端可选，未安装时图校不支持直接读取压缩包；移动端必需 |
| Python | 开发脚本需要 Python 3.10 及以上，常规桌面编辑功能不依赖 Python |

查看当前环境可用的预设：

```bash
cmake --version
cmake --list-presets=all
```

不同编译器、Qt 版本、目标架构和链接方式应使用独立构建目录。切换工具链后，可使用 `cmake --fresh --preset <预设名>` 重新配置，并重新指定工具链及自定义选项。

### Linux 桌面端与 RPM

以下以 Fedora 45 为例。其他发行版请安装对应的开发包，其中 QtKeychain 应使用 Qt 6 版本。

```bash
sudo dnf install git cmake ninja-build gcc-c++ python3 \
  qt6-qtbase-devel qt6-qttools-devel qt6-qtsvg-devel \
  qtkeychain-qt6-devel zlib-ng-compat-devel libarchive-devel
```

#### Debug 构建与测试

```bash
cmake --preset linux-debug
cmake --build --preset linux-debug --parallel 4
ctest --preset linux-debug
./build/linux/debug/src/labelqt
```

无图形会话时可使用 `QT_QPA_PLATFORM=offscreen ctest --preset linux-debug` 运行测试。内存不足时可降低并行度。若启用 ccache 后 CMake 在检测 Threads 时失败，可临时禁用 ccache：

```bash
cmake -E env CCACHE_DISABLE=1 cmake --fresh --preset linux-debug
cmake -E env CCACHE_DISABLE=1 cmake --build --preset linux-debug --parallel 4
```

#### Release 构建

```bash
cmake --preset linux-release
cmake --build --preset linux-release --parallel 4
ctest --test-dir build/linux/release --output-on-failure
./build/linux/release/src/labelqt
```

可在启动命令后指定工程 TXT 路径。Release 的默认安装前缀为 `/usr`，本地运行无需安装。以下命令可在临时目录中检查安装布局：

```bash
cmake --install build/linux/release --prefix "$PWD/build/stage/usr"
```

#### 生成 RPM

应在与目标发行版匹配的环境中构建。以下示例生成 Fedora 45 正式版 RPM，不包含自动化脚本。`fc45` 仅指定包名中的发行版标记。

```bash
sudo dnf install rpm-build rpmlint
cmake --preset linux-release \
  -DLABELQT_PRERELEASE= \
  -DLABELQT_RPM_DIST_TAG=fc45 \
  -DLABELQT_INSTALL_OFFICIAL_AUTOMATION_SCRIPTS=OFF
cmake --build --preset linux-release --parallel 4
cpack --config build/linux/release/CPackConfig.cmake -G RPM -B dist
ls -lh dist/*.rpm
```

将 `pkg` 设置为实际生成的 RPM 路径，检查包信息、文件列表及依赖后安装：

```bash
pkg=./dist/labelqt-1.0.0-1.fc45.x86_64.rpm
rpm -qpi "$pkg"
rpm -qpl "$pkg"
rpm -qpR "$pkg"
rpmlint "$pkg"
sudo dnf install "$pkg"
/usr/bin/labelqt
```

版本号来自根目录 `CMakeLists.txt` 中的 `project(VERSION)`。预发布版本可设置 `-DLABELQT_PRERELEASE=rc.1`，正式构建时需清空该缓存项。Linux 静态构建和 DEB 包为实验性目标。

### Windows 桌面端

以下以 Visual Studio 2022、MSVC v143、Windows SDK 和 vcpkg 经典模式为例，目标架构为 x64。安装 Visual Studio 时选择“使用 C++ 的桌面开发”工作负载，另需 Git 和 CMake。

在 x64 开发者 PowerShell 中初始化 vcpkg。已安装 vcpkg 时，可跳过前两条命令并设置实际路径。

```powershell
git clone https://github.com/microsoft/vcpkg.git C:\dev\vcpkg
C:\dev\vcpkg\bootstrap-vcpkg.bat
$env:VCPKG_ROOT = "C:\dev\vcpkg"
$vcpkg = "$env:VCPKG_ROOT\vcpkg.exe"
$toolchain = "$env:VCPKG_ROOT\scripts\buildsystems\vcpkg.cmake"
```

#### 动态链接依赖

```powershell
& $vcpkg install qtbase qttools qtsvg qtkeychain-qt6 zlib libarchive --triplet x64-windows
$prefix = "$env:VCPKG_ROOT\installed\x64-windows"
$deploy = Get-ChildItem "$prefix\tools" -Recurse -Filter windeployqt.exe | Select-Object -First 1
if (!$deploy) { throw "未找到与当前 Qt 版本对应的 windeployqt" }
$env:Path = "$($deploy.DirectoryName);$env:Path"
$shared = @("-DCMAKE_TOOLCHAIN_FILE=$toolchain", "-DVCPKG_TARGET_TRIPLET=x64-windows")
```

使用其他 Qt 安装路径时，需在配置前将对应的 `bin` 目录加入 `PATH`。Qt、QtKeychain 及其他依赖的架构、运行库和构建配置必须一致，不应混用 MinGW 与 MSVC。

#### Visual Studio 动态 Debug

```powershell
cmake --preset windows-vs-debug @shared
cmake --build --preset windows-vs-debug --parallel 4
cmake --build --preset windows-vs-debug --target deploy_windows
ctest --preset windows-vs-debug
.\build\windows-vs\debug\src\Debug\labelqt.exe
```

#### Visual Studio 动态 Release

```powershell
cmake --preset windows-vs-release @shared
cmake --build --preset windows-vs-release --parallel 4
cmake --build --preset windows-vs-release --target deploy_windows
ctest --test-dir build/windows-vs/release -C Release --output-on-failure
.\build\windows-vs\release\src\Release\labelqt.exe
```

`deploy_windows` 目标仅在配置时找到 `windeployqt` 后生成。若目标缺失，请检查 `PATH` 并重新配置。

如果启动时提示 `no Qt platform plugin could be initialized`，请检查可执行文件所在目录下的 `platforms\qwindows.dll`（Debug 通常为 `qwindowsd.dll`）、`imageformats` 及其他运行时依赖。仅复制 EXE 和顶层 DLL 无法完成部署，插件须与构建使用的 Qt 版本一致。

#### Visual Studio 静态 Release

在新的 x64 开发者 PowerShell 中设置 `$env:VCPKG_ROOT`、`$vcpkg` 和 `$toolchain`，无需将动态 Qt 目录加入 `PATH`。静态构建使用独立的 `x64-windows-static` 依赖。

```powershell
& $vcpkg install qtbase "qttools[linguist]:x64-windows" qtsvg qtkeychain-qt6 zlib libarchive --triplet x64-windows-static
$staticArgs = @("-DCMAKE_TOOLCHAIN_FILE=$toolchain", "-DVCPKG_TARGET_TRIPLET=x64-windows-static")
cmake --preset windows-vs-static-release @staticArgs
cmake --build --preset windows-vs-static-release --parallel 4
.\build\windows-vs\static-release\src\Release\labelqt-static.exe
```

该预设仅构建应用程序，不运行测试，也不调用 `deploy_windows`。应另行使用动态 Debug 预设执行回归测试，并在未安装开发环境的系统上验证程序启动、JPG/PNG 加载、界面翻译、工程保存及图校功能。

如需与 GitHub Actions 一致，仅编译 Release 依赖和主机工具，并生成独立 EXE 和配套材料 ZIP，可直接执行：

```powershell
python scripts/build_windows_static.py --vcpkg "$env:VCPKG_ROOT" --release-only
```

此命令使用独立的 vcpkg triplet，无需预先执行上述静态依赖安装命令。工具链版本和源码要求见
[Windows 静态重链接说明](docs/windows-static-relinking.md)。其他打包方式可通过以下命令查看：

```powershell
python scripts/package_windows_release.py --help
python scripts/package_windows_msi.py --help
```

#### Ninja 构建

安装 Ninja 并初始化 MSVC x64 环境后，使用上述动态依赖及 `@shared` 参数：

```powershell
cmake --preset windows-debug @shared
cmake --build --preset windows-debug
cmake --build --preset windows-debug --target deploy_windows
ctest --preset windows-debug

cmake --preset windows-release @shared
cmake --build --preset windows-release
cmake --build --preset windows-release --target deploy_windows
```

动态构建产物分别位于 `build/windows/debug/src/` 和 `build/windows/release/src/`。静态构建使用前述静态依赖及 `@staticArgs` 参数：

```powershell
cmake --preset windows-static-release @staticArgs
cmake --build --preset windows-static-release
```

### Android 与 APK

#### 在 Linux 主机上调试移动端界面

主机构建需要 Qt 6.9 及以上版本的 Quick、QuickControls2、Svg 和 libarchive。在 Fedora 上，除桌面端依赖外，还需安装 `qt6-qtdeclarative-devel` 及对应的 Qt Quick 运行时。

```bash
cmake --preset mobile-host-debug
cmake --build --preset mobile-host-debug --parallel 4
ctest --preset mobile-host-debug
./build/mobile-host/src/mobile/LabelQtMobile
```

主机构建用于验证移动端布局和交互，不生成 APK。Android 文件选择器、输入法、系统分享和后台恢复需在设备上另行验证。

#### ARM64 工具链

以下以 Linux 主机为例。安装相同版本的 Qt 主机工具和 Android 目标库，示例使用 Qt 6.10.2 的 `gcc_64` 和 `android_arm64_v8a`，包含 Qt Image Formats、Quick、Svg 和 LinguistTools。

另需 JDK 17、Ninja、Android SDK Platform 36、Build Tools 36.0.0、Platform Tools 和 NDK 27.2.12479018。通过 SDK Manager 安装组件并接受许可后，按实际路径设置环境变量：

```bash
export QT_ANDROID_DIR="$HOME/Qt/6.10.2/android_arm64_v8a"
export QT_HOST_PATH="$HOME/Qt/6.10.2/gcc_64"
export ANDROID_SDK_ROOT="$HOME/Android/Sdk"
export ANDROID_NDK_ROOT="$ANDROID_SDK_ROOT/ndk/27.2.12479018"
export JAVA_HOME=/path/to/jdk-17
export PATH="$JAVA_HOME/bin:$ANDROID_SDK_ROOT/platform-tools:$PATH"
```

首次配置和打包需要联网获取指定版本的 libarchive、XZ/liblzma 及 Gradle/Maven 依赖。

#### 调试与性能测试

Debug 用于调试，RelWithDebInfo 用于性能测试。两种构建均使用调试签名，按需选择：

```bash
python scripts/devtool.py build-android --preset arm64-debug
python scripts/devtool.py build-android --preset arm64-relwithdebinfo
```

也可直接使用 CMake 预设。以下构建预设已指定 `apk` 目标：

```bash
cmake --preset android-arm64-debug
cmake --build --preset android-arm64-debug --parallel 4

cmake --preset android-arm64-relwithdebinfo
cmake --build --preset android-arm64-relwithdebinfo --parallel 4
```

在 Android 9 及以上的 ARM64 设备上启用 USB 调试，连接设备并授权后，选择与构建配置对应的安装命令：

```bash
adb devices

# Debug
adb install -r build/android/arm64-debug/src/mobile/android-build/LabelQtMobile.apk

# RelWithDebInfo
adb install -r build/android/arm64-relwithdebinfo/src/mobile/android-build/LabelQtMobile.apk
```

**不同签名的 APK 无法直接覆盖安装。** 卸载前，请将本地工程导出为 ZIP，另存图校记录、原图和成图，并确认备份可用。

#### Release APK

```bash
python scripts/devtool.py build-android --preset arm64-release
```

生成的 `build/android/arm64-release/src/mobile/android-build/LabelQtMobile.apk` 尚未签名。请按 [Android 构建与签名说明](docs/android-build.md#arm64-release-与签名)使用长期密钥签名，检查证书、文件对齐和版本信息后再安装测试。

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

项目源码采用 [MIT 许可证](LICENSE.txt)。第三方依赖的许可信息见[第三方声明](THIRD_PARTY_NOTICES.md)。截图中的示例漫画和译文不属于软件源码许可范围，详见[素材说明](manual/SCREENSHOTS.md)。
