# 测试说明

以 [CMake 注册](CMakeLists.txt) 为准。配置并构建对应 preset 后，用 `ctest --preset linux-debug -N` 或
`ctest --preset mobile-host-debug -N` 列实际目标。快速检查和完整构建见 [开发工具](../docs/devtools.md#验证)。

## 按改动选择回归

下表是 CTest 的 `-R` 正则。用 `|` 组合多个关键词，例如 `ctest --preset linux-debug -R 'ImageReview|UiInteraction' --output-on-failure`。
先看匹配的测试名；未匹配或跳过样本不算验证通过。

| 范围 | 测试名关键词 |
| --- | --- |
| 共享规则（两个 preset） | `ImageReviewSession\|DiffCleanup\|ProofreadPdf` |
| 持久化、外部修改、恢复、重命名 | `Persistence\|ExternalProjectChange\|RecordStorage\|ProductWorkflow` |
| 桌面模型、生命周期、偏好、交互 | `LabelQtTests\|RiskRegression\|ResourceUi\|UiInteraction\|PreferenceStore\|ProductWorkflow` |
| 文本校对、批注与差异 | `ReviewRound\|Proofread\|DiffCleanup` |
| 桌面图校与报告 | `ImageReview` |
| 自动化协议、范围、审核与提交 | `Automation`；Python SDK 另由快速检查覆盖 |
| 移动端页面、手势、工作区、归档 | `Mobile\|ProjectTransfer`，使用 [mobile-host-debug](../docs/android-build.md#开发验证) |

## 桌面配色回归

运行 `ctest --preset linux-debug -L desktop-theme --output-on-failure`。Qlementine 浅色和深色分别在独立进程中运行外观、编辑、图校、校对、资源、工作流和自动化测试。另有独立用例检查跟随系统时的启动配色和偏好选项。高 DPI 可追加运行 `QT_SCALE_FACTOR=1.5 ctest --preset linux-debug -R AppearanceTests --output-on-failure`。

直接运行测试程序时，`LABELQT_TEST_THEME` 可选 `FollowSystem`（默认）、`Light` 或 `Dark`。Windows 输入法和真实窗口管理器的行为仍需单独复核。

## 交互和样本

- 模型优先使用 `QAbstractItemModelTester`，配合离屏 QTest 验证选择、筛选、编辑、删除、拖放与撤销。失败分支断言错误和原数据，尤其是过期回调与磁盘写失败。
- 图校覆盖缺页、重名、重配、换稿、EXIF 方向、长图和边缘框。核对反馈不带标签层，报告两种布局的筛选、顺序、编号、缺证据和旧文件保护；原图和译文默认不外发。
- 启用桌面归档时，设置 `LABELQT_REVIEW_ORIGINAL_ARCHIVE` 与 `LABELQT_REVIEW_RESULT_ARCHIVE` 可让 `ImageReviewTests` 运行真实图包报告用例。
- 移动宿主的 `LABELQT_TEST_IMPORT_ARCHIVE` 指向私有导入样本，`LABELQT_SCREENSHOT_DIR` 指向截图目录。真机操作按 [Android 验收](../docs/android-build.md#试用顺序) 单独记录。
- 不提交用户工程、凭据或私有截图。单测不依赖真实模型、在线 API 或个人密钥环。
