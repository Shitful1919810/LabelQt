# Windows 静态版重链接说明

LabelQt 源码采用 MIT 许可证发布。Windows 静态发行包会同时提供构建该版本时使用的 Qt 对应源码地址、
原生依赖许可证和本说明，允许接收者修改 LGPL 覆盖的 Qt 组件并重新构建、链接和运行 LabelQt。

本说明是发行工程流程的一部分，不构成法律意见。每次静态发行仍需根据实际 Qt 与依赖版本复核许可证。

## 准备源码

1. 从该发行版本对应的 Git tag 获取 LabelQt 完整源码，执行 `git submodule update --init --recursive` 初始化 diff-match-patch 和 Qlementine。
2. 从随包 `STATIC_LINKING_NOTICE.txt` 记录的地址获取该版本使用的 Qt 对应源码。
3. 准备与发行说明一致的 Visual Studio 2022、CMake 和静态依赖。使用 vcpkg 时，应检出发行记录指定的
   vcpkg baseline，并使用 `build.json` 指定的目标和主机 triplet。
4. Qt、QtKeychain 及其传递依赖必须使用与 MSVC `/MT` 兼容的静态构建。

## 配置与构建

静态版提供单文件 EXE、便携 ZIP 和配套材料 ZIP。前两者包含同一程序，任选其一即可运行。
在“帮助 → 开源许可”中可离线查看许可。配套材料包另含 Qt 对应源码和重链接说明。在 Visual Studio 2022 x64 开发者 PowerShell
中执行 `python scripts/build_windows_static.py --vcpkg C:\dev\vcpkg`。使用独立的经典模式
vcpkg，当前工作流使用 `2026.10.16`（`9eec002df1cd109f8f104cd966a763daf9751489`）。
重建历史版本时以该版本的 `build.json` 为准。该脚本会安装依赖、验证
QtBase/QtSvg 源码的 SHA-512、执行静态构建、检查 DLL 依赖并输出到 `dist/v版本号/`。
若 vcpkg 使用了二进制缓存，需另行准备对应版本的官方源码包，并通过 `--downloads` 指定所在目录。
上传前请核对 `build.json` 与实际依赖是否一致，并完成下文的验证步骤。

若 MSVC 报 `C1083: QPainterStateGuard`，检查配置日志中的 `Qt6Gui_DIR` 和 Qt 版本。
当前 Qlementine 需要 Qt 6.9 及以上版本。应检查目标静态 triplet 的 `qtbase`，而非主机的动态 Qt。
切换 vcpkg 版本时建议使用独立目录，避免影响既有工程。构建脚本会用 `cmake --fresh` 重新配置。

### 复现 Actions 的 Release 构建

当 `build.json` 的 `triplet` 为 `x64-windows-static-release` 时，使用以下命令：

```powershell
python scripts/build_windows_static.py --vcpkg C:\dev\vcpkg --release-only
```

仓库的 `cmake/triplets/` 和配套 ZIP 的 `corresponding-source/` 中均包含两份配置：

- `x64-windows-static-release`：供 LabelQt 链接的静态库，使用静态 MSVC 运行库。
- `x64-windows-release`：构建机使用的 Qt Linguist 等工具，使用动态运行库，不随 EXE 分发。

使用 `--release-only` 时，脚本按 `scripts/windows_dependencies.py` 中的 `STATIC_QT_FEATURES` 安装目标 Qt。
`core` 关闭默认功能集，保留字体整形、JPEG、PNG 和资源压缩等功能。目标 Qt 不启用外部 ICU、SQL、
Qt Network 或 OpenGL。主机工具仍可使用完整 Qt。请用独立、干净的 vcpkg 安装目录，避免经典模式沿用以前安装的额外功能。
静态 triplet 还为目标 qtbase 设置 `-DFEATURE_winsdkicu=OFF`，避免自动链接 Windows SDK 的 ICU。
工程 TXT 仍使用 Qt 内置的 Unicode 解码器。使用 Shift_JIS 等额外编码的 SVG 可能无法加载，请先转为 UTF-8 并同步更新 XML 编码声明。
`build.json` 记录请求的 Qt 功能和 EXE 字节数。打包时检查外部运行库、ICU DLL 和完整 ICU 数据，Actions 摘要列出 EXE 与便携 ZIP 大小。

MSVC 静态 Release 对本仓库编译的目标启用 `/O1`、`/Gw` 和跨模块优化，链接时移除未引用内容并合并相同代码。
重链接时从同一提交重建应用和静态库。CI 会额外运行 `StaticQtSmoke` 检查多语言工程解码、字符边界、
自然排序和图像格式。该检查程序不随产品发布。

两份 triplet 均设置 `VCPKG_BUILD_TYPE=release`。日志中分别出现主机和目标的 Qt 构建属于正常情况。
不加 `--release-only` 时，脚本仍使用 vcpkg 内置的 `x64-windows-static` 与 `x64-windows`，
适用于已有本地安装及旧版重建。旧版未记录 `host_triplet` 时使用 `x64-windows`。

以下命令展示使用内置静态 triplet 的典型流程，路径需按本机环境调整：

```powershell
cmake --preset windows-vs-static-release `
  -DCMAKE_TOOLCHAIN_FILE=C:\path\to\vcpkg\scripts\buildsystems\vcpkg.cmake `
  -DVCPKG_TARGET_TRIPLET=x64-windows-static
cmake --build --preset windows-vs-static-release
```

静态 preset 会拒绝动态 Qt。生成的程序位于 Visual Studio Release 输出目录，文件名为
`labelqt-static.exe`。Qt 的 Windows 平台插件会静态导入；其他图片格式或平台能力取决于所用静态 Qt
构建中实际提供的插件。

若要验证重链接能力，可以修改 Qt 源码、以相同静态配置重新构建并安装 Qt，然后让
`CMAKE_PREFIX_PATH` 或 `Qt6_DIR` 指向修改后的 Qt，再重新配置和构建 LabelQt。

## GitHub Actions 构建

`Windows Static Release` 使用 Windows Server 2022、Visual Studio 2022 和固定版本的 vcpkg。
推送至 `feat/github-actions` 可试运行。工作流合入默认分支后，可在 Actions 页面手动选择分支或标签，
或在已登录且有写权限的终端执行以下命令。工作流只读取仓库，不会创建或修改 Release。

```bash
repo=Shitful1919810/LabelQt
gh workflow run windows-static.yml -R "$repo" --ref main
gh run list -R "$repo" --workflow windows-static.yml --limit 5 --json databaseId,headSha,status
```

使用返回的运行编号，并确认该次运行的 `headSha` 与待构建提交一致。以下示例将附件下载至独立目录：

```bash
run=123456789
gh run watch "$run" -R "$repo" --exit-status
sha=$(gh run view "$run" -R "$repo" --json headSha --jq .headSha)
gh run download "$run" -R "$repo" -n "windows-static-$sha" -D "dist/actions/$run"
(cd "dist/actions/$run/v1.2.0" && sha256sum -c SHA256SUMS.windows)
```

将示例中的 `v1.2.0` 替换为本次版本。附件保留 14 天，包含便携 ZIP、配套材料 ZIP、独立 EXE 和校验文件。发布前应核对 ZIP 内 `build.json` 的
`commit`、`vcpkg` 和 EXE 摘要。仅使用与正式标签对应的构建，不要将分支测试包直接作为正式附件。
依赖安装完成后，工作流立即保存 vcpkg 二进制包和 Qt 源码，再执行应用编译及打包。
缓存键取决于 vcpkg 提交、MSVC 版本、依赖清单及 triplet 文件。清单变化时可复用同工具链下
仍符合 vcpkg ABI 校验的包。新提交会等待当前分支正在运行的构建结束。手动运行时指定 `-f clean=true`
可跳过缓存。缺失的 Qt 源码从 Qt 归档站点获取并按固定版本的 port 校验 SHA-512。

## 验证

构建脚本将当前目标 triplet 的原生依赖许可嵌入 EXE。CI 运行 `--licenses`，核对输出中是否包含
配套材料中的许可正文。手动执行 CMake 而未指定 `LABELQT_NATIVE_NOTICES_DIR` 时仅内置仓库自带的许可，
不能以此替代正式单文件构建。旧版 EXE 也不会因重新压缩而获得内嵌许可。

若旧版工作流只生成了 EXE 和配套材料包，可在仓库根目录执行以下命令补打便携包，无需重编译。
脚本会核对 EXE 和 `build.json` 中的 SHA-256，在 EXE 旁生成同名 ZIP。请保留材料包原文件名。

```bash
python scripts/build_windows_static.py --repackage dist/v1.2.0/LabelQt-v1.2.0-windows-x64-static.exe dist/v1.2.0/LabelQt-v1.2.0-windows-static-compliance.zip
```

使用 Visual Studio 的依赖工具检查最终文件：

```powershell
dumpbin /dependents path\to\labelqt-static.exe
```

正式静态产物不应依赖 Qt、QtKeychain 或 MSVC C/C++ 运行库 DLL。随后应在未安装 Qt、
vcpkg 和 Visual Studio 的干净 Windows 环境中验证启动、图片读取、主题、翻译、密钥环和自动化脚本。

LabelQt 不对为调试 LGPL 覆盖组件修改而进行的逆向工程施加额外限制，也不使用技术措施阻止运行重新
链接后的程序。
