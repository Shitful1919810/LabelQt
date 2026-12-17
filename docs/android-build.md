# Android 技术预览：构建与测试

本页记录 ARM64 工具链、资源限制、验证和发布条件。当前为技术预览，不是正式发行版。
功能及操作见 [使用说明](android-user-guide.md)，开发约束见 [工程约定](android-development.md)，未完成项见 [TODO](../TODO.md#android-技术预览)。

## 预览限制

- 普通工程导入时一个压缩包最多有一个工程 TXT（图校图包可带多份译稿）；多 TXT 包明确拒绝，不猜测哪个是译稿。
  没有 TXT 时扫描支持的图片；TXT 无效则报错，不静默新建。暂不支持 ZIP64、加密、分卷、自解压程序。
- 7z 启用常见 LZMA/LZMA2 解码，RAR 兼容性受 libarchive 限制；不承诺支持所有变种。
  输出字节预算不等于解码器内存上限，固实压缩/超大字典仍可能产生较高内存压力，需真机压力验证。
- 单独 TXT 通过 Android 选择器导入时没有兄弟图片权限，可能成为缺图工程；目前请打包 TXT 和所需图源再导入。
- ZIP 使用 UTF-8 文件名，拒绝含糊的旧编码、路径逃逸、链接、大小写/规范化冲突和超预算内容。
- 外部导入/工程 ZIP 导出限制每页最多 2,000 个、每个工程快照最多 100,000 个标签；正文、校对前后稿和旧版基线分别检查，
  包括存储的已删除标签。超限明确拒绝，不截断；避免导入后标记视图创建海量对象。
  本地列表不套用传输资格限制；编辑超过导出预算后仍保留工程条目，但再次分享 ZIP 可能被拒绝。
  校对状态装饰的读取有独立字节预算，无法检查或正文损坏时显示诊断，不删除工程。
- 安卓导出保留 TXT 注释区，与 PC 共用身份、校对轮次和批注编码；携带当前及历史引用图片。
  必需图片缺失或元数据无效时拒绝导出；ZIP 保存当前轮次，不包含应用偏好、恢复日志或撤销栈。
- 图像使用有界缩略解码，并非大图分块引擎；部分编码仍需全尺寸解码，超限图片会加载失败。
- 自动保存只保证已经成功提交的工程；尚无持久编辑草稿和进程崩溃恢复 UI。强杀进程可能丢失最近尚未保存的输入。
- 工作区与分享产物在应用私有目录。卸载/清除应用数据会删除它们；应先分享工程 ZIP 到外部保存，
  当前轮次和批注随 ZIP 保留，PDF 只用于阅读。
- 接收和分享已实现标准 Android 协议，但真实 QQ、厂商 ROM、中文 IME、旋转/低内存验收尚未完成。
  “打开分享面板”不代表发送成功，更不代表对方已经收到。

## 存储与清理

工作区是用户数据，不自动过期；重复导入会产生独立副本，可从工程列表明确删除多余副本。
删除当前工程前提交编辑并保存，成功移出工作区后关闭会话、停止自动保存并清空撤销，再在后台删除文件。
失败时显示错误；已确认删除但未完成的目录在下次清理时继续处理。

- 正常导入/导出的暂存目录在任务结束时释放；异常退出遗留的 `.staging-import-*` / `.staging-export-*`
  仅在超过 24 小时后清理。普通工程、备份和未解决文件事务材料不属于缓存清理范围。
- 系统接收 `inbox` 原有最多 3 个文件、合计 2 GiB 限制；导入尝试后释放接收副本，启动时清理未完成的 `.part`。
- 已完成分享文件保存在 `outgoing/<随机 ID>/<分享文件名>.zip` 或 `.pdf`，以及图校的 `feedback.png` 和 `review.labelqt-qc.json`，超过 7 天后可清理；旧版平铺的随机名 ZIP 同样处理。
  启动、运行中每小时及导出前尝试清理，和导入/导出串行，不在分享面板返回时立即删除。
- 分享缓存总上限 2 GiB；已满时在生成之前拒绝，发布前再次校验，不为腾空间删除尚未过期的分享包或工程。
  ZIP 预估同时存在的工程副本、压缩包和解压验证副本；PDF 预估图片及文本输出。
  生成前与发布前检查可用空间，预留 256 MiB 给工程保存。预估不是文件系统空间锁或流式硬配额，
  其他程序同时写入、估算误差及介质异常仍可能导致导出失败；失败不发布半成品。
  七天是保留策略，不代表接收方已经读取；跨多日未完成发送时需要重新导出。
- 当前移动端不启用桌面的周期自动备份，不会每次自动保存都生成一份永久副本。
  共用保存事务仍保留一份 `.labelqt-previous` 上一版本，后续保存覆盖它，不无限累积。
  清除应用数据或卸载会同时删除本地工程，不能将其当作清理缓存的日常手段。

## 工具链

移动前端及其主机测试要求 Qt ≥ 6.9（Qt Quick `SafeArea`）；不改变桌面 Widgets 版本要求。
默认工具链：Qt 6.10.2（`android_arm64_v8a`、Qt Image Formats 插件及同版本 `gcc_64` 主机工具）、NDK 27.2.12479018（r27c）、
Android SDK Platform 36 / Build Tools 36.0.0、JDK 17、CMake >= 3.24、Ninja。
Gradle 8.14.3、Android Gradle Plugin 8.10.1、AndroidX Core 1.16.0 来自该 Qt 的官方 Android 模板。
最低 API 28（Android 9），只构建 ARM64。构建 SDK 与 NDK 放在本机即可，不提交到仓库。

Qt 可用官方安装器或 `aqtinstall` 安装；SDK/NDK 用 Android Studio SDK Manager 或官方 `sdkmanager`。
首次配置需下载固定版本 libarchive 3.8.11 与 XZ/liblzma 5.8.4；两者均固定 SHA256。
仅构建 liblzma 库（0BSD），不打包 XZ 命令行工具或 GPL 脚本。首次打包需联网下载 Gradle/Maven 依赖。
Qt / NDK / JDK 版本不能随意混搭，更换后必须重新验证 `std::expected`、JNI、打包和原生库对齐。

```bash
git submodule update --init --recursive
export QT_ANDROID_DIR=/path/to/Qt/6.10.2/android_arm64_v8a
export QT_HOST_PATH=/path/to/Qt/6.10.2/gcc_64
export ANDROID_SDK_ROOT=/path/to/android-sdk
export ANDROID_NDK_ROOT="$ANDROID_SDK_ROOT/ndk/27.2.12479018"
export JAVA_HOME=/path/to/jdk-17
export PATH="$JAVA_HOME/bin:$PATH"

cmake --preset android-arm64-debug
cmake --build --preset android-arm64-debug --parallel 8
```

输出：`build/android/arm64-debug/src/mobile/android-build/LabelQtMobile.apk`。
该目标使用调试签名，仅用于开发测试，不是正式发行签名。正式签名密钥不得放进仓库。
应用 ID 为 `org.labelqt.mobile`。安装测试：

```bash
"$ANDROID_SDK_ROOT/platform-tools/adb" install -r build/android/arm64-debug/src/mobile/android-build/LabelQtMobile.apk
```

### 一键构建

工具链和子模块就绪后，可在仓库根目录直接执行以下任一命令，替代上面的手动配置和构建：

```bash
python scripts/devtool.py build-android --preset arm64-relwithdebinfo
python scripts/devtool.py build-android --preset arm64-debug
```

脚本优先使用已有环境变量。未设置时，Qt Android、Qt 主机、SDK、JDK 分别使用：
`build/android-tools/qt/6.10.2/android_arm64_v8a`、`build/android-tools/qt/6.10.2/gcc_64`、
`build/android-tools/sdk`、`build/android-tools/jdk-17.0.21+9` 的绝对路径。
NDK 默认取 SDK 下的 `ndk/27.2.12479018`，Gradle 缓存默认放在 `build/android-tools/gradle`。
默认设置 `CCACHE_DISABLE=1`、`CMAKE_BUILD_PARALLEL_LEVEL=6`，将 JDK 的 `bin` 加到构建进程的
`PATH` 前端，不修改当前终端环境。这些工具和缓存不提交仓库。

若沙箱内的 Gradle 报 `FileLockContentionHandler` 和 `Could not determine a usable wildcard IP`，
可仅为上面的具体构建命令申请沙箱外执行权限。授权前请确认仓库及其构建脚本可信。

应用启动时会创建并解析系统提供的私有数据根目录，统一使用真实路径。
Android 的 `/data/user/0` 等系统目录可能经过符号链接；这不属于用户文件授权失败。
仅可信的系统根目录在启动边界做此处理，不能对任意导入文件调用路径解析来绕过链接检查。
ZIP 条目、工程图片引用和工作区内部的链接仍被拒绝。

## ARM64 Release 与签名

发布包的 C++ 和 Gradle 构建均使用 Release 配置，性能测试包则使用调试签名。
构建前应核对项目版本和 `src/mobile/CMakeLists.txt` 中的 `QT_ANDROID_VERSION_CODE`（每次发布必须递增）。
按前述工具链要求配置环境，使用保存在仓库外的长期密钥签名。发布前仍需完成真机验收。

```bash
python scripts/devtool.py build-android --preset arm64-release
apk=build/android/arm64-release/src/mobile/android-build/LabelQtMobile.apk
tools="$ANDROID_SDK_ROOT/build-tools/36.0.0"
version=$(python3 -c 'import json; print(json.load(open("version.json"))["version"])')
out=dist/LabelQt-v$version-android-arm64.apk
mkdir -p dist
"$tools/zipalign" -c -P 16 4 "$apk"
"$tools/apksigner" sign --ks "$HOME/.local/share/LabelQt/signing/labelqt.p12" --out "$out" "$apk"
"$tools/apksigner" verify --verbose --print-certs "$out"
"$tools/zipalign" -c -P 16 4 "$out"
"$tools/aapt" dump badging "$out"
```

通过交互式提示输入密码，避免在命令行中传递明文密码。自行构建时，请将密钥路径替换为实际路径。
修改 Qt 后，需将 `QT_ANDROID_DIR` 指向重新构建的 Qt，指定配套主机工具，并在新构建目录中配置工程。
发布时核对签名证书指纹、ELF 对齐和下方验收项。密钥及密码应分开备份，不提交，不随包分发。
不同签名的 APK 无法直接覆盖安装。卸载旧版前，请导出工程 ZIP 和图校记录，保留原图和成图，并确认备份可用。

## 优化版与真机帧率基准

沿用上面的 SDK 环境变量，单独构建测试 APK：

```bash
cmake --preset android-arm64-relwithdebinfo
cmake --build --preset android-arm64-relwithdebinfo --parallel 8
"$ANDROID_SDK_ROOT/platform-tools/adb" install -r build/android/arm64-relwithdebinfo/src/mobile/android-build/LabelQtMobile.apk
```

原生代码和 QML 缓存生成的 C++ 按 `RelWithDebInfo` 优化，未剥离的原生库留在构建目录。
Qt 部署仍使用 Gradle Debug 变体，便于使用同一台电脑的调试签名覆盖安装和执行 `run-as`。
这不是正式发行包。若提示签名不匹配，**不要卸载或清除数据**；先导出重要工程，核对签名。
比较编译优化的影响时，分别安装本次源码的 Debug 和优化包并保持同一刷新率策略。

### 同一 APK 对照

只需安装优化包即可测试手感，默认启用自动高刷请求。量化对比需开启 USB 调试、授权本机，
用专用测试设备：采集会清空并临时开启**整机** SurfaceFlinger 时间统计，不要与其他测帧任务同时运行。
脚本使用 SDK 中的 adb，也可在子命令前加 `--adb /path/to/adb`、`--serial SERIAL`。

1. 关闭录屏，固定系统刷新率设置和省电模式，保持相近温度。同一工程、同一页、同一缩放，图片加载后先操作几秒预热。
2. 运行 `python scripts/android_benchmark.py mode system`，按 Home 再回到应用，暂时不请求高刷。
3. 运行 `python scripts/android_benchmark.py capture pan`。准备时间 3 秒，看到 GO 后连续操作 15 秒直到 STOP。脚本不注入触摸，也不切换工程。
4. 运行 `python scripts/android_benchmark.py mode auto`，再次按 Home 并返回，重复采集。**最后留在 auto**。切换仅限调试包，使用应用私有缓存标记，不改系统刷新率设置。
5. 每组至少三次，交替测试，取各项的中位数。真机基准以同设备的 system 组为准；不同型号或场景不混算。

| 场景参数 | 持续动作 |
| --- | --- |
| `pan` | 图片页用浏览工具放大至约 2 倍，在图中央来回平移，不触发翻页 |
| `pinch` | 同一页反复双指缩放，尽量保持相同节奏和范围 |
| `review` | 固定图校的单双栏和标签开关，放大后拖动画面 |
| `scroll` | 同一份长标签列表往返滚动 |

结果在 `build/android/benchmarks/`。仅保存机型、API、时间、场景、刷新率提示和应用帧统计，不保存整机日志、截图或工程内容。
`last_refresh_hint` 是本进程最近一次调试日志；`requested_hz` 为应用请求（0 代表无请求），
`reported_hz` 是当时的系统报告，不是测得的应用 FPS。缺失或策略不符时先回到前台核对。
`estimated_fps` 由 LabelQt SurfaceView 呈现间隔直方图估算，毫秒分桶会有误差；
重点看 `p95_ms`、`p99_ms` 是否变小，勿以静止画面或手势停顿推算掉帧率。
若系统不提供有效区间、采样覆盖不到八成时长或进程重启，脚本会报错，不用系统刷新率顶替。ADB 断连导致清理失败时，
重连后执行 `adb shell dumpsys SurfaceFlinger --timestats -disable`。

参考：[Android 窗口刷新率提示](https://developer.android.com/reference/android/view/WindowManager.LayoutParams#preferredRefreshRate)、
[SurfaceFlinger 帧间隔统计](https://developer.android.com/games/optimize/vitals/slow-session)。

## 开发验证

安装主机 Qt >= 6.9 的 Quick / QuickControls2 / Svg / LinguistTools / Test 和 libarchive 开发包：

```bash
cmake --preset mobile-host-debug
cmake --build --preset mobile-host-debug --parallel 8
ctest --preset mobile-host-debug
python scripts/check_translations.py
```

主机可执行文件：`build/mobile-host/src/mobile/LabelQtMobile`。可传一个本地 ZIP/TXT 路径触发导入；
这是便于 UI 开发的主机前端，不替代桌面 Widgets 发行版。主机 TXT 导入可复制明确选择文件的相邻图片，
Android 则只复制得到授权的内容，不推测 URI 的真实磁盘路径。

移动测试包含归档攻击/预算/失败原子性、工作区改名/删除及模型稳定更新、缓存清理范围/配额、
自定义分享名称、稳定选择与撤销、校对会话过期、QML 编辑与小屏/宽屏布局。
`LABELQT_SCREENSHOT_DIR=/absolute/path` 可让 `MobileShellTests` 保存布局截图。
桌面回归必须另跑 `cmake --build --preset linux-debug` 与 `ctest --preset linux-debug`。
遇到本机 ccache 权限问题，可按根目录约定加 `cmake -E env CCACHE_DISABLE=1`。

## 试用顺序

### 图校与选页

用至少 30 页的工程，在中间页点页码，向上、向下拖动并松手，核对滑动不误选、自动保存不中断滚动；旋转后点选目标页。
在图校标问题，点补充说明，使用中文输入法连续换行、修改开头与末尾；检查候选栏显示时光标与保存按钮可见，收起键盘后能预览和返回，保存后重开核对内容。横屏同时检查分组输入和批注。新建和修改问题时分别点遮罩取消，核对无新增、已有记录未改；从问题清单打开报告后点遮罩只退回清单。
在竖屏、低矮横屏和平板上检查页码弹窗、配对状态和外观；从校对页进入图校，点“添加成图”选源。检查左右滑动、放大后边缘再次起手、捏合取消与短拖回弹；平板切换单双栏后退回、杀进程重进，核对图源、页、焦点和常显面。手机按住对照时切后台、松开及翻页，
检查图像焦点、倍率和系统安全区。多份 TXT、长文件名和放大字体下检查单行操作栏是否遮挡画布。

从首页进入图校，按图包用途导入两份纯图归档，确认没有新增工程，再从工程菜单选择图源。测试 QQ 冷启动、连续打开、取消后重投、
额外封面和中间缺页、顺序配页、撤销、重开恢复、删除图包后原工程完好。检查图包导入与分享、维护不能并发。
再导入带单份、两份译稿和 README 的图包，确认只读标记对应正确图片，切换译稿不改动缩放、配页或活动工程。

用带标签的工程和不同分辨率的同构成图测试；再换裁边图、缺图和长图。手机检查按住松手、固定切换、
双指缩放只松一指、后台恢复和返回编辑器；平板检查双栏旋转、分屏和独立定位。长图首屏、反复切换与退出后
分别记录进程内存、纹理占用、延迟和清晰度。`MobileShellTests` 可导出 `review-320/800/1080.png` 布局样例；
主机动作用例与 APK 打包成功均不能替代以上真机验收。

### 文件与生命期

- 普通工程导入和图包导入分开测试。用仅 TXT、纯图、多个 TXT、同名异路径、错扩展名及损坏归档检查识别与拒绝行为。私有样本可通过 `LABELQT_TEST_IMPORT_ARCHIVE=/absolute/path` 运行 `ProjectTransferTests`，不提交样本。
- 模拟无权限、不可 seek、未知长度、重复 Intent、撤权、连续接收及低存储。取消或强杀后不得发布半成品、清空原工程或误删恢复材料。
- 在 IME 组字期间切标签、保存、导出、返回；检查旋转、筛选、重叠标记、迟到任务、键盘收起后焦点残留，添加与移动始终可退出。
- 实测 QQ 冷热启动、取消、重试、延迟读取。校对与图校分别验证 PDF 筛选、分页、缺图、生成中切换和分享互斥。图校另测 PNG、记录接续与补图缺失。
- 桌面 → Android 编辑校对 → QQ 分享 ZIP → Windows/Linux 解压打开；对照页名、批注、历史引用及原版 LabelPlus 正文，检查不泄漏私有路径。

## 发布前门槛

至少一台手机、一台平板和两种中文输入法；检查深浅色、大字体、分屏、低内存、慢存储、键鼠和 TalkBack。
升级保留工作区，不兼容版本不得覆盖。对照真机核验[移动端手册](../manual/mobile.typ)的副本、分享、备份和卸载说明。
检查签名、最终 Manifest 权限和 FileProvider 授权范围。

必须补齐完整功能、恢复草稿、真机交互和资源压力测试，检查 APK 中每个 `.so` 的 16 KiB ELF 对齐与 ZIP 对齐，
验证系统返回、键盘预编辑、旋转、任务切换、杀进程、URI 撤权和 QQ 冷热启动，不可只检查 APK 文件存在。
依据：[Qt Android 部署](https://doc.qt.io/qt-6.10/deployment-android.html)、
[Android 16 KiB 页](https://developer.android.com/guide/practices/page-sizes)。

Qt 采用动态库，新增 Qml/Quick/QuickControls2/Dialogs 不引入 Qt Virtual Keyboard 等 GPL-only 模块。
公开分发前须按实际 APK 内容收集 Qt 及其内部第三方、AndroidX、libc++、libarchive、liblzma、diff-match-patch 的许可和版本，
提供对应源码获取/重建/自行签名说明；不能把“开源项目”当作不用履行依赖许可证的理由。
见 [第三方声明](../THIRD_PARTY_NOTICES.md) 和 [Qt 许可说明](https://doc.qt.io/qt-6.10/licensing.html)。
