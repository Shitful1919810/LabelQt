LabelQt | 从源码构建
====================

下面所有命令都在仓库根目录执行，除非特别说明。Linux 用 Bash，Windows 用 PowerShell。
第一次编译建议先跑本机 Debug。只想装软件请看 GitHub Releases，不用装开发工具。

  1. 源码和公共依赖
  2. Linux 桌面端：Debug、Release、RPM
  3. Windows 桌面端：VS 2022、Ninja、动态部署与静态版
  4. Android：主机调试、ARM64 APK、安装
  5. 中文手册与提交前检查

1. 把子模块也拉下来
-------------------

  git clone --recurse-submodules https://github.com/Shitful1919810/LabelQt.git
  cd LabelQt

已有 Git 仓库，或者换分支后依赖版本变了：

  git submodule update --init --recursive
  git submodule status --recursive

third_party/diff-match-patch 是子模块。行首有减号表示还没初始化。GitHub 的
Download ZIP 不包含完整子模块，请用 Git 克隆。不要自行把依赖换成上游最新版。

  cmake --version
  cmake --list-presets=all

CMakeLists.txt 的最低版本是 3.24，仓库的 v6 预设请用 CMake 3.25 或更新版本。
预设按操作系统显示。下文 configure 用 cmake --preset，编译用 cmake --build --preset。
不同编译器、Qt、架构和链接方式不要共用构建目录。切换工具链后可用
cmake --fresh --preset 预设名 重新配置，记得重新传入工具链和自定义选项。

桌面依赖：支持 C++23 的编译器、Qt 6.5+（Core、Gui、Widgets、Concurrent，
测试还需要 Test）、Qt6Keychain、zlib。Linux / Windows Release 还要求 Qt Svg 和
LinguistTools。建议装 libarchive >= 3.6，否则图校只能选已经解压的图片或目录，
不能直接读取压缩包。开发脚本用 Python 3.10+，普通桌面编辑不需要 Python。

2. Linux 桌面端
----------------

以 Fedora 45 为例。其他发行版请换成相应的开发包，尤其注意选 Qt 6 版本的 Keychain。

  sudo dnf install git cmake ninja-build gcc-c++ python3 qt6-qtbase-devel qt6-qttools-devel qt6-qtsvg-devel qtkeychain-qt6-devel zlib-ng-compat-devel libarchive-devel

2.1 Debug 和测试

  cmake --preset linux-debug
  cmake --build --preset linux-debug --parallel 4
  ctest --preset linux-debug
  ./build/linux/debug/src/labelqt

没有图形会话的测试机可用 QT_QPA_PLATFORM=offscreen ctest --preset linux-debug。
内存吃紧就把并行数降到 2。若编译器走 ccache，配置在 Threads 探测处失败，可试：

  cmake -E env CCACHE_DISABLE=1 cmake --fresh --preset linux-debug
  cmake -E env CCACHE_DISABLE=1 cmake --build --preset linux-debug --parallel 4

2.2 Release

  cmake --preset linux-release
  cmake --build --preset linux-release --parallel 4
  ctest --test-dir build/linux/release --output-on-failure
  ./build/linux/release/src/labelqt

可在可执行文件后加带引号的工程 TXT 路径。Release 已设安装前缀 /usr，
本地调试不用 sudo 安装。只想检查安装目录结构，可先装到临时目录：

  cmake --install build/linux/release --prefix "$PWD/build/stage/usr"

2.3 制作 RPM

在与目标发行版匹配的系统上构建。下面以 Fedora 45、正式版本、不装示例脚本为例。
fc45 是包名中的发行版标记，不会把其他系统编译的程序转换成 Fedora 45 程序。

  sudo dnf install rpm-build rpmlint
  cmake --preset linux-release -DLABELQT_PRERELEASE= -DLABELQT_RPM_DIST_TAG=fc45 -DLABELQT_INSTALL_OFFICIAL_AUTOMATION_SCRIPTS=OFF
  cmake --build --preset linux-release --parallel 4
  cpack --config build/linux/release/CPackConfig.cmake -G RPM -B dist
  ls -lh dist/*.rpm

把下一行的路径换成刚生成的文件，避免通配符选到旧版本：

  pkg=./dist/实际文件名.rpm
  rpm -qpi "$pkg"
  rpm -qpl "$pkg"
  rpm -qpR "$pkg"
  rpmlint "$pkg"
  sudo dnf install "$pkg"
  /usr/bin/labelqt

包版本取自根 CMakeLists.txt 中的 project(VERSION)，不是手册版本或 Git 标签。
预发布可设 -DLABELQT_PRERELEASE=rc.1；正式打包时务必清空这个缓存项。
Linux 静态版和 DEB 属于实验范围，不作为正式交付目标。

3. Windows 桌面端
------------------

装 Visual Studio 2022 的“使用 C++ 的桌面开发”、MSVC v143、Windows SDK、
Git 和 CMake。以下按 x64、vcpkg 经典模式举例。从 VS 的开发者 PowerShell
进入 LabelQt 仓库。已有 vcpkg 就跳过克隆和 bootstrap，并改用实际路径。

  git clone https://github.com/microsoft/vcpkg.git C:\dev\vcpkg
  C:\dev\vcpkg\bootstrap-vcpkg.bat
  $env:VCPKG_ROOT = "C:\dev\vcpkg"
  $vcpkg = "$env:VCPKG_ROOT\vcpkg.exe"
  $toolchain = "$env:VCPKG_ROOT\scripts\buildsystems\vcpkg.cmake"

3.1 动态依赖和 Qt 部署工具

  & $vcpkg install qtbase qttools qtsvg qtkeychain-qt6 zlib libarchive --triplet x64-windows
  $prefix = "$env:VCPKG_ROOT\installed\x64-windows"
  $deploy = Get-ChildItem "$prefix\tools" -Recurse -Filter windeployqt.exe | Select-Object -First 1
  if (!$deploy) { throw "请安装这套 Qt 对应的 windeployqt，再重新配置" }
  $env:Path = "$($deploy.DirectoryName);$env:Path"
  $shared = @("-DCMAKE_TOOLCHAIN_FILE=$toolchain", "-DVCPKG_TARGET_TRIPLET=x64-windows")

使用其他 Qt 安装路径时，也要在配置前把对应 Qt 的 bin 加入 PATH。Qt、编译器、
Keychain 和其他库的架构、运行库与 Debug/Release 必须匹配。不要混用 MinGW 和 MSVC。

3.2 Visual Studio 生成器，动态 Debug

  cmake --preset windows-vs-debug @shared
  cmake --build --preset windows-vs-debug --parallel 4
  cmake --build --preset windows-vs-debug --target deploy_windows
  ctest --preset windows-vs-debug
  .\build\windows-vs\debug\src\Debug\labelqt.exe

3.3 Visual Studio 生成器，动态 Release

  cmake --preset windows-vs-release @shared
  cmake --build --preset windows-vs-release --parallel 4
  cmake --build --preset windows-vs-release --target deploy_windows
  ctest --test-dir build/windows-vs/release -C Release --output-on-failure
  .\build\windows-vs\release\src\Release\labelqt.exe

只复制 EXE 或顶层 DLL 可能导致 “no Qt platform plugin could be initialized”。
先看 EXE 旁的 platforms\qwindows.dll（Debug 通常为 qwindowsd.dll），再检查
imageformats 等插件目录和非 Qt 依赖。deploy_windows 只在配置阶段找到 windeployqt
才会生成；补好 PATH 再跑配置。不要从另一套 Qt 里借插件。

3.4 静态 Release

建议新开 x64 开发者 PowerShell，只重做第 3 节的三个变量赋值，不引入动态 Qt。
静态 Qt 和所有静态依赖要另外安装；不能把动态版目录删掉 DLL 当作静态版。

  & $vcpkg install qtbase "qttools[linguist]:x64-windows" qtsvg qtkeychain-qt6 zlib libarchive --triplet x64-windows-static
  $staticArgs = @("-DCMAKE_TOOLCHAIN_FILE=$toolchain", "-DVCPKG_TARGET_TRIPLET=x64-windows-static")
  cmake --preset windows-vs-static-release @staticArgs
  cmake --build --preset windows-vs-static-release --parallel 4
  .\build\windows-vs\static-release\src\Release\labelqt-static.exe

这个预设只构建 LabelQt，不跑测试，不调用 deploy_windows。请另跑动态 Debug 回归，
并在没装开发环境的机器上验证启动、打开 JPG/PNG、翻译资源、保存和图校。
发布前看 docs/release-checklist.md 和 docs/windows-static-relinking.md，核对本次
使用的依赖许可证、对应源码和重链接材料。分发包不要直接照搬整个 build 目录。

  python scripts/package_windows_release.py --help
  python scripts/package_windows_msi.py --help

3.5 改用 Ninja（可选）

在已初始化 MSVC x64 环境且 ninja 在 PATH 的终端中，沿用上面的动态依赖和 @shared：

  cmake --preset windows-debug @shared
  cmake --build --preset windows-debug
  cmake --build --preset windows-debug --target deploy_windows
  ctest --preset windows-debug
  cmake --preset windows-release @shared
  cmake --build --preset windows-release
  cmake --build --preset windows-release --target deploy_windows

可执行文件分别在 build/windows/debug/src/ 和 build/windows/release/src/。
静态版改用第 3.4 节环境和 @staticArgs，两条命令的预设名均换成 windows-static-release。

4. Android 技术预览
-------------------

4.1 先在 Linux 电脑上调移动界面（可选，不生成 APK）

在第 2 节的依赖上加 Qt 6.9+ 的 Quick、QuickControls2 和 Svg，必须有 libarchive。
Fedora 上可先安装 qt6-qtdeclarative-devel 及对应的 Qt Quick 运行时。

  cmake --preset mobile-host-debug
  cmake --build --preset mobile-host-debug --parallel 4
  ctest --preset mobile-host-debug
  ./build/mobile-host/src/mobile/LabelQtMobile

这个窗口适合检查布局，不能代替 Android 文件选择器、输入法、分享和后台恢复测试。

4.2 准备 ARM64 工具链（以 Linux 主机为例）

装同版本 Qt 6.10.2 的 gcc_64 主机工具和 android_arm64_v8a 目标库，带上
Qt Image Formats、Quick、Svg 和 LinguistTools。另需 JDK 17、Android SDK
Platform 36、Build Tools 36.0.0、Platform Tools、NDK 27.2.12479018、Ninja。
先在 SDK Manager 安装组件并接受许可。把下面的目录改成本机安装位置：

  export QT_ANDROID_DIR="$HOME/Qt/6.10.2/android_arm64_v8a"
  export QT_HOST_PATH="$HOME/Qt/6.10.2/gcc_64"
  export ANDROID_SDK_ROOT="$HOME/Android/Sdk"
  export ANDROID_NDK_ROOT="$ANDROID_SDK_ROOT/ndk/27.2.12479018"
  export JAVA_HOME=/path/to/jdk-17
  export PATH="$JAVA_HOME/bin:$ANDROID_SDK_ROOT/platform-tools:$PATH"

首次配置、打包需要联网获取固定版本的 libarchive、XZ/liblzma 和 Gradle/Maven 依赖。
推荐从仓库根目录用辅助命令，按用途任选一种：

  python scripts/devtool.py build-android --preset arm64-debug
  python scripts/devtool.py build-android --preset arm64-relwithdebinfo

也可直接走 CMake。下面的构建预设已选择 apk 目标，不用自己找 Gradle 项目：

  cmake --preset android-arm64-debug
  cmake --build --preset android-arm64-debug --parallel 4
  cmake --preset android-arm64-relwithdebinfo
  cmake --build --preset android-arm64-relwithdebinfo --parallel 4

4.3 安装到 Android 9+ ARM64 设备

打开 USB 调试，连线并在设备上授权。下面两条 install 对应两种包，装其中一种即可：

  adb devices
  adb install -r build/android/arm64-debug/src/mobile/android-build/LabelQtMobile.apk
  adb install -r build/android/arm64-relwithdebinfo/src/mobile/android-build/LabelQtMobile.apk

Debug 用来调试，RelWithDebInfo 用来测性能。两者都使用调试签名。
签名不匹配时不要直接卸载，先把本地工程分享 ZIP 到外部并核实备份。
更多关于环境默认值、真机验证、签名和发布条件的信息见 docs/android-build.md。

4.4 生成未签名 Release APK

  python scripts/devtool.py build-android --preset arm64-release

产物：build/android/arm64-release/src/mobile/android-build/LabelQtMobile.apk。
这份文件不能直接分发，请按照 docs/android-build.md 的“ARM64 Release 与签名”
使用自己的长期密钥签名，检查签名、对齐和版本后再安装测试。

5. 用户手册和开发检查
----------------------

两本中文手册是独立的 Typst 工程，不参与 CMake 编译。安装 Typst 0.14+、静态版
思源黑体和思源宋体，详见 manual/README.md。

  python scripts/build_manual.py --require-screenshots

生成 dist/LabelQt-desktop-zh_CN.pdf 和 dist/LabelQt-mobile-zh_CN.pdf。
提交前的快速检查和 Linux 回归：

  python scripts/devtool.py check --mode fast
  python scripts/devtool.py check --mode all --preset linux-debug

改动翻译后还要重新生成语言资源：

  python scripts/check_translations.py
  cmake --build --preset linux-debug --target release_translations

工程分层见 docs/architecture.md，开发辅助命令见 docs/devtools.md。
正式打包前逐项检查 docs/release-checklist.md。
