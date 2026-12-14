# Android 开发与协作约定

本文补充根目录 [AGENTS.md](../AGENTS.md)、[CONTRIBUTING.md](../CONTRIBUTING.md) 和
[架构文档](architecture.md)，适用于人工开发与 Agent。Android 当前是技术预览，不是完整发行版。

## 文档分工

| 文档 | 用途 |
| --- | --- |
| [使用说明](android-user-guide.md) | 只介绍已实现的操作、数据边界与用户可见限制 |
| [构建与测试](android-build.md) | 工具链、命令、存储策略、验证记录与发行门槛 |
| [移植方案](android-port-plan.md) | 完整首版的设计基线，包含尚未实现的能力 |
| [跨端图校方案](image-proofreading-plan.md) | G3 双图浏览、问题反馈、返稿复查与记录接续；G4 图校 PDF 分享 |
| [TODO](../TODO.md) | 实施状态；部分能力完成不等于整个里程碑通过 |
| [2026-11-11 审查](android-review-2026-11-11.md) | 特定时间的审查证据，不替代持续回归 |

进入模块前先执行 `python scripts/devtool.py module-map android`，再按
`label-edit`、`selection`、`proofread`、`recovery` 等主题定位共享服务。
修改产品行为时同步使用说明；修改职责、文件协议、构建或资源策略时同步相应开发文档。
不要把规划中的能力写成现成按钮，也不要把主机测试通过写成真机验收通过。

## 工作区布局

- `WorkspaceNavigation.qml` 只发送导航意图。手机为图像、标签、查找、校对；宽屏保留左侧画布，导航移至右栏顶部，翻页移至顶栏。两者各复用一个实例，宿主槽的可见性只读窗口状态，不能依赖子项的有效可见性。
  `Main.qml` 用同一布局树重排画布、列表和编辑器，切换前提交输入法组字及草稿，提交失败不切换。
- `LabelEditor.qml` 是图片和标签页共用的编辑区，处理输入法组合与草稿；定位、切组和切换标签由主界面统一协调提交。
- `LabelList.qml` 与标记使用同一可见投影；上一条/下一条用 `selectedRow` 找相邻行，再从
  `MobileLabelModel.keyAt()` 获取稳定 ID。不得把可见行号直接传给工程编辑服务。
- `InspectionPanel.qml` 保持查找条件和轮次状态独立；变更按需计算。首页、更多菜单和校对页共用图校 Action。分享面板提供 ZIP、PDF 和可用时的再次分享，分组操作在标签页。PDF 也可由校对页触发同一个 Action，禁止绕过导出中的互斥或对话框校验。
- 宿主测试必须区分单栏上下边界与双栏左右边界，覆盖键盘收起后焦点残留、极短横屏、隐藏组和分享重试。

## 职责边界

| 层或模块 | 应负责 | 不应负责 |
| --- | --- | --- |
| `src/core`、共享编辑/校对/持久化服务 | 格式、稳定身份、版本、命令、撤销、保存与校对规则 | Widgets/QML 布局、Android URI |
| `ProjectCreationService` | 按显式图片列表构建未保存工程、共享默认分组与自然排序规则 | 解包、活动文档切换、写盘 |
| `MobileDocument` | 活动文档的移动适配、选择、编辑草稿、自动保存调度 | 第二套编辑命令、ZIP 解析、平台授权 |
| `MobileLabelModel` | 标签展示角色、分组样式映射、稳定增量刷新 | 直接修改正文或保存文件 |
| `MobileReviewController` | 校对命令适配、异步差异展示与过期检查 | 独立实现轮次、批注或文本 diff 算法 |
| `MobileSearchController` / `InspectionPanel.qml` | 有界异步搜索呈现、筛选、稳定 ID 导航与共用编辑区联动 | 第二套匹配规则、正文替换、直接改画布坐标 |
| `MobileWorkspaceController` / `MobileWorkspaceModel` | 工作区操作编排、任务串行、列表数据 | 归档格式与文件安全规则 |
| `ProjectTransferService` / `TransferArchive` / `TransferSupport` | 导入编排、白名单归档解码、共用路径/IO 校验、快照打包与暂存发布 | 操作活动文档、接受 URI、UI 状态 |
| `WorkspaceStorageService` | 工作区清单、显示名、分享文件名校验、删除与清理策略 | 关闭编辑器、清理撤销栈 |
| `ProofreadReportShareService` / `ProofreadReportService` | 校对快照到报告参数适配、两端共用 PDF 渲染 | 读取活动 UI、直接调用 Intent |
| `MobileImageReview` / `ImageReviewPage.qml` | 工程快照、按工作区 ID 或图包摘要选源、配页与临时对照 | 修改活动工程、以列表行号绑定图源、复用文本校对轮次 |
| `src/mobile/qml` | 呈现、手势、坐标转换、发出命令 | 工程结构修改、业务撤销、磁盘事务 |
| `src/platform/android`、`android/` | Intent、授权流、JNI、FileProvider | 工程解析、编辑、校对或归档规则 |
| `DisplayRefreshController` | 当前 Activity 的窗口刷新率提示、显示器变更监听、调试对照 | 工程状态、Qt 渲染调度、强制切换分辨率或系统模式 |

刷新率控制只由 `LabelQtActivity` 在 `onResume` / `onPause` 启停，在 Android 主线程管理窗口和监听器。
只考虑当前分辨率，API 34 之前只请求设备列出的可用值；没有合适的高刷档时保留系统选择。
不覆盖其他组件设置的窗口模式，不访问 Qt 私有 Surface，不加 QML 定时刷新。测试策略和日志仅对可调试 APK 生效。

构建保持 `LabelQtShared`、`LabelQtDesktop` 与移动目标的边界。
图校用 `ImageReviewPair` 协调视口与可见标签，逐条定位时传入 A 栏实时尺寸，在保持倍率和同步视野的前提下限制空白。图校复用 `ProjectCanvas.qml` 手势与独立的 `MobileLabelModel`。
浏览时画布在手势开始处判定平移或翻页。只在对应边界起手、横向占优、有相邻页时允许翻页；松手后发出目标页码，编辑器走与页码清单相同的提交检查，图校只导航当前配对。移动标记、添加、捏合、按住对照、切后台及取消抓取不得触发翻页。拖动期间不解码相邻页。

图校画布仅在当前手势仍拥有视口时使用起手锚点。另一栏联动、适宽或定位改变视口时，取消原来的拖动和捏合；画布自身同步写入不打断手势。问题和返稿面板与其他模态面板一样，打开时禁用底层画布，释放旧触点不得提交框选或翻页。

同步的是归一化中心与相对栏宽倍率，不做像素配准。单图模式以当前可见视口重新开启同步，取消同步后适宽仅重置当前侧；
双栏与桌面保持一致，以 A 为同步基准。图校安全区内至少 720 × 410 逻辑像素时可切换单双栏；缩窄仅改变布局，不覆盖双栏偏好。`ReviewActionBar.qml` 只发出固定、按住、筛选等操作，
由 `ImageReviewPage.qml` 管理布局和取消手势，`ImageReviewPair` 统一管理常显面和临时反转。底栏依据常显面布局，不因按住而重排；临时查看 B 不清除 A 的选中标签。单图模式的按住对照固定在最右。按可用宽度和文字实测宽度切换完整文案、短文案或仅图标，保留完整无障碍名称。底栏不得纵向扩展挤掉画布。
编辑器与图校的页单共用 `PageListDialog.qml`，用单个纵向 `ListView` 处理滑动。打开和尺寸变化时定位当前页，不在用户滚动时追踪定位。工程页名通过 `pageNamesChanged` 通知，编辑或自动保存不重建页单。`ReviewPageList.qml` 使用共享 `ReviewPageList` 模型，
只在选择不同页时导航；配对与审阅通过是不同状态。两端图标和授权文件统一位于 `resources/lucide/`，由 CMake 嵌入 `:/icons/`。
全屏图校层在 `Overlay.overlay` 上，四边显式读取父项的 `SafeArea.margins`，
断点与画布布局使用扣除系统栏、挖孔后的空间。居中滚动弹窗同样须避让安全区，不能写死状态栏高度。
原图与成图只切显隐，临时对照失焦或取消即结束。模态层不能单靠遮挡隔离被动手势：
图校显示时停用后台编辑器和侧滑抽屉，隐藏或禁用的画布不接收点击、拖动、捏合或滚轮。
`ImageReviewSession` 管理两侧请求代次、当前配对与独立撤销；后台只接收值快照，换源和退出取消旧请求。
`ProjectTransferService::reviewProject` 校验工作区路径、预算与历史引用，不接管活动文档。仅 A 可显示标签。
收包或系统选取走 `offerReceived`，在 `IncomingFileDialog` 明确选择工程、图包或取消，不按到达顺序猜 A/B。
`MobileWorkspaceController` 串行调度，`ReviewPackStore` 通过 `ReviewArchive` 受限解包，原子发布图片和提供匹配标签的工程 TXT，
按压缩包 SHA-256 去重，发布到 `review-images/`。删除必须以已认可的包 ID 定位，禁止删除在用图包。
取消只释放私有 inbox 副本，图包导入不打开工程或改变 A/B。图源选择由 `ReviewSources.qml` 明确触发。
从图包选择 A 时用 `ReviewInventory` 重建只读标签层；多份译稿由 `ImageReviewSession` 管理，QML 不解析 TXT。
选择 B 时不加载标签。普通“翻译工程”导入仍要求至多一个 TXT，不能套用图校的容错规则。
标注手势用 `ProjectCanvas.regionMode`，只向共享 `ReviewFeedback` 提交转正图像归一化点或框，不写工程标签。捏合、翻页、失焦或旋转不得提交半框。编辑与预览共用 `ReviewIssues.qml` 底部面板。分享由 `MobileWorkspaceController` 串行发布已预览的 PNG，沿用 ZIP/PDF 的空间预算、只读授权和过期机制，只允许固定图校文件名 `feedback.png`（`image/png`）和 `review.labelqt-qc.json`（`application/json`），不开放工作区图片路径。系统分享并不表示送达。

`ReviewSources.qml` 区分普通换源与载入返稿；`ReviewIntakeSheet.qml` 只呈现共享方案，不自行配页。接续记录走独立系统选择请求，限 24 MiB；接收副本交给 `ReviewRecord::inspect`，不得当工程导入、解析其中的路径或为任意 JSON 注册系统打开入口。仅在原会话仍等待时交付。分享记录只发布序列化副本，原始草稿、恢复副本和书签不授权。

问题分类显示顺序由双端共用的 `ReviewFeedback` 提供，持久化编号由 `ReviewRecord` 显式映射，不可用列表下标替代。编号 4、5 仍为“其他”“缺成图”，6 为“字体不合适”。

`image-review/` 下的配页与问题记录与 `last-view.json` 不属于工作区、清理缓存或分享白名单。关闭图校及应用退到后台时保存最近一次视图。恢复只通过重新枚举的工作区 ID 和图包键取源，不信任记录里的路径；先清空图源才能删除在用图包。

优先复用已有服务，确有跨前端规则才抽取共享层；不创建隐藏 Widgets 来复用 UI 控制器，
不把所有移动逻辑塞入 `Main.qml` 或单个控制器。
脚本协议、范围规划、脚本任务服务、Python runner 和 QtKeychain 仅在桌面目标构建。
Android 复用共享身份、版本、`LabelEditController` 和原生 `ProjectEditDelta`，不提供外部脚本入口。

## 编辑、异步与生命周期

1. 活动 `ProjectController`、模型与 `UndoStack` 只在所属线程访问。标签/分组编辑走
   `LabelEditController`，校对修改走 `ReviewRoundEditService`，保存走共享工程事务。
2. 后台任务只取得所属线程捕获的值快照。异步 diff 返回时校验文档会话与校对版本；
   切换工程、撤销或新轮次后，旧结果不能覆盖当前视图。不能把行号当作长期身份。
3. 编辑草稿和 IME 预编辑不是已保存正文。切页、切标签、撤销、切工程、分享等入口须遵循
   同一提交流程；提交失败保留草稿并阻止后续破坏性动作。不要为每个按钮另写一次提交逻辑。
4. QML 拖动只更新视觉预览，结束时提交一次命令。模型重建、页面切换、第二指加入、失焦等
   取消路径不得提交半次移动；双指结束后须全部抬指才能开始新手势。
5. 对象销毁前解除内部回调；定时器、worker 和 JNI 的迟到结果不能使用已销毁的前端。
   JNI 回调先排入 Qt 所属线程，不能在 Java 回调线程直接改工程。
6. 工作区导入、导出与维护按服务协调串行执行。导出中的图源必须保持稳定；未来增加
   页面改名、补图或删除时，须扩展资源协调，不能仅禁用某个按钮来保证安全。

当前文本空闲提交定时器为 750 ms，编辑后自动保存定时器为 1,000 ms；这不是持久化时限保证。
后台切换只是尽力保存，不承诺对强杀、掉电或未结束 IME 输入的恢复。
不能把“草稿提交”“本地保存”“ZIP 生成”“交给外部应用”合并为一个成功状态。

移动搜索复用 `ProjectTextSearchService`，180 ms 防抖、串行后台值快照计算，以会话/单调版本和请求代次
拒绝旧结果；修改正文、撤销、切工程后不可使用旧偏移导航。移动查询最多返回 1,000 处并显式提示，
共享 API 默认不限量，不能让桌面的替换操作静默遗漏结果。导航先提交草稿、复核版本，再按页面/标签 UUID 定位。
结果摘要对原文做 HTML 转义，匹配范围只用于呈现与编辑器选区。
页范围控件的程序性变化也必须同步查询（例如切换到页数更少的工程）；等价的规范化查询不重复失效。

工作区校对标记从 TXT 的 `ReviewRoundService` 派生，不写入 workspace.json；后台扫描携带磁盘状态，
返回时活动工程用当前内存状态覆盖旧快照。改显示名保留派生字段；状态缓存只按会话和注释内容失效，
不在每次选择/输入时重新解析整份校对元数据。

## 模型与触控界面

- 首页和工程抽屉共用 `WorkspaceBrowser.qml` 与工作区模型。仅首页经 `homeProjects` 代理按标题过滤和排序，不能影响抽屉或图校选源。
- 同一组可见标签只更新实际变化的 model role；选择或文本修改不能无故 reset model、重建手势目标。
  结构/筛选变化才重建，配合 `QAbstractItemModelTester` 与手势取消测试。
- 标签的 UUID、存储索引、显示编号是三个概念。删除保留内部条目用于撤销；两端通过
  `LabelVisibility` 取得未删除且属于可见分组的标签，按可见行从 1 连续编号，不缓存独立编号。
  移动端命令仍按 UUID 定位，不得将 marker 编号当作数组索引；改变编号不能改变批注目标。
  保存由 `LabelPlusDocument` 按全部未删除标签连续编号，不能使用 UI 分组筛选结果。
- 分组样式索引来自完整工程分组顺序，不来自筛选后的列表。未配置分组保持共享的回退规则；
  选中强调外圈，不覆盖组色。新增目标取当前实际可见分组，不能使用撤销后已不存在的分组。
- marker 可见尺寸与触摸热区分开；工具图标使用随包资源，不依赖字体中是否有特殊字符。
  diff 的换行提示同样不依赖手机符号字体，由共享渲染器提供内嵌图标；勿在 QML 单独替换或重算 diff。
  编辑区定位按钮用 `ProjectCanvas.focusSelected()` 居中标记；列表与查找联动用 `revealSelected()` 限制留白。两者不提交 marker 移动命令或重置 zoom。
  跨页图片未就绪时，由画布保留绑定图源和标签 ID 的定位请求，图像与 marker 就绪后执行；
  切页、改选、重置或用户手势使旧请求失效，不由调用方假设 `Qt.callLater` 后图片必定已加载。
  交互不能依赖 hover、右键或键盘修饰键。
- 校验失败需要留在原弹窗的操作复用 `SubmitDialog.qml`，只在提交成功后接受并关闭。
  不使用默认 AcceptRole 先关窗再报错。它继承 `ScrollDialog.qml`：内容可滚动、总高度受可视区限制，
  确认/取消按钮不随长内容滚走。点遮罩或系统返回键只取消最上层弹窗，不能提交草稿或触发底层操作。说明类弹窗与关于页也复用该布局。
  在 `Overlay.overlay` 上分别扣除四边安全区，不把底部键盘高度对称扣到顶部。默认滚动正文在焦点、光标或可用高度变化后显示输入位置；自定义 `contentItem` 时需自行保证输入区可见。
- 分组名称由 `LabelPlusDocument::isValidGroupName` 定义格式约束，共享编辑入口在写入/登记撤销前验证；
  不允许通过新增分组把工程变成不可保存状态。移动弹窗校验失败保留输入。
- 批量位置命令拒绝重复目标，保证每个标签只有一组撤销前后位置；禁止顺序修改同一目标后记录中间值。
- 打开工程的路径与标题必须持有值副本，不能跨保存/加载信号借用工作区模型中的字符串引用。
- 移动应用版本与 Android 包版本共用 CMake 的 `LABELQT_MOBILE_VERSION`；关于页读取应用运行时版本，
  不在 QML 再维护独立版本常量。GitHub 链接只打开固定的官方仓库地址。
- 中文 IME、键盘缩小可视区、横竖屏和窄屏都属于必要状态；主机布局截图不足以证明手机输入体验。
- 文本焦点不等于软键盘可见；Android Back 收起键盘可能不清除焦点。编辑紧凑布局由键盘可见性和
  可用高度决定，添加/移动模式仍必须保留工具切换入口。工具切换复用提交、移交焦点和收键盘流程。
- 新文案使用 `tr()` / `qsTr()` / `qsTranslate()`，更新四语言目录并验证运行时翻译上下文。
  新增可配置行为走 `AppPreferences`，不要另设 QML 常量和偏好默认值两套来源。

## 文件与安全契约

**外部授权与内部路径分开。** `content://` 是能力引用，不是本地路径。平台桥把已授权流有界复制到
私有 inbox，业务服务只接收该本地副本。导入不回写原 ZIP/TXT；分享只给 outgoing 中指定文件的只读授权。
不能为绕过厂商文件选择器问题请求全部文件权限、扫描 QQ 私有目录或扩大 FileProvider 根目录。

**输入必须验证。** 归档条目、图片引用、显示名、MIME 和 Intent 都不可信。保留路径越界、链接、
大小写/规范化冲突、格式和资源上限检查；超限拒绝，不截断标签或静默删除未知元数据。
只在启动边界解析可信的系统私有根目录别名，不通过 canonicalization 放行工作区里的不可信链接。
导入和导出先验证原始引用及链接，再通过 `ProjectFileTransaction::validateImagePaths` 检查事务保留路径。
重定位后的名称也要重新检查。旧工作区保存走共享 `writeProject`；校对快照引用统一由
`ReviewRoundService::imageReferences` 提取，不在 QML、JNI 或移动文档层重复判断。
图片引用必须落在 TXT 所在目录下；桌面和安卓保留校对记录的工程导出都检查当前与校对前后稿引用。

**三种名称不可混为一谈。** 工作区 ID 决定身份，`workspace.json` 中的 `title` 是显示名，
`archiveName` 是默认分享名称。重命名显示名不改图片/TXT 或原始分享名。
导入标题取来源显示名的 `completeBaseName()`，去掉最后一个扩展名（`.tar.gz` 作为整体），保留主体中的点和 Unicode；
例如 `chapter.zip` 得到 `chapter`，`chapter..zip` 得到 `chapter.`。
名称异常需检查原文件名、provider 显示名、清单和 UI，不用全局删点或静默迁移旧标题掩盖问题。
非 ZIP 来源的默认分享名使用标题加 `.zip`，不得生成 `.7z.zip` 等误导性名称。

**格式识别与工程选择分开。** 文件头选择唯一归档 reader，不能把“非 ZIP”直接当作 TXT。
一个 TXT 按既有工程导入，多个 TXT 拒绝；零 TXT 才能按支持的图片构建新工程。
工程发现阶段排除 `__MACOSX` 目录和 `._` 资源文件，但不得绕过此前的路径、链接、碰撞及大小校验。
tar.gz 先用 zlib 流式检查完整 gzip 的 CRC/ISIZE，再交给 libarchive 解析 tar；后者本身不校验 gzip 尾部 CRC，
且可能在 tar 结束时提前停止。该预检增加一次解压计算、不增加解压临时文件，展开预算为文件总预算加
每条目 64 KiB 及全局 1 MiB 的容器开销；允许尾部零填充，拒绝拼接 gzip 数据流及非零尾随内容。
图片头部无效时拒绝整次新建，不静默丢页；排序不能依赖 Android 未编入的 ICU。
图片子目录与稳定身份经既有 materialize/序列化流程发布，不能在 QML 中拼 TXT。

**发布与清理分开。** 导入在暂存目录验证完成后发布；同名分享各自使用唯一输出目录，不覆盖旧快照。
清理只针对服务定义的暂存、接收副本、过期分享及已确认删除目录，不涉及工作区、恢复证据或普通备份。
删除活动工程须先提交/保存、成功移出工作区，再停止会话定时器并清除撤销，随后异步删除。
失败不得让旧定时器重新创建已删除工程。保留策略及配额以 [存储说明](android-build.md#存储与清理) 为准。

本地保存仍将稳定身份与校对信息写入统一 `LabelQtMetadata`，导入也仍保留这些信息。
安卓分享与桌面采用同一保留策略：统一 TXT 压缩注释块内的身份、轮次、批注、审阅状态及
精确文本 metadata 随包保留。不得为 Android 新建编码、依靠正文行号猜测关联或后处理 TXT。
传输服务在独立候选中重定位当前及历史图源，复用已复制图片；仅历史引用的文件进入 `_history/`。
缺失必需图片、无效/未知元数据、路径逃逸或超限均拒绝导出，不静默降级为无校对信息的包。
普通注释、原译稿和批注不自动脱敏。ZIP 可保留当前轮次，但不包含应用偏好、撤销栈和恢复日志。

`ReviewRoundEditService::editNote` 为桌面和移动端共用的批注候选变更入口；其 `commit`
负责版本校验、冻结记录保护和撤销。移动端仅组合命令与展示字段，不能另实现批注规则。
`ReviewNotesPanel` 负责筛选及条目操作，`ReviewNoteDialog` 负责页面/标签选择与正文输入。
所有延迟确认/输入保存打开时的文档会话与 revision token，过期拒绝提交，不能在确认时重取 token。
完成后禁止增删改批注正文，仍允许解决/重新打开、显式关联当前有效标签；失联项保留摘录。
批注及摘录用纯文本展示，变更列表的 HTML 仅由共享 diff 渲染器生成；纯批注项必须显示正文。
`TextDiffService` 的安全门控同样适用于 Android，禁止从移动端直接调用已知有风险的 cleanup API。

图校的 `ReviewReportSheet` 复用 `SubmitDialog`；`ReviewReport` 冻结图校会话、处理筛选和证据预检。整页批注与逐项详图共用桌面端的布局类型与 PDF 渲染器，逐项详图由渲染器按剩余纸面跨图接排；`SessionStateStore` 只记布局，不记附件。
图校与文本校对共用 `MobileWorkspaceController::startPdfExport` 串行队列、取消与分享缓存，但分别使用
`ImageReviewReportService` 和 `ProofreadReportService`。图校不要求打开工程，不读取或保存活动文档。
`ReviewFeedback::recordPreview()` 成功时返回已保存的编号，失败返回 0。返回编辑时释放预览图，保留草稿和已保存编号。
图校 PDF 的重试入口归图源面板，不根据用户输入的文件名推断报告类型。

PDF 报告与工程 ZIP 使用同一快照/任务串行/暂存发布机制；不能把活动工程引用传给后台绘制器。
PDF 只用于阅读分享，不属于可编辑导入类型。FileProvider 只开放 outgoing 指定文件，MIME 按 ZIP/PDF 区分。
渲染、取消、内容一致性和缓存规则见 [校对报告](proofreading-reports.md)。
“分享上次导出”只校验并重新发出当前进程记录的已发布文件，不读取活动工程、不启动新的保存或导出。
分享文件路径/类型/可读性验证属于存储服务；前端负责显式用户命令和状态反馈，不在恢复前台时自动弹出选择器。

## 验证与交付

文档或导航调整至少执行快速检查；代码修改按影响范围运行移动主机测试、桌面回归和 APK 构建：

```bash
python scripts/devtool.py check --mode fast
python scripts/devtool.py module-map android

cmake --preset mobile-host-debug
cmake --build --preset mobile-host-debug --parallel 8
ctest --preset mobile-host-debug

python scripts/devtool.py check --mode all --preset linux-debug
```

APK 的环境变量、`android-arm64-debug` / `android-arm64-relwithdebinfo` 命令与真机帧率基准见 [构建说明](android-build.md)。
修改 QML、资源或 JNI 后需重建 APK，不能只提供旧包。修改文档不必重新打包。

| 修改范围 | 必查回归 |
| --- | --- |
| 刷新率 | 60 Hz 和高刷屏、旋转与换屏、返回前台、系统省电、同包 system/auto 对照；区分系统报告和应用实际呈现 |
| 编辑、选择、分组 | 文本/位置撤销重做、筛选后新增、撤销分组、桌面编辑与自动化 |
| 模型、触控、布局 | 模型测试、选中不重建、重叠选择、双指结束、拖动中切页、窄屏及键盘 |
| 校对与批注 | 开始/结束/替换轮次、页面/标签批注、正文后续修改、迟到 diff、桌面读取 |
| 传输与工作区 | 不合法 ZIP、原子失败、同名独立导入、活动工程删除、分享配额、清理不误删、经典 TXT 编辑后导出再导入 |
| 平台桥与保存 | 冷/热启动导入、URI 失效、空间不足、IME 预编辑、后台/杀进程、QQ 双向交接 |

真机记录须注明 APK/提交、签名、设备/ROM、输入法及 QQ 版本；通过项和未测项分开列出。
现有 vivo/iQOO 人工反馈不是完整验收。发生数据异常时保留诊断材料，不能用“清除应用数据”替代修复。

公开分发前检查实际 APK 的签名、Manifest 权限、每个原生库及 ZIP 的 16 KiB 对齐、依赖许可、
对应源码和重建说明。SDK、Qt 二进制、签名密钥和测试用户工程不得提交；Android 不新增 GPL-only Qt 模块。
正式门槛仍以移植方案和 TODO 为准，不因已有可安装 APK 就自动通过。
