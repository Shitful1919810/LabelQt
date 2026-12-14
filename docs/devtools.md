# 开发辅助工具

从仓库根目录运行 `python scripts/devtool.py <子命令>`。工具只依赖标准库，复用 CMake、CTest 和已有检查脚本。

## 定位模块

- `module-map` 列主题名；`module-map <主题或关键词>` 查文件、文档和职责提示；`module-map --all` 展开全部。
- 先精确匹配主题名，再匹配关键词，最后按子串搜索路径和提示。例如 `module-map image-review` 查图校，`module-map proofread` 查文本校对。
- 新模块或路径变更时同步 `scripts/devtool.py` 中的 `MODULE_TOPICS`。按功能查 [架构](architecture.md)、[工作流](product-workflows.md) 或 [持久化安全](persistence-safety.md)。

## 验证

| 子命令 | 用途 |
| --- | --- |
| `check --mode fast` | 翻译、Python 工具测试、脚本清单与语法、diff 空白检查；不构建应用 |
| `check --mode all --preset linux-debug` | 完整桌面检查；省略 preset 时使用 `LABELQT_CHECK_PRESET` 或平台默认值 |
| `check --mode i18n` | 仅校验 C++ 和 QML 翻译；生成资源用 `cmake --build --preset linux-debug --target release_translations` |
| `automation-validate` | 静态校验官方 v2 和 v3 示例清单、命令、参数、入口与密钥声明；可追加脚本目录。不执行入口或访问钥匙串，不替代宿主审核 |
| `build-android --preset arm64-relwithdebinfo` | 构建优化 APK，不安装。调试版用 `arm64-debug`；主机回归和真机验收见 [Android 构建](android-build.md) |

仅跑桌面目标可依次执行 `cmake --preset linux-debug`、`cmake --build --preset linux-debug`、
`ctest --preset linux-debug -R <测试名>`。ccache 干扰 Threads 探测时给受影响命令加前缀
`cmake -E env CCACHE_DISABLE=1`。测试选择见 [测试说明](../tests/README.md)。

## 交付

- `commit-message --title "fix(canvas): 修复标记拖动状态"` 生成初稿；`--staged` 仅看暂存区。补齐实际背景、验证与风险。
- `release-audit <目录> --kind windows-dir` 检查便携包；静态版用 `windows-static-dir`，Linux 安装根用 `linux-install-root`。结构检查不能替代[发布审查](release-checklist.md)。
- `python scripts/build_manual.py` 同时构建两本带截图的 PDF；单独构建加 `--edition desktop` 或 `--edition mobile`。见 [手册构建](../manual/README.md)。
