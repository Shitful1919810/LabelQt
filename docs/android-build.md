# Android 技术预览：构建与测试

此分支开始实现 [完整移植方案](android-port-plan.md)，当前不是正式 Android 发行版。
桌面仍使用 Widgets；移动界面使用 Qt Quick，复用工程格式、身份、编辑命令、撤销、持久化和校对服务。

普通用户请先读 [使用说明](android-user-guide.md)；开发与 Agent 协作请读
[工程约定](android-development.md)。本文负责构建、资源限制和验证记录。

## 当前可用范围

- ZIP、7z、RAR/RAR5、POSIX tar、tar.gz / TXT 导入为独立本机副本；不会改写 QQ 下载的原文件。
- 按文件头识别归档，支持扩展名误写为 `.zip` 的 RAR。没有 TXT 的原图包自动新建工程，
  按相对路径自然排序、保留子目录，复用共享默认分组和稳定身份；不跨压缩包自动合并。
- 启动首页直接展示本地工程及导入入口，可直接打开、重命名、删除；打开工程后仍可从左上角抽屉切换。
  首次扫描在后台进行，首页与抽屉使用同一个模型和列表组件。
- 工程列表抽屉提供右上角关闭按钮；也可点击抽屉外区域或使用返回键关闭，不必切换工程。
- 每个工程右侧菜单可重命名或删除本机副本；灰色时间表示正文最近成功保存的时间。
  改显示名不会改 TXT、图片文件名或工程身份；删除需确认且不可撤销，不删除原始导入文件或已分享的 ZIP。
- 新导入的工程标题采用来源压缩包名称（去掉扩展名），Android 从文件提供者读取显示名，
  不把私有暂存文件的随机名称当成工程名。已导入的旧工程标题不会自动改写。
- 手机图像/标签分页与宽屏并列布局，分页、缩放、平移、重叠标记选择。
- 工具按钮使用随包附带的 SVG，不依赖手机字体的特殊符号。标记可见主体为 22 dp，触摸热区保持 48 dp。
- marker 按工程完整分组顺序使用 `AppPreferences.groupStyles` 的颜色和圆形/方形，筛选不会改变颜色对应关系。
  选中只强调外圈，不覆盖分组颜色；尺寸保持移动端触摸设计。未配置分组沿用桌面的黑色圆形回退规则。
- 两指缩放后必须全部抬指才能开始新手势；剩余一指不会接管为拖动或提交标签移动。
- 文本编辑且键盘展开或可用高度不足时收起分页和视图切换，显示图像与有界高度的滚动编辑区。
  添加/移动模式始终保留工具切换；键盘收起且高度足够时恢复导航，不以残留文本焦点继续隐藏。
  顶部键盘按钮结束编辑并收起输入法；紧凑编辑时从标签页也能看到图像。
- 单标签新增、删除、文本和分组编辑、标记移动，撤销/重做与分组筛选、新增分组。
- 编辑后延迟自动保存，切换工程和导出前保存，进入后台时尝试提交输入并保存。
- 开始/确认结束校对，标签/页面批注的编辑、删除、筛选、解决、跳转及重新关联，纯批注与文本差异预览。
  复用桌面校对轮次与批注命令，迟到的 diff 结果不能覆盖新会话，过期对话框不能提交旧草稿。
- 快照 ZIP 导出，Android 文件选择器、接收 VIEW/SEND 和只读系统分享桥接。
- 图校问题清单可分享筛选后的 PDF；真机检查无 TXT、缺成图、横屏、取消和重复分享，核实 QQ 可打开 PDF。
- 分享校对 PDF：可改文件名、选择全部或当前页、取消生成；与桌面共用 A4 分页渲染，含双图、差异和批注。
  PDF/ZIP 共用暂存发布、七天缓存及 2 GiB 配额，不把 PDF 作为工程导入。
- 分享前可修改 ZIP 文件名，默认使用原导入包的名称并改为 `.zip`；拒绝路径和不安全字符。
  同名导出互不覆盖。旧工程没有原 ZIP 名记录时，使用已有工程标题作为默认名。

目前有意不展示未接通的入口：页面管理/改名/补图、工程合并、直接从图片目录新建、全文替换、标签多选排序、
选区截图、外部工程比较/人工配对、独立 TXT/HTML 导出、完整偏好与恢复草稿界面。
Python 不属于 Android 计划范围。上述其他能力仍在完整首版范围内，不能视为已取消。

预览限制：

- 一个压缩包最多有一个工程 TXT；多 TXT 包明确拒绝，不猜测哪个是译稿。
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
本次采用：Qt 6.10.2（`android_arm64_v8a`、Qt Image Formats 插件及同版本 `gcc_64` 主机工具）、NDK 27.2.12479018（r27c）、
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
ZIP 条目、工程图片引用和工作区内部的链接仍被拒绝。若旧测试包出现
“传输路径中不允许包含链接：/data/user/0/org.labelqt.mobile/files”，请覆盖安装修正后的 APK；
无需申请全部文件访问权限，也不必卸载或清除现有数据。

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
python scripts/devtool.py module-map android
```

主机可执行文件：`build/mobile-host/src/mobile/LabelQtMobile`。可传一个本地 ZIP/TXT 路径触发导入；
这是便于 UI 开发的主机前端，不替代桌面 Widgets 发行版。主机 TXT 导入可复制明确选择文件的相邻图片，
Android 则只复制得到授权的内容，不推测 URI 的真实磁盘路径。

移动测试包含归档攻击/预算/失败原子性、工作区改名/删除及模型稳定更新、缓存清理范围/配额、
自定义分享名称、稳定选择与撤销、校对会话过期、QML 编辑与小屏/宽屏布局。
`LABELQT_SCREENSHOT_DIR=/absolute/path` 可让 `MobileShellTests` 保存布局截图。
桌面回归必须另跑 `cmake --build --preset linux-debug` 与 `ctest --preset linux-debug`。
遇到本机 ccache 权限问题，可按根目录约定加 `cmake -E env CCACHE_DISABLE=1`。

### 本次验证记录（2026-11-11）

- Android ARM64 调试 APK 已实际交叉编译、链接和打包；不是仅配置通过。
- 移动端 5 组测试、桌面端 13 组回归测试全部通过；快速检查与四语言翻译检查通过。
- APK 调试签名验证通过，原生库 ELF LOAD 段和 APK ZIP 条目通过 16 KiB 对齐检查。
- 最终 Manifest 不申请网络、广泛存储或全部文件访问权限；导入与分享使用 URI 授权。
- QML 在主机离屏环境检查小屏、宽屏、编辑、手势和图像解码上限；这不等同于 Android 真机验收。
- 本机试用产物整理在 `dist/android-preview/`，包含 APK、校验和、说明与已收集的依赖材料。
  该目录被 Git 忽略，不应提交 SDK、调试签名密钥或二进制依赖。

已有 vivo/iQOO 真机人工试用反馈，但尚未完成系统性的真机验收，不能据此保证
QQ 各版本、厂商 ROM、软键盘和后台回收行为。
公开发行前仍须完成下方发布门槛。

## 试用顺序

### 图校 G0 / G1 / G1.5

用至少 30 页的工程，在中间页点页码，向上、向下拖动并松手，核对滑动不误选、自动保存不中断滚动；旋转后点选目标页。
在图校标问题，点补充说明，使用中文输入法连续换行、修改开头与末尾；检查候选栏显示时光标与保存按钮可见，收起键盘后能预览和返回，保存后重开核对内容。横屏同时检查分组输入和批注。新建和修改问题时分别点遮罩取消，核对无新增、已有记录未改；从问题清单打开报告后点遮罩只退回清单。
在竖屏、低矮横屏和平板上检查页码弹窗、配对状态和外观；从校对页进入图校，点“添加成图”选源。检查左右滑动、放大后边缘再次起手、捏合取消与短拖回弹；平板切换单双栏后退回、杀进程重进，核对图源、页、焦点和常显面。手机按住对照时切后台、松开及翻页，
检查图像焦点、倍率和系统安全区。多份 TXT、长文件名和放大字体下检查单行操作栏是否遮挡画布。

先从首页导入两份纯图包，确认没有新增工程，再从工程菜单选择图源。测试 QQ 冷启动、连续打开、取消后重投、
额外封面和中间缺页、顺序配页、撤销、重开恢复、删除图包后原工程完好。检查图包导入与分享、维护不能并发。
再导入带单份、两份译稿和 README 的图包，确认只读标记对应正确图片，切换译稿不改动缩放、配页或活动工程。

用带标签的工程和不同分辨率的同构成图测试；再换裁边图、缺图和长图。手机检查按住松手、固定切换、
双指缩放只松一指、后台恢复和返回编辑器；平板检查双栏旋转、分屏和独立定位。长图首屏、反复切换与退出后
分别记录进程内存、纹理占用、延迟和清晰度。`MobileShellTests` 可导出 `review-320/800/1080.png` 布局样例；
主机动作用例与 APK 打包成功均不能替代以上真机验收。

### PDF 与工具栏回归（2026-11-12）

- 桌面 15 组、移动主机 6 组测试通过，包括新增共享 `ProofreadPdfTests` 与持久化审查测试。
- 检查 A4 长文本跨页、缺图、批注、范围过滤、取消保留原文件，以及分享期间继续编辑和任务互斥。
- OpenGL 离屏检查手机/横屏 PDF 弹窗；回归键盘隐藏但文本焦点残留、添加模式在紧凑布局仍可退出。
- ARM64 APK 已重新构建；这些主机与打包结果不代替 vivo/iQOO 输入法和 QQ PDF 收发实测。

本轮编辑安全、弹窗布局、性能及关于页的整改与验证见
[2026-11-12 审查记录](android-review-2026-11-12.md)。
后续全项目审查、ASan/UBSan 结果及未消除风险见 [全项目审查](project-review-2026-11-12.md)。

### 多格式导入验证（2026-11-12）

已验证 ZIP/7z/tar/tar.gz 原图新建、既有 TXT 优先、自然排序、独立身份、导出再导入，
以及路径越界、碰撞、链接、损坏输入、分卷头和输出预算拒绝。
公开 RAR4/RAR5 小样本纳入自动测试；一份扩展名为 ZIP、实际为 RAR5 的本地用户包成功导入 18 页并重新导出。
用户包不提交仓库，可通过 `LABELQT_TEST_IMPORT_ARCHIVE=/absolute/path` 运行可选回归。
追加回归覆盖 macOS 资源文件不误识别、此类路径仍拒绝越界，以及 gzip CRC/长度损坏、截断、
非零尾随数据、拼接流拒绝和零填充兼容。损坏导入不得发布工作区或留下正常结束任务的暂存目录。
上述内容识别验证在主机完成；Android APK 已构建，仍需在真机验证新格式、输入法与 QQ 交接。

### 操作步骤

详细操作、自动保存与本地副本的区别见 [Android 使用说明](android-user-guide.md)。

1. 准备支持的压缩包，包含一个 TXT 和所引用图片，或只包含用于新建工程的原图。
2. 点击“导入压缩包或 TXT”，或在支持标准文件 Intent 的应用里选择用 LabelQt 打开；导入后从本机列表打开。
3. “浏览”模式平移/缩放并点选标记；“添加”模式点图像增加标签；“移动”模式拖动已选标记。
4. 在底部修改文本和分组，用顶部撤销/重做；“标签”页提供文本列表，菜单可筛选分组。
5. “校对”页开始轮次，编辑正文后查看差异、添加页面或标签批注，完成后结束轮次。
6. 顶栏分享面板的“分享 ZIP”确认或修改文件名，确定后保存本机副本，再从固定快照生成 ZIP 并打开分享面板；选择 QQ 或其他接收应用。
7. 接收方下载后通过文件管理器导入。若 QQ 没有把 LabelQt 列为打开方式，先保存文件再用 LabelQt 的系统选择器导入。

## 发布前门槛

必须补齐完整功能、恢复草稿、真机交互和资源压力测试，检查 APK 中每个 `.so` 的 16 KiB ELF 对齐与 ZIP 对齐，
验证系统返回、键盘预编辑、旋转、任务切换、杀进程、URI 撤权和 QQ 冷热启动，不可只检查 APK 文件存在。
依据：[Qt Android 部署](https://doc.qt.io/qt-6.10/deployment-android.html)、
[Android 16 KiB 页](https://developer.android.com/guide/practices/page-sizes)。

Qt 采用动态库，新增 Qml/Quick/QuickControls2/Dialogs 不引入 Qt Virtual Keyboard 等 GPL-only 模块。
公开分发前须按实际 APK 内容收集 Qt 及其内部第三方、AndroidX、libc++、libarchive、liblzma、diff-match-patch 的许可和版本，
提供对应源码获取/重建/自行签名说明；不能把“开源项目”当作不用履行依赖许可证的理由。
见 [第三方声明](../THIRD_PARTY_NOTICES.md) 和 [Qt 许可说明](https://doc.qt.io/qt-6.10/licensing.html)。
