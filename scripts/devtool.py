#!/usr/bin/env python3
"""Developer helper commands for LabelQt agents and maintainers."""

from __future__ import annotations

import argparse
import json
import os
import platform
import re
import subprocess
import sys
from dataclasses import dataclass
from pathlib import Path
from typing import Any


VALID_PARAMETER_TYPES = {
    "boolean",
    "bool",
    "choice",
    "directory",
    "enum",
    "file",
    "group",
    "multiline",
    "path",
    "secret",
    "select",
    "text",
    "textarea",
}


@dataclass(frozen=True)
class ModuleTopic:
    name: str
    keywords: tuple[str, ...]
    files: tuple[str, ...]
    notes: tuple[str, ...]
    docs: tuple[str, ...] = ()


MODULE_TOPICS = (
    ModuleTopic(
        name="android",
        keywords=("android", "mobile", "qml", "apk", "qq", "zip", "transfer"),
        files=("src/mobile/*", "src/mobile/qml/*", "src/platform/android/*", "android/*",
               "android/src/org/labelqt/mobile/*", "src/services/transfer/*", "tests/Mobile*",
               "tests/ProjectTransferTests.cpp", "CMakePresets.json", "scripts/android_benchmark.py",
               "scripts/test_android_benchmark.py", "scripts/devtool.py", "scripts/test_build_android.py"),
        notes=("QML 只发命令；编辑、撤销、校对复用共享服务。",
               "JNI 只复制授权流到私有 inbox；ZIP 服务不得接受 URI 或直接修改活动工程。",
               "主机 QML 测试不能替代 APK 真机、中文 IME 和 QQ 收发验收。"),
        docs=("docs/android-development.md", "docs/android-user-guide.md", "docs/android-build.md"),
    ),
    ModuleTopic(
        name="recovery",
        keywords=("recovery", "backup", "save conflict", "file revision", "external change", "file monitor"),
        files=("src/services/project/ProjectRecoveryService.*", "src/services/project/ProjectLocationService.*",
               "src/services/project/ProjectController.*", "src/services/io/FileRevision.*",
               "src/services/io/FileRenameTransaction.*", "src/services/io/ProjectFileTransaction.*",
               "src/services/io/ProjectFileMonitor.*", "src/ui/project/ProjectRecovery*",
               "src/ui/project/ProjectExternalChangeController.*"),
        notes=("恢复先校验全部文件身份；不确定时保留材料，不猜测。",),
        docs=("docs/persistence-safety.md", "docs/product-workflows.md"),
    ),
    ModuleTopic(
        name="search",
        keywords=("search", "find", "replace"),
        files=("src/services/label/ProjectTextSearchService.*", "src/services/label/LabelEditController.*",
               "src/ui/search/*"),
        notes=("替换使用原文区间和工程指纹，通过 LabelEditController 批量提交与撤销。",),
        docs=("docs/product-workflows.md",),
    ),
    ModuleTopic(
        name="page-draft",
        keywords=("draft", "pending", "rename", "missing image"),
        files=("src/services/project/PageManagementDraft.*", "src/services/project/ProjectImageRenameService.*",
               "src/ui/project/PageOrder*", "src/ui/project/PageThumbnailView.*",
               "src/ui/project/PageRepairPanel.*", "src/ui/project/ImageRenamePreviewWidget.*"),
        notes=("pending 由草稿持有，输入只预览；移除页面同步剪裁指令。",),
        docs=("docs/product-workflows.md", "docs/persistence-safety.md"),
    ),
    ModuleTopic(
        name="label-edit",
        keywords=("label", "edit", "undo", "clipboard", "paste", "marker"),
        files=(
            "src/services/label/LabelEditController.*",
            "src/services/label/LabelVisibility.*",
            "src/core/UndoStack.*",
            "src/ui/labeltable/LabelTableModel.*",
            "src/ui/labeltable/LabelEditDelegates.*",
            "src/ui/labeltable/CurrentPageLabelContext.*",
        ),
        notes=(
            "可逆 label 编辑必须通过 LabelEditController 和 UndoStack。",
            "当前页可见行映射与筛选应复用 CurrentPageLabelContext。",
        ),
    ),
    ModuleTopic(
        name="selection",
        keywords=("selection", "select", "multi", "shift", "ctrl", "visible"),
        files=(
            "src/ui/labeltable/LabelSelectionController.*",
            "src/ui/labeltable/CurrentPageLabelContext.*",
            "src/ui/canvas/ImageCanvas.*",
            "src/ui/MainWindow.*", "src/ui/WorkspaceShell.*", "src/ui/widgets/WorkspaceTools.*",
        ),
        notes=(
            "表格、画布和当前页选择同步应集中在 LabelSelectionController。",
            "不要让被 group 筛选隐藏的 label 留在 selection 中。",
        ),
    ),
    ModuleTopic(
        name="image-canvas",
        keywords=("canvas", "image", "zoom", "viewport", "hover", "selection mode"),
        files=(
            "src/ui/canvas/ImageCanvas.*",
            "src/ui/canvas/CanvasBottomBar.*",
            "src/ui/canvas/CanvasLabelItems.*",
            "src/ui/canvas/CanvasLabelTextEditor.*",
            "src/ui/canvas/ImagePageViewController.*",
            "src/services/io/ImagePageCache.*",
        ),
        notes=(
            "图片加载、缓存、相邻页预加载和视图恢复归 ImagePageViewController/ImagePageCache。",
            "ImageCanvas 负责交互意图和绘制，不直接修改 Project。",
        ),
    ),
    ModuleTopic(
        name="image-review",
        keywords=("imagereview", "图校", "image-proofreading", "review", "report"),
        files=("src/core/imagereview/*", "src/services/imagereview/*", "src/ui/imagereview/*",
               "src/ui/widgets/WorkspaceTools.*", "src/mobile/MobileImageReview.*",
               "src/mobile/qml/ImageReviewPage.qml", "src/mobile/qml/ProjectCanvas.qml",
               "src/mobile/qml/Review*.qml", "src/mobile/qml/PageListDialog.qml",
               "src/mobile/qml/ScrollDialog.qml", "resources/lucide/*",
               "src/mobile/qml/IncomingFileDialog.qml", "src/services/transfer/ReviewPackStore.*",
               "src/services/transfer/ReviewArchive.*", "src/services/transfer/TransferArchive.cpp",
               "src/ui/canvas/ImageCanvas.*", "src/services/io/ImagePageCache.*",
               "tests/ImageReview*Tests.cpp", "tests/MobileShellTests.cpp", "tests/ProjectTransferTests.cpp"),
        notes=("图校独立于文本比较；ImageReviewSession 共享配页与撤销，ImageReviewPair 协调视口与只读标签。",),
        docs=("docs/architecture.md", "docs/product-workflows.md", "docs/android-development.md"),
    ),
    ModuleTopic(
        name="proofread-diff",
        keywords=("proofread", "review", "diff", "compare", "report"),
        files=(
            "src/services/proofread/ProjectComparisonService.*",
            "src/services/proofread/LabelSequenceDiffService.*",
            "src/services/proofread/TextDiffService.*",
            "src/services/proofread/TextDiffHtmlRenderer.*",
            "src/services/proofread/ProofreadReportService.*",
            "src/services/proofread/ProofreadReportContent.h",
            "src/services/proofread/ProofreadPdfReport.cpp",
            "src/services/transfer/ProofreadReportShareService.*",
            "src/services/proofread/ReviewSessionService.*",
            "src/services/proofread/ReviewRoundService.*",
            "src/services/proofread/ReviewRoundEditService.*",
            "src/ui/proofread/ProofreadNotesWidget.*",
            "src/ui/proofread/ProofreadReviewPanel.*",
            "src/ui/proofread/ReviewStatusDelegate.*",
            "src/ui/proofread/ProofreadingController.*",
            "src/ui/proofread/ProofreadChangeTableModel.*",
            "src/ui/proofread/ProofreadChangesDialog.*",
        ),
        notes=(
            "工程对比、页匹配和 label 对齐属于 services，UI 只展示结构化结果。",
            "校对入口流程属于 ProofreadingController，表格状态只通过 model/proxy 维护。",
            "HTML/PDF 报告共享内容规则；导出属于 ProofreadReportService，移动分享通过 ProofreadReportShareService。",
        ),
        docs=("docs/proofreading-diff.md", "docs/proofreading-rounds.md", "docs/proofreading-reports.md"),
    ),
    ModuleTopic(
        name="automation",
        keywords=("automation", "script", "python", "ocr", "translate", "keychain"),
        files=(
            "src/services/automation/AutomationService.*",
            "src/services/automation/AutomationManifestParser.*",
            "src/services/automation/AutomationProtocol.*",
            "src/services/automation/AutomationCommand.*",
            "src/services/automation/AutomationScopePlanner.*",
            "src/services/automation/AutomationReview.*",
            "src/services/automation/ProjectTaskService.*",
            "src/services/label/LabelEditControllerBatch.cpp",
            "src/services/label/ProjectEditPlan.h",
            "src/services/label/ProjectEditDelta.*",
            "src/services/project/ProjectRevisionTracker.*",
            "src/core/ProjectIdentityService.*",
            "src/services/automation/AutomationPythonResolver.*",
            "src/ui/automation/AutomationController.*",
            "src/ui/automation/AutomationScopeWidget.*",
            "src/ui/automation/AutomationReviewPanel.*",
            "sdk/labelqt/*.py",
            "scripts/official/sdk/labelqt_task.py",
            "tests/AutomationTaskTests.cpp",
            "tests/AutomationProtocolTests.cpp",
            "tests/AutomationCommandTests.cpp",
            "scripts/test_automation_sdk.py",
        ),
        notes=(
            "自动化脚本通过外部 Python 进程运行，不嵌入解释器。",
            "外部写入走 ProjectTaskService 的范围/版本校验，再交 LabelEditController 统一提交与撤销。",
            "脚本 secret 必须走 QtKeychain，不写入 JSON、日志或 preference。",
        ),
        docs=("docs/automation-foundation.md", "sdk/README.md", "docs/automation-scripting.md"),
    ),
    ModuleTopic(
        name="project-workflow",
        keywords=("project", "open", "save", "merge", "page order", "metadata"),
        files=(
            "src/services/project/ProjectController.*",
            "src/services/project/ProjectWorkflowController.*",
            "src/services/project/ProjectMergeService.*",
            "src/ui/project/ProjectMergeDialog.*",
            "src/ui/project/MergeCandidatePreview.*",
            "src/services/project/ProjectPageOrderService.*",
            "src/core/ProjectMetadataService.*",
        ),
        notes=(
            "打开、保存、新建、合并、页序调整等流程应留在 services/controller。",
            "LabelPlus comment 内部数据必须通过 ProjectMetadataService。",
        ),
        docs=("docs/persistence-safety.md", "docs/product-workflows.md"),
    ),
    ModuleTopic(
        name="preferences-i18n",
        keywords=("preference", "setting", "i18n", "translation", "theme", "symbol"),
        files=(
            "src/core/AppPreferences.*",
            "src/core/PreferenceJson.cpp",
            "src/core/ShortcutSettings.h",
            "src/core/TranslationManager.*",
            "src/services/preferences/PreferenceStore.*",
            "src/services/io/BoundedJsonIo.h",
            "src/ui/preferences/PreferenceDialog.*",
            "src/ui/preferences/PreferenceWarningLabel.*",
            "src/ui/preferences/GroupStyleEditorWidget.*",
            "src/ui/preferences/SpecialSymbolEditorWidget.*",
            "src/ui/widgets/SpecialSymbolController.*",
            "translations/labelqt_*.ts",
        ),
        notes=(
            "新增用户可见文本用 tr() 或 QML qsTr()/qsTranslate()，同步四种 .ts。",
            "可配置行为应通过 AppPreferences 和 preference.json。",
            "偏好持久化与外改冲突由 PreferenceStore 负责，不复用工程恢复事务。",
        ),
    ),
    ModuleTopic(
        name="release",
        keywords=("release", "package", "zip", "msi", "deb", "rpm"),
        files=(
            ".github/workflows/*.yml",
            "version.json",
            "releases/*.md",
            "scripts/package_linux_release.sh",
            "scripts/package_android_release.py",
            "scripts/release_manifest.py",
            "scripts/test_release_manifest.py",
            "cmake/triplets/*.cmake",
            "scripts/windows_dependencies.py",
            "scripts/build_windows_static.py",
            "scripts/package_windows_release.py",
            "scripts/package_windows_msi.py",
            "scripts/release_packaging.py",
            "scripts/test_release_packaging.py",
            "docs/release-checklist.md",
            "docs/windows-static-relinking.md",
            "THIRD_PARTY_NOTICES.md",
        ),
        notes=(
            "自动构建 Windows 静态版、Fedora RPM、Ubuntu DEB、Android 技术预览版和两本手册。",
            "发行包需要包含许可证和第三方声明，Windows static 还必须包含源码与重链接信息。",
            "Windows 便携包与 Linux 安装包的脚本来源路径不同，修改前先查 release checklist。",
        ),
        docs=("docs/release-checklist.md",),
    ),
)


def repo_root() -> Path:
    return Path(__file__).resolve().parents[1]


def default_preset() -> str:
    system = platform.system()
    if system == "Linux":
        return "linux-debug"
    if system == "Darwin":
        return "macos-debug"
    if system == "Windows" or os.environ.get("MSYSTEM"):
        return "windows-vs-debug"
    raise SystemExit("Unable to infer a CMake preset for this platform.")


def run(command: list[str], cwd: Path, *, env: dict[str, str] | None = None) -> None:
    print("+ " + " ".join(command), flush=True)
    subprocess.run(command, cwd=cwd, check=True, env=env)


def android_environment(repo: Path) -> dict[str, str]:
    tools = repo / "build" / "android-tools"
    qt = tools / "qt" / "6.10.2"
    env = os.environ.copy()
    env.setdefault("QT_ANDROID_DIR", str(qt / "android_arm64_v8a"))
    env.setdefault("QT_HOST_PATH", str(qt / "gcc_64"))
    env.setdefault("ANDROID_SDK_ROOT", str(tools / "sdk"))
    env.setdefault("ANDROID_NDK_ROOT", str(Path(env["ANDROID_SDK_ROOT"]) / "ndk" / "27.2.12479018"))
    env.setdefault("JAVA_HOME", str(tools / "jdk-17.0.21+9"))
    env.setdefault("GRADLE_USER_HOME", str(tools / "gradle"))
    env.setdefault("CCACHE_DISABLE", "1")
    env.setdefault("CMAKE_BUILD_PARALLEL_LEVEL", "6")
    for key in ("QT_ANDROID_DIR", "QT_HOST_PATH", "ANDROID_SDK_ROOT", "ANDROID_NDK_ROOT", "JAVA_HOME"):
        path = Path(env[key])
        if not path.is_absolute() or not path.is_dir():
            raise SystemExit(f"Set {key} to an existing absolute directory (got {path}). See docs/android-build.md.")
    env["PATH"] = os.pathsep.join((str(Path(env["JAVA_HOME"]) / "bin"), env.get("PATH", os.defpath)))
    return env


def build_android_command(args: argparse.Namespace) -> int:
    repo = repo_root()
    env = android_environment(repo)
    preset = f"android-{args.preset}"
    try:
        run(["cmake", "--preset", preset], repo, env=env)
        run(["cmake", "--build", "--preset", preset], repo, env=env)
    except subprocess.CalledProcessError as error:
        return error.returncode
    apk = repo / "build" / "android" / args.preset / "src/mobile/android-build/LabelQtMobile.apk"
    if not apk.is_file():
        raise SystemExit(f"Expected APK not found: {apk}")
    print(f"APK: {apk}")
    return 0


def check_command(args: argparse.Namespace) -> int:
    repo = repo_root()
    if args.mode == "i18n":
        run([sys.executable, str(repo / "scripts" / "check_translations.py")], repo)
        return 0
    if args.mode == "fast":
        run([sys.executable, str(repo / "scripts" / "check_fast.py")], repo)
        return 0

    preset = args.preset or os.environ.get("LABELQT_CHECK_PRESET") or default_preset()
    run([sys.executable, str(repo / "scripts" / "check_all.py"), preset], repo)
    return 0


def print_module_topic(topic: ModuleTopic) -> None:
    print(f"[{topic.name}]")
    print("Files:")
    for file_pattern in topic.files:
        print(f"  - {file_pattern}")
    if topic.docs:
        print("Docs:")
        for doc in topic.docs:
            print(f"  - {doc}")
    print("Notes:")
    for note in topic.notes:
        print(f"  - {note}")
    print()


def module_map_command(args: argparse.Namespace) -> int:
    query = " ".join(args.query).lower().strip()
    if not query:
        if args.all:
            for topic in MODULE_TOPICS:
                print_module_topic(topic)
        else:
            print("Topics:", ", ".join(topic.name for topic in MODULE_TOPICS))
            print("Use module-map <topic or keywords> for details, or module-map --all.")
        return 0

    matches = [topic for topic in MODULE_TOPICS if query == topic.name]
    if not matches:
        matches = [topic for topic in MODULE_TOPICS if query in topic.keywords]
    if not matches:
        terms = query.split()
        for topic in MODULE_TOPICS:
            haystack = " ".join((topic.name, *topic.keywords, *topic.files, *topic.notes)).lower()
            if all(term in haystack for term in terms):
                matches.append(topic)

    if not matches:
        print(f"No module topic matched: {query}", file=sys.stderr)
        print("Run without a query to list all topics.", file=sys.stderr)
        return 1

    for topic in matches:
        print_module_topic(topic)
    return 0


def load_json(path: Path) -> tuple[dict[str, Any] | None, str | None]:
    try:
        with path.open("r", encoding="utf-8") as handle:
            value = json.load(handle)
    except (OSError, UnicodeError, RecursionError) as error:
        return None, str(error)
    except json.JSONDecodeError as error:
        return None, f"{error.msg} at line {error.lineno}, column {error.colno}"

    if not isinstance(value, dict):
        return None, "top-level value must be an object"
    return value, None


def valid_key(value: Any) -> bool:
    return isinstance(value, str) and bool(value) and value == value.strip() and not re.search(
        r"[\x00-\x1f\x7f-\x9f\ud800-\udfff]", value
    )


def valid_id(value: Any) -> bool:
    return valid_key(value) and not any(c in value for c in ":/\\")


def is_link(path: Path) -> bool:
    return path.is_symlink() or (hasattr(path, "is_junction") and path.is_junction())


def package_file(directory: Path, entry: Any) -> bool:
    if not valid_key(entry) or ":" in entry or "\\" in entry or is_link(directory):
        return False
    current = directory
    for part in entry.split("/"):
        if not part or part.endswith((".", " ")):
            return False
        current = current / part
        if is_link(current):
            return False
    return current.is_file()


def valid_bindings(script: dict[str, Any]) -> bool:
    parameters = script.get("parameters", [])
    secrets = script.get("secrets", [])
    environment = script.get("environment", {})
    if not isinstance(parameters, list) or not isinstance(secrets, list) or not isinstance(environment, dict):
        return False
    keys: set[str] = set()
    aliases: set[str] = set()
    for parameter in parameters:
        if not isinstance(parameter, dict):
            return False
        key = parameter.get("key")
        kind = parameter.get("type")
        if not valid_key(key) or key in keys or not isinstance(kind, str) or kind.lower() not in VALID_PARAMETER_TYPES:
            return False
        keys.add(key)
        if kind.lower() == "secret":
            alias = parameter.get("secretKey", key)
            if not valid_key(alias) or alias in aliases or "default" in parameter:
                return False
            aliases.add(alias)
        if kind.lower() in {"choice", "select", "enum"}:
            options = parameter.get("options")
            if not isinstance(options, list) or not any(
                isinstance(option, (str, bool, int, float)) and str(option).strip() for option in options
            ):
                return False

    names = list(environment)
    if any(not isinstance(value, str) or "\0" in value for value in environment.values()):
        return False
    for secret in secrets:
        if not isinstance(secret, dict) or type(secret.get("required", True)) is not bool:
            return False
        key = secret.get("key")
        if not valid_key(key) or key not in aliases:
            return False
        aliases.remove(key)
        names.append(secret.get("environment"))
    return (
        not aliases
        and all(isinstance(name, str) and re.fullmatch(r"[a-zA-Z_][a-zA-Z0-9_]*", name) for name in names)
        and len({name.upper() for name in names}) == len(names)
    )


def valid_task(task: Any) -> bool:
    flags = {"allowCreate", "pageOrder", "groups", "metadata", "allowBlindWrites"}
    fields = {"text", "position", "group", "deleted"}
    if not isinstance(task, dict) or task.keys() - flags - {"scope", "read", "write"}:
        return False
    if task.get("scope") not in ("project", "currentPage", "selectedLabels"):
        return False
    if any(type(task.get(flag, False)) is not bool for flag in flags):
        return False
    if task.get("allowCreate") and task["scope"] == "selectedLabels":
        return False
    for name in ("read", "write"):
        values = task.get(name)
        allowed = fields | ({"imageSource"} if name == "read" else set())
        if not isinstance(values, list) or not all(isinstance(v, str) and v in allowed for v in values):
            return False
        if len(values) != len(set(values)):
            return False
    return task.get("allowBlindWrites", False) or set(task["write"]) <= set(task["read"]) | {"deleted"}


def validate_manifest(manifest_path: Path, repo: Path) -> list[str]:
    path = manifest_path.relative_to(repo) if manifest_path.is_relative_to(repo) else manifest_path
    package = manifest_path.parent
    if not valid_id(package.name) or not package_file(package, "script.json"):
        return [f"{path}: invalid package or manifest path"]
    if manifest_path.stat().st_size > 1024 * 1024:
        return [f"{path}: manifest exceeds 1 MiB"]
    requirements = package / "requirements.txt"
    if is_link(requirements) or (requirements.exists() and not requirements.is_file()):
        return [f"{path}: invalid requirements.txt"]
    requirements_size = requirements.stat().st_size if requirements.exists() else 0
    if requirements_size > 1024 * 1024:
        return [f"{path}: requirements.txt exceeds 1 MiB"]
    manifest, error = load_json(manifest_path)
    if error:
        return [f"{path}: {error}"]
    assert manifest is not None
    if manifest.get("apiVersion") == 3:
        sys.path.insert(0, str(repo_root() / "sdk"))
        try:
            from labelqt.cli import validate
            validate(package)
        except (OSError, KeyError, TypeError, ValueError, SyntaxError, AttributeError, RecursionError) as error:
            return [f"{path}: {error}"]
        finally:
            sys.path.pop(0)
        return []

    issues: list[str] = []
    if not valid_key(manifest.get("name")):
        issues.append(f"{path}: missing non-empty name")
    if manifest.get("apiVersion") != 2:
        issues.append(f"{path}: apiVersion should be 2 or 3")
    scripts = manifest.get("scripts", [manifest])
    if not isinstance(scripts, list) or not scripts or not all(isinstance(s, dict) for s in scripts):
        return [f"{path}: expected a non-empty list of scripts"]

    seen_ids: set[str] = set()
    remaining = 64 * 1024 * 1024
    for script in scripts:
        script_id = script.get("id", None if "scripts" in manifest else "single")
        prefix = f"{path}: {script_id!r}"
        if not valid_id(script_id) or script_id in seen_ids:
            issues.append(f"{prefix}: invalid or duplicate script id")
        else:
            seen_ids.add(script_id)
        if not valid_key(script.get("name")):
            issues.append(f"{prefix}: missing non-empty name")
        if not valid_task(script.get("task")):
            issues.append(f"{prefix}: invalid v2 scope/fields; check read, write and allowBlindWrites")
        if not valid_bindings(script):
            issues.append(f"{prefix}: invalid parameters, secret aliases or environment variables")
        entry = script.get("entry")
        if not package_file(package, entry):
            issues.append(f"{prefix}: expected a regular file inside the package: {entry!r}")
            continue
        size = (package / entry).stat().st_size
        remaining -= size + requirements_size
        if size > 16 * 1024 * 1024 or remaining < 0:
            issues.append(f"{prefix}: entry or package exceeds size limits")
            break
        if entry.endswith(".py"):
            try:
                compile((package / entry).read_bytes(), entry, "exec")
            except (OSError, ValueError, SyntaxError) as error:
                issues.append(f"{prefix}: Python entry failed to compile: {error}")
    return issues


def automation_validate_command(args: argparse.Namespace) -> int:
    repo = repo_root()
    roots = args.roots or [repo / "scripts" / "official", repo / "sdk" / "examples"]
    issues: list[str] = []
    manifest_count = 0

    for root in roots:
        root = root if root.is_absolute() else repo / root
        if not root.exists():
            issues.append(f"{root}: script root does not exist")
            continue
        for manifest_path in sorted(root.rglob("script.json")):
            manifest_count += 1
            try:
                issues.extend(validate_manifest(manifest_path, repo))
            except OSError as error:
                issues.append(f"{manifest_path}: {error}")

    if issues:
        for issue in issues:
            print(issue, file=sys.stderr)
        return 1

    print(f"Automation manifests passed ({manifest_count} script.json files).")
    return 0


def release_audit_command(args: argparse.Namespace) -> int:
    from release_packaging import QT_NOTICES, missing_native_licenses

    root = args.path.resolve()
    issues: list[str] = []
    if not root.exists():
        issues.append(f"Path does not exist: {root}")
    elif args.kind in {"windows-dir", "windows-static-dir"}:
        required = ("labelqt.exe", "LICENSE.txt", "THIRD_PARTY_NOTICES.md", "QT_SOURCE_OFFER.txt")
        for name in required:
            if not (root / name).exists():
                issues.append(f"Missing {name} in {root}")
        if (root / "scripts" / "official" / "test").exists():
            issues.append("Development scripts/official/test must not be included")
        native_licenses = root / "licenses" / "native"
        if not native_licenses.is_dir():
            issues.append("Missing native dependency licenses")
        else:
            for package_name in missing_native_licenses(native_licenses):
                issues.append(f"Missing native dependency license for {package_name}")
        if args.kind == "windows-static-dir":
            for name in ("STATIC_LINKING_NOTICE.txt", "RELINKING.md"):
                if not (root / name).is_file():
                    issues.append(f"Missing {name} in static release")
        for forbidden in root.rglob("*"):
            if forbidden.name == "__pycache__" or forbidden.suffix.lower() in {".pdb", ".ilk", ".lib", ".exp"}:
                issues.append(f"Unexpected release artifact: {forbidden.relative_to(root)}")
    elif args.kind == "linux-install-root":
        if not (root / "usr" / "bin" / "labelqt").exists():
            issues.append("Missing usr/bin/labelqt")
        if (root / "usr" / "share" / "labelqt" / "scripts" / "official" / "test").exists():
            issues.append("Development scripts/official/test must not be included")
    else:
        raise SystemExit(f"Unknown release audit kind: {args.kind}")

    docs = root / "usr/share/doc/labelqt" if args.kind == "linux-install-root" else root
    for name in QT_NOTICES:
        notice = docs / "licenses/Qt" / name
        if not notice.is_file() or not notice.stat().st_size:
            issues.append(f"Missing or empty Qt notice: {notice}")

    if issues:
        for issue in issues:
            print(issue, file=sys.stderr)
        return 1

    print(f"Release audit passed: {root}")
    return 0


def commit_message_command(args: argparse.Namespace) -> int:
    repo = repo_root()
    diff_args = ["git", "-C", str(repo), "diff", "--stat"]
    if args.staged:
        diff_args.insert(4, "--cached")
    stat = subprocess.run(diff_args, check=True, text=True, capture_output=True).stdout.strip()
    untracked = ""
    if not args.staged:
        untracked = subprocess.run(
            ["git", "-C", str(repo), "ls-files", "--others", "--exclude-standard"],
            check=True,
            text=True,
            capture_output=True,
        ).stdout.strip()
    title = args.title or "<type>(<scope>): <一句话概括本次改动>"

    print(title)
    print()
    print("背景:")
    print("- ")
    print()
    print("改动:")
    if stat or untracked:
        print("```text")
        if stat:
            print(stat)
        if untracked:
            print("Untracked files:")
            print(untracked)
        print("```")
    else:
        print("- ")
    print()
    print("验证:")
    print("- [ ] `python scripts/devtool.py check --mode fast`")
    print("- [ ] `python scripts/devtool.py check --mode all`")
    print("- [ ] 其他：")
    print()
    print("风险:")
    print("- ")
    return 0


def build_parser() -> argparse.ArgumentParser:
    parser = argparse.ArgumentParser(description=__doc__)
    subparsers = parser.add_subparsers(dest="command", required=True)

    check_parser = subparsers.add_parser("check", help="Run repository checks.")
    check_parser.add_argument("--mode", choices=("i18n", "fast", "all"), default="fast")
    check_parser.add_argument("--preset", help="CMake preset for --mode all.")
    check_parser.set_defaults(func=check_command)

    android_parser = subparsers.add_parser("build-android", help="Build an ARM64 APK (Release is unsigned).")
    android_parser.add_argument("--preset", required=True, choices=("arm64-relwithdebinfo", "arm64-debug", "arm64-release"))
    android_parser.set_defaults(func=build_android_command)

    module_parser = subparsers.add_parser("module-map", help="Find likely files for a task area.")
    module_parser.add_argument("--all", action="store_true", help="Expand the full index when no query is given.")
    module_parser.add_argument("query", nargs="*", help="Topic name or keywords; omit to list topic names.")
    module_parser.set_defaults(func=module_map_command)

    automation_parser = subparsers.add_parser(
        "automation-validate", help="Validate automation script manifests."
    )
    automation_parser.add_argument("roots", nargs="*", type=Path, help="Script roots to scan.")
    automation_parser.set_defaults(func=automation_validate_command)

    release_parser = subparsers.add_parser("release-audit", help="Validate a packaged release tree.")
    release_parser.add_argument("path", type=Path)
    release_parser.add_argument(
        "--kind", choices=("windows-dir", "windows-static-dir", "linux-install-root"), default="windows-dir"
    )
    release_parser.set_defaults(func=release_audit_command)

    commit_parser = subparsers.add_parser("commit-message", help="Print a commit message skeleton.")
    commit_parser.add_argument("--staged", action="store_true", help="Use staged diff stats.")
    commit_parser.add_argument("--title", help="Commit title to place in the template.")
    commit_parser.set_defaults(func=commit_message_command)

    return parser


def main() -> int:
    parser = build_parser()
    args = parser.parse_args()
    return args.func(args)


if __name__ == "__main__":
    raise SystemExit(main())
