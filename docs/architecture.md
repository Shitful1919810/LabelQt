# 架构说明

LabelQt 是一个独立的 C++/Qt 6 应用，桌面使用 Widgets，Android 技术预览使用 Qt Quick。
它的核心目标是编辑经典 LabelPlus `.txt` 工程；桌面同时支持合并、页面管理、校对与自动化命令审核。
基于新 API 的 OCR 与 AI 翻译提供者尚待实现，不内置旧版脚本。

这份文档记录当前代码的职责边界。新增功能前请先确认它应该放在哪一层，避免把新的状态机、文件格式处理或业务规则继续塞回 `MainWindow`。

## Android 呈现边界

Android 技术预览已引入独立 Qt Quick 前端；完整范围与验收基线见 [Android 移植实施方案](android-port-plan.md)，
构建入口见 [Android 构建](android-build.md)，当前操作见 [使用说明](android-user-guide.md)，
工程约定见 [Android 开发](android-development.md) 及 `AGENTS.md` / `CONTRIBUTING.md`。

采用共用 C++ Core/Services、桌面 Widgets 与移动 Qt Quick 两套呈现。Android 预览编辑导入的本机副本，
以标准 ZIP 导出和系统分享交接，不直接写回外部文档 URI。TXT/HTML 独立导出仍是后续任务。
现有选择、编辑器及图片显示控制器中的无控件规则应按需抽取共享，具体 Widgets/Quick 绑定留在各前端；
不得复制正文编辑、撤销、校对或文件事务逻辑，也不得为关掉移动 Python 而删除共用版本和提交机制。

桌面 HTML/PDF 与移动 PDF 报告共用 `ProofreadReportService` / `ProofreadReportContent`，
QtGui 原生分页渲染独立于两套前端。移动报告适配位于 `ProofreadReportShareService`，
与 ZIP 共用 `WorkspaceStorageService` 的只读分享文件发布事务，详见 [报告设计](proofreading-reports.md)。

- `LabelQtShared` 编译 Core 与平台无关服务；`LabelQtDesktop` 编译 Widgets、Python runner 与 QtKeychain。
  桌面测试链接生产目标，不再各自维护一份服务源文件清单。Android 不链接 Widgets、Python runner 或 QtKeychain。
- `ProjectTransferService` 负责导入/导出编排、元数据所有权验证、图源重定位和暂存发布；
  `TransferArchive` 负责格式识别、白名单解码和 ZIP/RAR 预检，`TransferSupport` 负责共用路径、名称与 IO 校验。
  无 TXT 的原图包复用 `ProjectCreationService` 构建新工程；桌面目录新建也复用该服务，不复制工程初始化规则。
  它们只接受本地文件和工程值快照，不接受 URI、不修改活动工程。`LabelQtArchive` 为移动端和启用归档的桌面端共享 libarchive 适配。
- `MobileDocument` 是活动工程的命令与呈现适配器：稳定 ID 选择、文本提交、自动保存、只读列表模型；
  标签变更委托 `LabelEditController`，持久化委托 `ProjectController`，撤销使用同一个 `UndoStack`。
- `WorkspaceStorageService` 管理本机清单改名、确认删除后的目录移出及可丢弃文件的保留/容量策略；
  原 ZIP 名独立于显示名持久化，清理不能遍历删除工作区或未解决事务。分享路径为 `outgoing/<UUID>/<用户文件名>`。
- `MobileWorkspaceController` 串行协调导入、导出、工作区管理和后台清理；后台只捕获值，不持有活动文档指针。
  删除活动工程先保存，目录移出成功后交给 `MobileDocument` 关闭会话及定时器，避免自动保存重新创建已删除文件。
- `MobileWorkspaceModel` 按工作区 ID 稳定排序并增量更新名称/保存时间，不因状态提示或自动保存重建 QML 条目菜单。
- `WorkspaceBrowser.qml` 由首页与工程抽屉共同使用，只展示列表并发出请求；文件管理仍由服务处理，首次扫描走后台队列。
- `MobileLabelModel` 在可见 ID 序列不变时按实际变化的 role 更新，不因选择或正文编辑重建所有 marker；
  过滤、换页、结构变化才重置。样式索引来自完整工程分组而非筛选结果，使用已有偏好设置颜色/形状。
  分组筛选保留用户意图，但实际可见集合与当前分组取交集，撤销移除的分组不能成为新增标签的目标。
- `SubmitDialog.qml` 复用需校验的提交交互：确认按钮只发出请求，操作成功才由调用方接受并关闭；
  不使用会自动关闭弹窗的默认 AcceptRole 处理文件名校验或提交失败。
- `MobileReviewController` 通过 `ReviewRoundEditService` 提交校对与批注；异步 diff 必须匹配会话与版本才交付。
- `ProjectCanvas.qml` 只负责显示、坐标换算、触控手势与取消，拖动结束才发一次命令，不在 QML 内改工程。
- `AndroidFileBridge` / `LabelQtActivity` 负责 Intent、系统选择器、有界流复制和只读分享授权；JNI 回调排入
  Qt 所属线程。私有 inbox 与 outgoing 分离，FileProvider 不能访问工作区、恢复材料或应用根目录。

## 总体分层

```text
src/core       平台无关的数据模型、文件格式、偏好设置、撤销栈
src/services   工程工作流、会话状态、自动化、图片缓存、密钥等应用服务
src/ui         Qt Widgets 界面、模型/委托、画布、对话框和 UI 控制器
src/mobile     Qt Quick 呈现、移动文档/工作区/校对适配器
src/platform   Android JNI 桥；Java Activity 和 Manifest 位于 android/
scripts        开发工具、官方/用户自动化脚本与 v2 SDK
sdk            v3 Python 命令 SDK、CLI 和离线示例
translations   Qt Linguist 翻译源文件
tests          Qt Test 测试
```

基本规则：

- `src/core` 不依赖 Qt Widgets，也不应该知道窗口、菜单、按钮和表格。
- `src/services` 可以使用 QtCore、文件 IO、`QSettings`、`QProcess` 等能力，但不应该依赖具体控件。
- `src/ui` 负责呈现和交互，可以调用核心层和服务层，但不要直接承担文件格式、工程工作流、撤销命令生成和本机状态存储。
- `MainWindow` 是 UI 编排层，不是业务逻辑仓库。新功能如果需要独立状态、异步流程、数据转换或可复用规则，优先放进服务类或专门的 UI 控制器。

当前 `src/services` 按领域分成：

```text
src/services/automation   自动化脚本发现、运行、Python 解析、密钥和操作应用
src/services/preferences  偏好文件的版本基线、写锁与原子保存
src/services/io           图片异步缓存等输入输出设施
src/services/imagereview  图校双图视口联动、只读标签投影与定位
src/services/label        标签编辑、导航、复制剪切粘贴规划
src/services/project      工程打开保存、合并、页序调整、来源信息、会话状态
src/services/proofread    校对/工程对比、文本 diff、报告导出和修订元数据
```

当前 `src/ui` 按界面区域分成：

```text
src/ui/automation         自动化菜单、参数窗口、日志窗口和快捷键配置
src/ui/canvas             图像预览画布、标记绘制、临时文本框和图片页显示控制
src/ui/imagereview        图校窗口、手动选源与只读画布适配
src/ui/labeltable         右侧标签表格、委托、选择同步和表格列宽辅助
src/ui/preferences        偏好设置窗口和复杂配置子控件
src/ui/project            页面选择、页面顺序调整、工程合并和主界面页控件
src/ui/proofread          校对变更展示窗口
src/ui/search             工程全文查找与替换面板、结果模型
src/ui/widgets            可复用小控件、主题、对话框窗口标志等通用 UI 辅助
```

新增文件时优先落到这些领域子目录。只有确实属于主窗口编排、全局快捷键路由或活动编辑器状态检测的代码，才继续放在 `src/ui` 根目录。

## `src/core`

`src/core` 是工程数据和基础规则层。

- `Label`：单个标签，包含文本、分组、归一化坐标和软删除状态。
- `ProjectIdentityService`：持久化稳定工程/页面/Label/分组 UUID，处理身份校验和复制语义。
- `Project` / `ImageEntry`：当前工程的内存模型。`Project` 持有页面列表、分组、工程路径、注释区等信息；`ImageEntry` 持有图片名、图片路径和该页标签。
- `LabelPlusDocument`：经典 LabelPlus `.txt` 工程格式的解析和保存。格式兼容逻辑应集中在这里，不要在 UI 中拼接工程文本。
- `AtomicFileWriter`：可靠的原子字节写入入口，不负责具体文件格式。工程、HTML 和偏好保存必须校验最终提交成功。
- `AppPreferences`：`preference.json` 的类型化读取、默认值、序列化和诊断警告。`AppPreferencesValues` 是唯一内置默认值来源，随附 JSON 由测试校验一致。偏好缺失、JSON 损坏或类型错误时应回退到内置默认值并返回警告。
- `ApplicationTheme`：内置 Breeze 样式表主题注册。
- `TranslationManager`：发现和加载 `labelqt_*.qm` 翻译资源。
- `UndoStack`：对 Qt `QUndoStack` / `QUndoCommand` 的薄包装，项目内可逆编辑都应通过它进入撤销/重做系统。

新增项目字段时，通常需要同时检查：

- `Label` / `Project`
- `LabelPlusDocument`
- `ProjectTaskService` 的作用域快照与 `AutomationProtocol` 的 v2/v3 JSON 编解码
- 相关 UI 模型和委托
- `tests/LabelTests.cpp`

## `src/services`

`src/services` 放应用服务。它们可以被 UI 调用，但不应该弹窗口或操作控件。

- `ProjectController`：持有当前打开的 `Project`，负责打开、保存、新建工程、未保存修改状态和自动备份写入。
- `FileRevision`：流式内容摘要；`ProjectController` 在加载、保存、覆盖确认和改名提交之间维护磁盘版本。
- `ProjectFileTransaction`：工程写锁、未完成重命名检查、最终磁盘版本复核、原子提交与上一磁盘版本保护。
  新建、保存、另存、合并和改名提交共用 `writeProject`，不得让当前或校对历史图片占用 TXT、锁或上一版本路径。
  在持锁后、改名创建自身日志前检查目录；仅恢复服务可以在已有日志时进入恢复事务。
- `DocumentSessionGuard`：标签、排序、校对命令回放前验证控制器生命周期、所属线程和文档会话。
  持久化 UUID 不是会话标识。重载同一 TXT 也要换会话；另存为保留会话并重定位历史引用。
  图片事务另由 `RenameDirectoryLocks` 协调所有涉及目录，避免不同 TXT 共享图源时交错改名；
  锁顺序和恢复门禁见 [持久化安全](persistence-safety.md)。
  改名及恢复工作流须在文件移动、工程写入和失败回滚全程持锁；格式层仍只负责序列化。
- `ProjectLocationService`：另存、备份、恢复以及旧撤销快照的来源路径重定位。窗口不能自行拼接相对引用。
- `ProjectRecoveryService`：版本化备份索引、保留策略、恢复副本与文件事务回放。`ProjectRecoveryController/Dialog` 只编排入口、确认和只读预览。
- `PageManagementDraft`：独立工程快照上的页面顺序与 pending 计划；移除页同步剪裁 pending。表格只派生候选效果，局部撤销不改真实工程。
- `ProjectTextSearchService`：范围与分组搜索、原文区间、工程指纹及批量替换规划。`ProjectSearchPanel` 不直接改标签，统一调用 `LabelEditController::replaceTexts`。
- `ReviewSessionService`：审阅状态、兼容旧批注、人工配对、变更指纹与版本化持久化。`ProofreadReviewPanel` 管局部状态 / 配对编辑与撤销，修改前使用与持久化相同的预算校验；不再提供批注编辑。人工对应约束交给 `ProjectComparisonService` 重新计算。`ReviewStatusDelegate` 只负责彩色图标和状态文字，不让 renderer 修改业务状态。
- `PreferenceStore`：设置文件基线、协作写锁、外改检测和原子提交，独立于工程恢复事务。窗口只管理草稿、显示错误和发出生效通知。
- `BoundedJsonIo`：恢复、重命名、审阅及偏好记录共用的有界 JSON 读写和结构校验。各服务负责语义、上限和事务，不在 UI 直接解析持久化记录。
- `FileRenameTransaction`：文件系统两阶段移动与两阶段回滚，保留无法恢复的文件及恢复映射；不操作工程模型或撤销栈。
- `ProjectWorkflowController`：承接合并工程、保存合并结果、页面顺序调整与对应撤销命令的项目级工作流。`MainWindow` 只负责弹出对话框和刷新 UI。
- `ProjectMergeService`：读取多个 LabelPlus 工程，按页生成合并计划，生成最终合并工程，并写入合并来源元数据。
- `ProjectPageOrderService`：校验并应用页面重排，负责在重排后保持来源元数据仍绑定到图片名。
- `ProjectImageRenameService`：按当前页序生成图片条目更新计划，校验 `{index}` / `{index:03}` / `{stem}` 格式串。对于已有图片，它执行文件系统两阶段重命名；对于缺失图片，它复用同一套计划把页面引用改为匹配到的已有图片，并采用该图片的实际扩展名。成功后负责迁移合并来源和校对基线元数据。它不注册普通撤销命令，因为该操作可能真实改动磁盘文件。
- `ProjectImageValidator`：扫描工程中缺失的图片文件，返回数据型诊断，由 UI 非阻塞展示。
- `PageSourceInfoService`：解析和重写统一项目元数据里的合并来源 section。UI 不能自己解析 comment 行。
- `ProjectComparisonService`：把校对基线或另一个工程与当前工程比较为结构化差异。UI 只展示结果，不直接实现
  页面匹配、label 匹配或 diff 规则。外部工程对比先生成 `ProjectComparisonPlan`，优先按规范化文件名匹配页面，再尝试轻量图片指纹匹配，必要时可按页序匹配。图片指纹读取和缓存也属于这个服务，不应散落到 UI。
- `LabelSequenceDiffService`：负责单页内的新旧 label 序列对齐。它不读取工程文件，也不生成 UI 文案。
- `TextDiffService` / `TextDiffHtmlRenderer`：前者使用 `diff-match-patch` 生成单个 label 文本差异，后者把差异渲染成 HTML。
- `ProofreadReportService`：生成校对 HTML 报告并保存到文件。文件选择和成功/失败提示仍属于 UI。
- `SessionStateStore`：通过 `QSettings` 保存本机布局、最近工程、每个工程的页码/缩放/视图中心/选中标签等会话状态。
- `LabelEditController`：新增、删除、移动、改文本、改类别、批量切换、重排标签和分组编辑，并注册撤销/重做。
- `LabelNavigator`：在当前分组筛选下查找上一条/下一条可见标签，跨页导航逻辑放这里而不是写在 UI 事件处理里。
- `ImagePageCache`：异步加载图片、维护 LRU 缓存、预加载相邻页。UI 只请求“显示当前页”，不直接管理加载线程和缓存命中。
  完成通知允许接收方清空或销毁缓存；每次通知后校验存活性与代数，不能继续向旧请求广播。
  GUI 线程拥有 `QFutureWatcher`；工作线程只捕获 loader 和路径等值，不接触 QObject。
  加载前后、结果交付和缓存命中均验证文件内容摘要；变化时最多重试一次。清空缓存递增代次，旧任务不能回填新请求。
- `AutomationService` / `AutomationRunner`：脚本发现与密钥，以及进程、日志、取消和临时文件生命周期；不接收活动 Project。
- `AutomationManifestParser`：解析参数、密钥和非敏感环境声明；任务协议不混入表单解析。
- `AutomationPythonResolver`：根据偏好设置、内置候选和系统命令解析 Python 解释器，生成“Python 不可用”的用户提示。
- `ProjectRevisionTracker`：运行会话、单调字段版本与删除墓碑，随原生编辑和撤销发布检查点。
- `ProjectTaskService`：作用域快照、宿主依赖与权限、取消和单次提交；工作线程不能直接访问活动工程。
- `AutomationScopePlanner` 规划任务范围；`AutomationProtocol` 负责快照编码和按版本严格解码。直接使用稳定 ID，不保留 v1 适配。
- `AutomationCommand` 负责 v3 清单、输入与 SDK 启动，`AutomationReview` 负责整批预检和按稳定 ID 定位。
- 自动化、全文替换与手动增删分组共用 `LabelEditController::commitPlan()`。纯标签批次由 `commitChanges()` 转交；
  `ProjectEditDelta` 负责预演、按 ID 发布可逆字段和顺序增量。详见
  [自动化基础契约](automation-foundation.md)。
- `SecretStore`：QtKeychain 封装。自动化脚本的 API key 等敏感信息只能通过这里进入系统密钥环。

## `src/ui`

`src/ui` 是 Qt Widgets 层。UI 类可以有交互状态，但应尽量把可复用规则拆到小控制器。

主要类：

- `MainWindow`：菜单、主布局、信号连接、状态栏提示和控制器编排。它可以调用服务，但不应该新增文件格式、脚本解析、标签编辑规则或图片加载状态机。
- `ImageCanvas`：左侧图像预览、标签标记绘制、悬停气泡、选区模式、缩放/拖动视图，以及点击/拖动标签标记时发出的用户意图信号。它不直接修改 `Project`。悬停气泡使用鼠标透明的顶层 tooltip 窗口显示，允许跨过画布边界但不能拦截右侧标签表格或滚动条的鼠标事件。手动缩放后窗口尺寸变化时，应以当前视口中心对应的 scene 点作为锚点，resize 后把它恢复到新的视口中心，避免布局变化造成视觉焦点跳动。
- `WorkspaceShell`：无工程时显示首页，有工程时显示桌面命令栏和原有分割器。脚本按钮和自动化菜单共用命令，分别持有弹窗；查找面板与工具栏通过同一个可勾选 QAction 同步。复用最近工程打开流程；失效记录仅在用户明确移出或成功重新定位后清理；编辑与校对入口只切换展示，不创建、完成或修改轮次。
- `WorkspaceTools`：桌面共用的主题图标、按钮、分隔线和省略标题；不接触工程状态。
- `CanvasBottomBar`：提供画布上方的模式和分组控件，以及底部的翻页、文件名与缩放控件。每个值只有一个控件，宽度由布局和最小内容尺寸推导。
- `PageThumbnailView` 与表格共用 `PageOrderListModel` 和选择模型。视图只负责将指针位置换算成插入行；模型校验拖动所属的页序版本，统一处理联动选区、移动与移除。缩略图按可见需求串行解码，复用受限预览加载器；排序、待应用目标及撤销仍只有一份草稿。
- `CanvasLabelItems`：标签标记与气泡等 `QGraphicsItem` 绘制细节。
- `CanvasLabelTextEditController` / `CanvasLabelTextEditor`：双击标签标记后出现的临时文本编辑框生命周期。
- `ImagePageViewController`：当前页图片显示协调。缓存命中、异步加载 request id、过期结果丢弃、相邻页预加载和延迟恢复视图都属于它。
- `ProjectViewController`：页码下拉框、来源显示、翻页控件刷新。
- `LabelSelectionController`：右侧表格、左侧标签标记和当前标签之间的选择同步。`Ctrl` 多选、`Shift` 连续选择，以及“用户点表格”“程序同步选择”“修订模式下悬停标记”等选择来源语义应集中在这里。新增选择路径时，应通过 `selectSingle()`、`selectIndexes()` 或 `clearSelection()` 传入正确来源，不要在 `MainWindow` 里手写表格/画布双向同步状态。
- `EditorStateController`：检测、提交和恢复当前活动文本编辑器。快捷键切换标签时保持编辑状态的逻辑放这里。
  表格提交同步修改工程，避免立即切页/保存时错写或漏写；可能重建视图的刷新延后，按会话/页/标签身份复核。
  延迟刷新不得重新夺回选择、覆盖新编辑器草稿；编辑器是否存在由该控制器判断，不在 MainWindow 重复探测。
- `MainWindowShortcutController`：显式注册标签工作区后处理标签 / 翻页快捷键，只匹配按键并调用回调，不直接改工程数据；查找与其他表单保持原生键盘行为。翻页不再另设窗口级 QAction 重复截获。
- `AutomationController`：自动化菜单构建、脚本发现、脚本运行、日志窗口、取消运行和结果派发。不要再把自动化菜单和进程生命周期散落回 `MainWindow`。
- `AutomationScopeWidget` 选择范围并展示权限；`AutomationReviewPanel` 呈现诊断、文本差异和勾选项。两者不直接修改工程。
- `ProofreadingController`：校对轮次与批注的交互编排、外部工程选择与异步比较、结果对话框启动和状态更新。`MainWindow` 只提供当前工程、偏好、选择跳转等回调，持久化提交委托 `ReviewRoundEditService`。
- `ProofreadChangeTableModel` / `ProofreadChangeFilterModel`：校对变更表唯一的数据与筛选/排序入口。对话框不得另存一份“过滤后行号”或用 `QTableWidgetItem` 复制业务状态。

跨目录工程比较使用图片指纹补充页面匹配。指纹缓存是进程内、线程安全且有容量上限的 LRU 缓存；
新增类似缓存时必须同时定义失效 key 和容量策略，不能使用无界静态 `QHash`。
- `AutomationShortcutController`：自动化脚本快捷键匹配和失效脚本处理。
- `AutomationRunDialog` / `AutomationParameterDialog`：自动化日志与运行前参数输入。日志呈现独立限制为 262,144 个 UTF-16 单元、5,000 个块，每行至多 4,096 个单元；只在用户位于末尾时跟随滚动。
- `LabelTableModel` / `CurrentPageLabelContext`：右侧表格通过只读 provider 获取当前页标签，维护可见行映射，
  发出编辑/重排请求，但不直接修改标签。不缓存 `ImageEntry` 内部容器地址；工程快照的写时复制不会留下悬空绑定。
  provider 的宿主必须比模型活得久，宿主析构和工程切换时清空绑定。数据结构变化仍须按模型协议刷新可见行。
- `LabelVisibility`：两端标签列表、桌面画布和导航共用的可见性及源索引投影规则。
  显示编号等于可见行号加一，不能与保留删除条目的存储索引或稳定 UUID 混用。
  UI 筛选不参与持久化；TXT 正文独立按全部未删除标签连续编号。
- `LabelEditDelegates`：表格文本列和类别列的原地编辑控件。
- `PageThumbnailView`：页序缩略图和修复候选共用的有界预览；页序网格、列表共用选择模型。`PageRepairPanel` 按原页索引维护未提交的选图，加入待处理时通过同一 `PageManagementDraft` 校验；页序预览只读取已排队的引用，输入预览不改变图源。
- `PageOrderDialog` / `PageOrderListModel`：页面管理界面与对应模型，负责页面排序、移除页面，以及展示按当前顺序生成的图片文件重命名或缺失页引用修复预览；真正的文件系统重命名和项目引用更新仍交给 `ProjectImageRenameService`。
- `ProjectMergeDialog`：合并工程来源选择及当前冲突导航。每个冲突必须显式确认来源，切换 A/B 预览不算确认。仅使用两个 `MergeCandidatePreview`，后者复用 `ImagePageViewController` 和有界图片缓存，候选切换合并为最新请求，每个预览最多一个解码任务；不为隐藏冲突创建画布或解码图片。保留每页的来源选择和视口状态。

合并预览通过 `ImagePageCache::previewLoader` 选择受限解码策略，输出不超过 1600×1600，源图最多 33,554,432 像素；
源尺寸未知或超限只拒绝预览，不删除候选或禁止选择来源。主界面仍使用默认全分辨率加载，两种策略共用解码和文件版本验证，UI 不自行读取 / 解码图片。
- `GroupFilterComboBox`：右上角分组多选筛选。
- `PreferenceDialog`：偏好设置窗口，负责左侧分类导航、右侧页面栈和偏好 JSON 读写协调。复杂子页的表格逻辑应放到 `GroupStyleEditorWidget`、`AutomationShortcutEditorWidget` 或 `PreferenceDialogWidgets`。
- `ThemeManager`：加载和应用内置 Breeze 样式表。
- `ViewportFittedTableColumns`：让表格列宽跟随 viewport，并避免水平滚动条和末列拖动抖动。
- `DialogWindowUtils`：跨平台统一处理可最大化对话框的窗口标志。

## `MainWindow` 的职责上限

`MainWindow` 可以做：

- 创建 UI 控件和菜单。
- 连接控件、控制器和服务。
- 收集 UI 上下文并调用服务。
- 根据服务或控制器返回的结果刷新控件。
- 显示状态栏提示、消息框和文件选择对话框。

`MainWindow` 不应该做：

- 手写 LabelPlus 文本格式解析/序列化。
- 手写自动化 `script.json`、输入 JSON 或输出 JSON 解析。
- 持有图片异步加载 request 状态。
- 直接实现标签编辑规则和撤销命令。
- 直接操作 `QSettings` key。
- 解析合并来源注释块。
- 新增第二套快捷键解析。
- 在多个函数里重复维护表格/画布选择同步。

如果新功能需要新增一批 `m_` 成员变量，先判断它是否应该成为一个控制器或服务类。

## UI 刷新规则

不要把“重新加载图片”当成通用刷新手段。`ImageCanvas::setImage()` 会重建场景，可能改变视图位置和瞬时选择状态，只应在真实换页、打开工程或恢复会话时使用。

当前页标签改动时：

- 调用标签、表格和画布的局部刷新辅助函数。
- 不要因为文本、类别、标签标记样式或分组筛选变化而重载图片。
- 撤销/重做如果仍在当前页，应保持缩放和视图中心。

由于图片通过 `ImagePageCache` 异步加载，恢复缩放和视图中心必须等目标 pixmap 安装进 `ImageCanvas` 后再做。需要恢复视图时，使用 `ImagePageViewController::restoreViewAfterCurrentImageDisplayed()`。
新的图片显示请求使旧恢复请求失效；工程视图解绑时同时清空显示控制器，不能让上一工程的缩放/中心应用到新工程。

`ImageCanvas::setImageLoading()` 表示真实换页，会清理当前页瞬时状态。`ImageCanvas::setImage()` 完成同一页加载后应保留已经恢复的选中标签标记，避免异步完成回调清掉会话恢复结果。

## 标签选择与视图聚焦

标签选择存在多个来源：用户在右侧表格点击、用户在左侧标记点击或拖动、修订模式下鼠标悬停标记、撤销/重做、删除和快捷键导航等。只有真正的右侧表格用户选择，才应该触发“修订模式下右侧表格选择后左侧画面聚焦到对应标记”的行为。其他来源只是同步选中状态，不应顺手改变图像视图中心或缩放。

因此选择来源统一由 `LabelSelectionController::SelectionOrigin` 表示。`MainWindow` 可以根据控制器报告的来源决定是否执行视图聚焦，但不应该自己维护额外的“正在程序选择”布尔状态。以后新增会改变选中标签的功能时，先判断它属于表格用户选择、程序同步选择还是画布悬停选择，再通过 `LabelSelectionController` 入口完成同步。

## 撤销/重做

所有可逆项目编辑都必须通过 `UndoStack`。当前已覆盖：

- 新增、删除、移动标签。
- 修改标签文本、类别和坐标。
- 批量删除、批量切换类别。
- 标签排序。
- 新增/删除分组。
- 页面顺序调整。
- 自动化脚本产生的新增、改文本、改类别、改坐标、删除标签操作。

按页序重命名图片文件、或为缺失图片页指定已有图片来源，都属于项目文件和文件系统边界上的批处理操作，不进入普通撤销栈。UI 必须在执行前提示用户该操作可能修改磁盘文件并在成功后清空当前撤销历史；实际重命名、引用更新和元数据迁移应通过 `ProjectImageRenameService` 完成，不要在 UI 中直接调用 `QFile::rename()` 或手写 `ImageEntry` 路径修复逻辑。

新增编辑操作时，要求：

- 同一变更内实现撤销和重做。
- 未保存修改状态和 UI 刷新与普通编辑保持一致。
- 标签和分组编辑优先走 `LabelEditController`。
- 自动化脚本只返回提案，由 C++ 整批预检、用户勾选后再复核并应用，不允许脚本直接改 `.txt` 工程文件。

## 自动化脚本边界

自动化采用外部 Python 进程及 [v3 命令 SDK](../sdk/README.md)，兼容 v2 批处理。桌面资源只携带 SDK 运行代码，不嵌入解释器。
协议、字段范围和运行时并发规则以 [自动化基础契约](automation-foundation.md) 为准，避免在此重复维护 API 示例。
桌面扩展的后续演进见 [分阶段实施方案](automation-v3-plan.md)，未交付的接口不作为当前契约。

脚本只读取受范围约束的快照，结果由 `ProjectTaskService` 校验依赖并交给统一编辑入口提交。
禁止工作线程直接修改活动工程；密钥走 QtKeychain，不写进快照、输出或日志。
Windows/Linux 桌面目标编译脚本协议、任务服务与 Python 入口；移动端只复用身份、版本和原生编辑事务。
v3 捕获快照后开放编辑与保存；v2 仍保护编辑。服务层按实际字段依赖拒绝过期结果，不把读取权限等同于写权限。
校对轮次/批注更新发布 Metadata 版本，仅依赖此资源的任务因此失效；无依赖的合法正文任务仍可提交。

菜单触发栈中不销毁或重建 action 树。运行状态只原位更新 enabled/visible，重新发现脚本延后执行。

## 项目元数据

LabelQt 会把自身需要随工程流转的内部元数据写入 LabelPlus comment 区。所有这类数据必须通过
`ProjectMetadataService` 进入统一的 `LabelQtMetadata` 块，不再新增独立的 `LabelQt...` comment 块。

```text
# LabelQtMetadata v1
# compression=qCompress
# encoding=base64
# payload=...
# EndLabelQtMetadata
```

压缩前的 JSON object 当前包含这些 section：

- `mergeSources`：合并工程后每段页面来源，由 `PageSourceInfoService` 读写。
- `review`：旧版校对基线，由 `ReviewMetadataService` 读取并可迁入新轮次。
- `proofreading`：当前轮次的原译稿、完成稿、独立批注和审阅状态，由 `ReviewRoundService` 管理。
- `identities`：工程、页面、Label、分组 UUID 及页面 Label 身份代次，由 `ProjectIdentityService` 管理。
- `labelText`：经典文本格式中结尾空行、CR/LF 等歧义的原文保真信息，由 `LabelPlusDocument` 按正文校验值恢复。
  先校验原文与记录自身的摘要，再决定是否与当前正文匹配。格式损坏拒读，正文被外部正常修改则以正文为准。
  坐标必须有效，分组号必须在组表范围内；空组表先补齐默认两组再解析标签。

这个块只是 `qCompress` 压缩和 base64 编码，不是加密。不要在其中保存 API key、访问令牌或其他秘密。
新增工程内 metadata 时，应给统一 JSON object 增加新 section，并让对应服务只读写自己的 section。这样可以
最大化压缩效率，也能避免 comment 区散落多个相互重写的私有块。

## 校对元数据

当前校对采用一轮原译稿/完成稿快照和独立批注，不记录每次按键，不引入逐条接受/拒绝修订。
`ReviewRoundService` 管理 `proofreading` v1、旧基线读取及展示结果组合；
`ReviewRoundEditService` 负责主线程、版本检查和只更新所属 section 的普通撤销。
快照不包含嵌套轮次，批注按对象 UUID 关联，审阅状态按差异版本关联。

`ProjectComparisonService` 在同一身份谱系内优先匹配页面 UUID；Label 身份代次相同则由
`LabelSequenceDiffService::diffByIdentity` 精确配对。外部改写使身份失效时保留原启发式回退并提示，
不能把旧批注按行号自动挂回。单个 Label 的文本差异继续由 `TextDiffService` 统一产生。

`ProofreadingController` 只编排菜单、确认与输入，不承担正文编辑或文件写入；
`ProofreadNotesWidget` 不缓存活动工程，只缓存批注展示行。`ProofreadChangesDialog` 与
`ProofreadReportService` 共用差异及批注结果。完成轮次固定文本结果，页面改名后预览可按身份读取当前图片；
另存/恢复的快照路径重定位由 `ProjectLocationService` 负责，不改写历史页名。

外部对比将完整 `ProjectComparisonPlan` 传入结果窗口，UI 不从差异行反推匹配策略或重建基线标签。
轮次和外部比较共用受异常隔离、可中止的后台入口，工作线程只使用快照。人工配对复用身份匹配与顺序判定。

`ProjectController::adoptProject` 统一安装打开、重载和恢复的文档并更新 `documentSession`，
隔离旧撤销及校对缓存，允许同一文档另存后继续普通撤销；
自动化的任务会话仍在另存后失效，二者生命周期不可混用。
详细操作、兼容边界及交互测试见 [校对轮次](proofreading-rounds.md)，算法见
[校对差异](proofreading-diff.md)。

## 图校

[图校](image-proofreading-plan.md)的 G3 工作区只读对照两套图源，与文本校对轮次和工程比较独立。
共享 `ImageReviewPair` 持有两侧 `ReviewViewport`、A 页标签值快照和独立筛选。中心为转正后图像的归一化坐标，
缩放为相对适宽的倍率。联动传连续坐标，不读回另一栏的整数滚动条；不同宽高比不应默认视为已对齐。
编号和筛选使用 `LabelVisibility`，不将可见行号当作标签身份。图校不持有活动页面、编辑器选择或工程撤销栈。

图校两侧异步解码，后到的图片在联动时跟随已显示一侧的视口。两侧就绪前若已发生视口调整，旧书签不得覆盖新位置。桌面单图按住对照时，两侧共用一次平移手势，以全局指针增量驱动当前可见画布；问题框选则只属于起手的画布，隐藏或失焦中断时取消。

- `ReviewSource` 从工程值快照、文件集、目录或受限解包结果生成带相对名和摘要的清单。`core/imagereview/ReviewMapping` 只负责一对一匹配与纠偏，先列 A 再追加未使用的 B。
- `ReviewInventory` 按实际图片自然排序，跳过 `_history` 和 Finder 资源；通过 `LabelPlusDocument::readFromBytes` 解析候选 TXT。只按 TXT 相对路径在已扫描清单中唯一查找，不按文件主名猜、不打开 TXT 提供的图片路径。每个有效译稿是独立标签层，切换时不换图、不改变配页记录。只有 A 持有标签。
- `ReviewArchive` 复用 `TransferArchive` 路径和展开预算。桌面仅保留临时图片，`ReviewPage` 与异步预览共持临时目录；Android 额外保存提供标签的 TXT。图校不把归档导入主工程，也不会写回归档。
- `ImageReviewSession` 管理取消标记、页序、当前行与独立 `UndoStack`；配页持久化失败不前进。`ReviewRecord` 只在本机已绑定清单中解析 ID，校验完整覆盖、重复项和版本。保存使用记录锁、原始字节摘要与原子写入，另存不覆盖。
- `ReviewState` 保存配页、问题及通过关系，问题锚定冻结清单中的 B 条目（缺成图锚定 A），不锚定行号。改配只撤销受影响配对的通过状态。所有编辑经 `ImageReviewSession::commit` 先持久化再发布；撤销/重做遇到冲突恢复原历史位置。含待复查页或旧稿证据时写 v3，否则写 v2，兼读 v1 配页。
- `ReviewRevision` 先按摘要与相对名重绑两套已授权清单，或把可唯一匹配的补图覆盖在原 B 槽位。问题保留编号；缺失的目标转为待关联，不随缺页行号漂移。通过状态只沿用到内容未变的原配对。
- `ReviewIntake` 统一处理桌面与移动端的预览、取消、接续和恢复。预览绑定目标版本，确认前核对离开和将被覆盖的草稿，并将已有记录另存到 `image-review/history/`。目标保存成功后才替换会话并清空旧图源的撤销历史；冲突不覆盖。副本不含图片，需显式删除。
- 局部补图不改写底包。书签只在本机保存 B 底图和按顺序叠加的来源（最多 32 层），续看时重新读取。可交换记录只保存最终清单，不携带这些路径。
- `ReviewFeedback` 统一维护两端的临时选区、编辑、定位、预览与重试。后台 `FeedbackImage` 核对同一份字节的摘要后按转正坐标裁切、绘制新 PNG，不截图；切页、取消或换源丢弃迟到结果。预览本身不落盘。
- `ReviewBookmark` 在 `image-review/last-view.json` 原子覆盖最近一次阅读位置，独立于可交换的配页记录。桌面只记录原始文件、目录、归档或工程路径，移动端只记工作区和图包键。恢复时由平台解析为只读加载任务，活动工程优先使用值快照。两侧任务一起发布，重新配页后按页名定位；解码完成后仅对摘要一致的图片还原视口。导航、手动换源和关闭取消迟到的恢复，不修改正在编辑的工程。
- 会话的 `ReviewPageList` 为两端提供同一份只读页名、配页说明、配对和可读状态。只在配页清单变化时重建，翻页只改选中行。桌面 `ReviewPageSidebar` 和移动 `ReviewPageList.qml` 不从翻译文本推断状态，配页不产生审阅结论。
- 桌面 `MainWindow` 只负责单实例入口和显式取工程快照。`ImageReviewWindow` 每侧至多一个后台解码和一个待替换路径，
  使用 `ImagePageCache::previewLoader` 在后台校验与解码。`ReviewCanvas` 复用只读 `ImageCanvas` 的手势和标记，
  用共享视口投影替代编辑器的延迟视口恢复。打开新图先清旧图和命中区，后到的旧请求不能覆盖新选择。
- 移动端 `MobileImageReview` 接受工作区或独立图包，`ImageReviewPage.qml` 复用 `ProjectCanvas.qml`；
  选择 B 不调用打开工程、导入、保存或导出。详见 [移动端开发约定](android-development.md)。

- `ReviewReport` 按图校会话的值快照构造筛选结果，保留原始编号和页序。配页、记录或译稿改变时废弃预检任务；译文仅按本次明确选择附入，不写回图校记录。
- `ImageReviewReportService` 后台逐页核验证据，复用 `FeedbackImage` 解码、裁图和绘制选区。`ReportPageView` 只借用当前页的已验证图像，统一生成整页编号和逐项取景。`ReviewReportPdf` 与 `ReviewReportHtml` 分别处理横向分页和响应式分栏，最终复核摘要后默认由 `AtomicFileWriter::streamNew` 创建新文件。桌面 PDF/HTML 在确认覆盖普通文件后走 `streamReplace`，后台核对确认时的路径、大小、修改时间及渲染前后的内容摘要，再由 `QSaveFile` 原子提交。移动端另经分享缓存事务发布。

## 偏好设置

运行时 UI 配置通过 `AppPreferences` 和 `preference.json` 管理。不要在 UI 类里直接解析 JSON。

当前主要偏好：

- `appearance.style`：Qt 控件风格。空值表示系统默认，候选值来自 `QStyleFactory::keys()`。
- `appearance.theme`：内置 Breeze QSS 主题。空值表示不使用应用样式表，目前暴露 `breezeDark` 和 `breezeLight`。
- `appearance.language`：界面语言。空值表示跟随系统；语言变更需要重启生效。
- `automation.showRunLog`：是否显示自动化 stdout/stderr 日志窗口。
- `automation.python.command` / `arguments` / `autoInstallRequirements` / `pipIndexUrl`：自动化 Python 解释器和依赖安装设置。
- `automation.shortcuts`：用户给自动化脚本绑定的快捷键。
- `labelMarker`、`groupStyles`：标签标记默认样式和按分组覆盖的样式。
- `labelTable`、`labelTextEditor`、`markerTextBubble`、`canvasLabelTextEditor`：表格、文本框、气泡和临时编辑框的字体、透明度和显示细节。`markerTextBubble.maxLineCharacters` 控制气泡单行软换行阈值；真实换行应保留可见换行标记。
- `input`：主窗口和图校的快捷键、修饰键。`AppPreferences` 按同一张字段表读写键位并区分窗口作用域，偏好页通过成员绑定读写草稿。
- `input.imageReviewHoldShortcut`、`input.imageReviewMarkShortcut`、`input.imageReviewNextPageShortcut`、`input.imageReviewPreviousPageShortcut`：单图临时对照、标问题、下一页和上一页，默认 `Space`、`M`、`PgDown`、`PgUp`。`input.imageReviewSaveIssueShortcut` 和 `input.imageReviewNextCategoryShortcut` 默认 `Ctrl+Return`、`Tab`。各接受一个按键组合，空串禁用，非法或多段序列回退默认值。图校内不允许重复，读到冲突配置时保留前者、禁用后者并提示。与主窗口查找、自动化快捷键分开处理。
- `ImageReviewWindow` 负责图校窗口内的快捷键分发，弹出菜单优先。问题编辑区内由 `ReviewIssuePanel` 处理保存和循环切换类型，其他图校快捷键避开文本输入；`ReviewComparisonBar` 处理临时对照的按下、释放和取消。`ReviewCanvas` 将方向键和鼠标拖动产生的滚动量交给同一视口；`ImageReviewPair` 为双端提供视口联动、常显面和按住反转状态。
- `backupPath`、`backupIntervalSeconds`：自动备份配置。
- `backupMaximumCount`：每工程自动备份保留上限，0 为全部保留；只清理经核实的自动记录。
- `input.findProjectShortcut`、`nextSearchMatchShortcut`、`previousSearchMatchShortcut`：查找导航键位；冲突检查统一由 AppPreferences 提供，避免 UI 和运行时各自定义优先级。

偏好设置窗口使用“应用 / 关闭”：先通过 `PreferenceStore` 保存成功再应用；关闭未应用草稿时确认，失败不关闭。每个主窗口只保留一个偏好窗口，重复打开激活原窗口。高级菜单提供重新载入、JSON 预览和外部编辑；外改冲突拒绝覆盖。左侧搜索匹配分类和设置项文字，右侧仍使用职责分明的子页，不把不同配置堆回单个页面。

新增偏好项时通常要同步：

- `AppPreferences.h/.cpp`
- `preference.json`
- `PreferenceDialog` 或对应子控件
- `README.md`
- 本文档或 `docs/code-walkthrough.md`
- `tests/LabelTests.cpp`
- 如果有新 UI 文本，更新四份 `translations/labelqt_*.ts`

## 会话状态

本机状态使用 `QSettings`，通过 `SessionStateStore` 读写，不写入 `preference.json`。

当前会话状态包括：

- 主窗口几何和 splitter。
- 最近打开工程列表。
- 每个工程上次停留的页。
- 每个工程的缩放、归一化视图中心。
- 当前标签和多选标签。
- 表格列宽、合并后是否自动打开、不同用途文件对话框的上次目录等本机偏好。

文件/目录选择对话框的路径记忆必须按用途区分，例如打开工程、保存工程、合并工程、导出校对报告不能共享同一个 `lastDirectory`，避免一次导出操作改变其他工作流的默认目录。

恢复时必须做边界检查。工程文件被外部改动、页面减少、图片缺失或标签下标失效时，应安全退回到仍然有效的页/选择。

## 合并来源元数据

合并工程会在统一项目元数据的 `mergeSources` section 里写入页面来源信息。

规则：

- 每个 JSON object 描述最终工程图片顺序中的一个连续区间。
- `sourceIndex` 是用户选择合并文件时的一基序号。
- `sourcePath` 相对于合并后工程的保存目录。
- `pageCount` 是区间页数。
- `labelCount` 是该区间非删除标签总数。
- 页面重排后必须按新顺序重写这块信息。

解析和重写都由 `PageSourceInfoService` / `ProjectPageOrderService` 负责。UI 只消费结构化结果，例如在画布上方显示当前页来源。

## 外部工程文件变化

- `ProjectFileMonitor`：文件/目录监听、防抖、后台摘要和解析校验、轮询补查，以及过期结果丢弃。
- `ProjectController::storageChanged`：成功持久化或加载后的通知。只有工程控制器能推进加载/保存基线。
- `LabelPlusDocument::readFromFile`：返回同一次字节读取对应的解析工程和摘要，供加载、监听和备份校验复用。
- `ProjectExternalChangeController`：状态栏入口与提示时机，不读取工程文本、不提交修改。
- `ProjectRecoveryController`：复用主动提示和保存冲突的交互；重载前备份交给 `ProjectRecoveryService`。
- `SessionStateStore`：保存本机页面/Label ID，恢复时优先使用身份，而非外部重排前的行号。

监听不得直接从文件事件槽重载工程；主窗口只连接编辑提交、受版本约束的加载和视图恢复。
自动化运行和模态工作流中延迟询问，具体失败语义见 [持久化安全](persistence-safety.md)。

## 国际化

项目使用 Qt Linguist：

- 所有用户可见 UI 文本使用 `tr()`。
- 更新 UI 文本时同步四份翻译文件：
  - `translations/labelqt_zh_CN.ts`
  - `translations/labelqt_zh_TW.ts`
  - `translations/labelqt_ja_JP.ts`
  - `translations/labelqt_en_US.ts`
- 运行 `python scripts/check_translations.py`。
- 构建时通过 `qt_add_translations()` 将 `.qm` 编进资源路径 `/i18n`。

`TranslationManager` 会从 `:/i18n` 和可执行文件旁的 `i18n` 目录发现语言。当前发行方式主要依赖内置资源，因此二进制旁边没有 `i18n` 目录时仍可切换已编入的语言。

## 测试策略

持久化、重命名事务、正文保真和自动化窗口生命周期的失败语义见 [持久化安全说明](persistence-safety.md)。
重命名后的工程保存必须属于事务提交步骤，成功前不发布候选工程，也不清空撤销历史。

GUI 项目不应只依赖人工点击。当前测试包括 `LabelQtTests`、`ProofreadChangeTableModelTests`、
`PersistenceSafetyTests`、`ProductWorkflowTests`、`AutomationTaskTests`、`AutomationProtocolTests`、
`RiskRegressionTests` 和 `ExternalProjectChangeTests`，覆盖主要功能、校对表格合约、
持久化失败路径、生命周期、外部文件变化、跨模块工作流及自动化身份/并发提交。主要覆盖：

- LabelPlus 读写 round-trip。
- `AppPreferences` 默认值、错误回退和序列化。
- `LabelNavigator` 跨页导航和分组筛选。
- `AutomationTaskTests` 的稳定身份、字段冲突、线程归属、取消与原子批量提交。
- `AutomationProtocolTests` 的 v2 严格协议、范围和真实 Python SDK 到共用编辑撤销的端到端测试。
- `AutomationCommandTests` 的 v3 清单、范围与分组、诊断、审核、版本冲突和外部改动测试。
- `LabelTableModel`、`PageOrderListModel` 的 `QAbstractItemModelTester` 合约测试。
- `SessionStateStore` 多选恢复。
- 缺失图片扫描。
- `ImageCanvas` 中 Ctrl 点击与 Ctrl 拖动标签标记的交互测试。
- 合并工程、页面来源注释、页面顺序调整。

新增模型/视图行为时，优先加 `QAbstractItemModelTester`。新增容易回归的鼠标/键盘交互时，优先加轻量 `QTest`，并保持测试可在 offscreen 平台运行。

## 依赖与许可边界

主程序当前硬依赖：

- Qt 6 `Core`、`Gui`、`Widgets`、`Concurrent`
- QtKeychain

增强或可选依赖：

- Qt Svg：可用时链接，让内置 Breeze SVG 图标显示更完整。
- Qt LinguistTools：构建翻译资源时使用。
- Python 3：运行自动化脚本时需要，主程序本体不嵌入 Python。

项目应保持在 LGPL 兼容的 Qt 模块范围内，除非明确决定改变发布策略。不要引入 Qt GPL-only 模块，除非已经记录许可影响并获得项目决策。

发布源码仓库时不要提交 Qt SDK、Qt 源码或 Qt 运行时二进制文件。发布二进制包时，需要提供 Qt、QtKeychain、BreezeStyleSheets 以及随包脚本/资源的第三方声明。正式二进制发布矩阵为 Windows 动态版、通过专项许可与重链接审查的 Windows 静态版，以及 Linux RPM。Linux 静态构建和 DEB 包仅为实验性方向，不作为受支持的正式发行产物。

仓库内置 BreezeStyleSheets 资源位于 `resources/themes/breeze`，保留了上游 MIT 与 Apache 2.0 声明。更新这些资源时必须同步 `THIRD_PARTY_NOTICES.md` 和本地许可证文件。
