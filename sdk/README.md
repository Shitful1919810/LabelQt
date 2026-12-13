# LabelQt 桌面自动化命令 SDK（v3）

适用于清理文本、批量移动标记、改变标签所属分组、增删标签、管理分组、页内排序和只读检查。命令是一个普通的同步 Python 函数。桌面程序自带匹配的 SDK 运行代码，使用用户配置的 **Python 3.10+** 独立进程。运行现成命令不需要安装 wheel、Qt 开发环境或 Python 版 Qt。

## 先试用

1. 在桌面端选择“自动化 → 打开用户脚本目录”。将 [text-tools](examples/text-tools) 整个目录放进去，确保路径为 `text-tools/script.json` 和 `text-tools/tools.py`。点击“刷新脚本”。修改清单或入口后也要刷新。
2. 打开工程，选中若干标签，右键选择“自动化 → 清理行尾空白”，也可以从主菜单的“自动化 → 文本工具”进入。确认范围、分组、匹配数量及字段，再运行。没有选中标签时，必须主动选择其他范围。
3. 在“自动化结果”中单击查看差异，双击已有标签定位，勾选并应用，或丢弃。应用产生一条撤销记录，不代替保存。运行“检查空标签”只给出可定位的诊断。

## 本地开发

以下命令在仓库根目录执行，建议使用独立虚拟环境：

```bash
python -m pip wheel --no-deps ./sdk -w build/automation-sdk
python -m pip install --no-deps build/automation-sdk/labelqt_sdk-3.1.0-py3-none-any.whl
labelqt-ext validate sdk/examples/text-tools
labelqt-ext test sdk/examples/text-tools normalize --fixture sdk/examples/fixture.json
labelqt-ext test sdk/examples/text-tools empty --fixture sdk/examples/fixture.json
labelqt-ext validate sdk/examples/group-tools
labelqt-ext test sdk/examples/group-tools organize --fixture sdk/examples/group-tools/fixture.json
labelqt-ext test sdk/examples/group-tools merge --fixture sdk/examples/group-tools/fixture.json
```

构建使用 setuptools 77+，SDK 运行只需标准库，包含 `py.typed`。不安装时可在 `sdk/` 下执行
`python -m labelqt.cli validate examples/text-tools` 及
`python -m labelqt.cli test examples/text-tools empty --fixture examples/fixture.json`。

- `validate` 静态检查包结构、清单、权限、参数、入口语法和单参数函数，不导入用户模块。
- `test` **会运行代码**。把 [fixture.json](examples/fixture.json) 当作已选定的目标，以临时 ID 生成快照并输出 JSON。顶层可提供 `groups`（按序的组名数组，可含空组）、`parameters`（参数值，分组填名称）；标签提供 `group` 以及声明读取的 `text`、`position`（如 `[0.5, 0.4]`）。离线工具检查提案权限，不模拟实际文件、用户审核、TXT 可保存性、会话和版本冲突。
- 在仓库执行 `python scripts/devtool.py automation-validate` 可同时检查 v2 和 v3 示例。UI 集成测试为 `AutomationCommandTests`。

## 最小命令

包目录放两个 UTF-8 文件。一个包可以声明多个命令，见[完整清单](examples/text-tools/script.json)。

`script.json`：

```json
{
  "apiVersion": 3,
  "id": "org.example.cleanup",
  "name": "文本清理",
  "version": "1.0.0",
  "commands": [{
    "id": "normalize",
    "title": "清理行尾空白",
    "entry": "tools:normalize",
    "targets": ["selectedLabels", "currentPage", "pageRange", "project"],
    "read": ["label.text"],
    "propose": ["label.text"]
  }]
}
```

`tools.py`：

```python
from labelqt import CommandContext

def normalize(ctx: CommandContext) -> None:
    for label in ctx.targets.labels:
        if label.text is None:
            raise ValueError("Missing label.text permission")
        new = "\n".join(line.rstrip(" \t") for line in label.text.split("\n"))
        if new != label.text:
            ctx.edit.set_text(label, new)
```

函数正常返回 `None` 后才交付提案。异常、非空返回、取消或超时不会应用半批修改。不要写输入输出文件，也不需要调用 `finish()`。

## 清单契约

- `id` 为小写反向域名式包 ID，各段以字母开头，可含数字和连字符。`version` 为三段数字。宿主键为 `v3:<包 ID>:<命令 ID>`，与安装目录、显示名称和顺序无关。包内重复命令使清单无效；跨目录冲突的命令全部跳过。
- 每包 1–64 个命令。入口 `模块:函数` 只指向包根的同名 `.py` 文件。命令 ID、模块名、函数名、参数键以英文字母开头，仅含字母、数字及下划线，最长 64 字符。可选包字段 `runtime` 仅接受 `{"kind":"python","requires":">=3.10"}`；命令可选 `description` 和 `when: ["hasProject"]`。不支持 `providers`。
- `targets` 至少一种：当前页选中标签、当前页、连续页区间（两端都包含）、整个工程。分组筛选独立于主界面。未选组、反向区间、无匹配标签均不运行；允许创建标签或管理组目录的页级命令可以从空页开始。
- `read`、`propose` 均必填，可为空数组。字段为 `label.text`、`label.position`、`label.group`。只写不读时仍检查版本，不返回旧值。`propose` 另支持 `label.delete`、`label.create` 和下表的排序、组目录权限。创建要求完整文本、组和坐标，不能与 `selectedLabels` 同时声明。没有写权限仍可报告诊断。
- 可选 `parameters` 数组最多 32 项。每项含 `key`、`type` 和可选 `label`。类型：`text`（可选字符串默认值）、`boolean`（布尔默认值）、`integer`（必填整数 `min/max/default`，范围 ±1000000）、`enum`（不重复的字符串 `options` 和其中一个默认值）、`group`（由宿主列出已有组，无默认值）。默认值键为 `default`。v3 普通命令无密钥或任意环境变量字段。

## 上下文与提交

| 接口 | 语义 |
|---|---|
| `ctx.targets.pages` / `ctx.targets.labels` | 按工程顺序的只读元组。对象有稳定 UUID；标签通过 `label.page` 引用页，不含已删除标签。 |
| `label.text` / `label.position` / `label.group` | 未声明读取时为 `None`，与空文本不同。位置为归一化的 `(x, y)`，每轴在 0 到 1 之间。 |
| `ctx.params[key]` | 只读参数；分组参数是带 `id` 和 `name` 的 `Group` 对象。 |
| `ctx.groups` / `ctx.targets.groups` | 工程组序下的完整目录与选中组。只有读写分组、创建标签或使用分组参数时才提供，否则为空。 |
| `ctx.edit.set_text(label, text)` / `move(label, position)` / `set_group(label, group)` | 修改已有标签；同一标签的多个字段合并为一项。分组筛选限定来源，可移入其他已有组。 |
| `ctx.edit.delete(label)` | 软删除；不能和同一标签的其他修改混用。 |
| `ctx.edit.create_label(page, text="", group=group, position=(0.5, 0.5))` | 向目标页中的选中组或本计划新建组添加标签。返回临时 `NewLabel`，可传给 `reorder`。可选 `before=label` 插入到同页目标之前，另需 `label.reorder`。 |
| `ctx.report.warning(label, code="empty_text", message="空标签")` | 另有 `info` 和 `error`。诊断不是修改，也不自动中止任务。代码与消息非空，分别最多 80、4096 个 UTF-16 单元。 |

## 分组与排序（SDK 3.1）

[分组工具](examples/group-tools) 可直接放入桌面用户脚本目录。选第 3–8 页并筛选来源组，运行“归组并按纵坐标排序”，目标组填“拟声词”。每页独立排序，不影响未选组标签的位置。另一个命令“合并两个工程分组”则会移除全局来源组。

| `ctx.edit` 方法 | `propose` | 语义 |
|---|---|---|
| `ensure_group(name)` / `create_group(name)` | `group.create` | 前者复用同名组，未使用的隐式新组自动省略。后者可创建空组。返回的临时组引用仅在本次计划有效。 |
| `move_members(source, target)` | `label.group`，并在 `read` 也声明 | 仅移动快照目标中原本属于来源组的标签。不更名、不删组。 |
| `rename_group(group, name)` | `group.rename` | 全局改名，保留组 ID。新建和改名的名称最长 256 个 UTF-16 单元，不能空白、带首尾空格、换行或为 `-`，最终组名唯一。 |
| `remove_group(group, fallback=other)` | `group.remove` | 全局移除原组。剩余成员含软删除记录转入最终存在的组，可用新组。不可删除最后一组、循环回退或同时对同一组改名和删除。 |
| `reorder_groups(groups)` | `group.reorder` | 提交最终所有分组的排列，含新组，不含移除组。 |
| `reorder(page, labels)` | `label.reorder` | 当前页全部存活目标（含本次新增）各出现一次，只交换它们占据的槽位。不跨页、不移动隐藏或已删除标签。 |

示例：只移动原先属于某组的目标，其他页面不变。清单声明 `read: ["label.group"]`、`propose: ["label.group", "group.create"]`，并配置 `source` 分组参数。

```python
from labelqt import CommandContext, Group

def regroup(ctx: CommandContext) -> None:
    source = ctx.params["source"]
    assert isinstance(source, Group)
    ctx.edit.move_members(source, ctx.edit.ensure_group("拟声词"))
```

v3 在捕获快照后允许继续编辑、保存。切换工程或另存为会使结果失效。
纯标签修改可勾选；包含组目录或排序的计划只能整批应用或丢弃，全局改名、删组与组序另需确认。每次实际修改只产生一条撤销记录，未触及的字段不被回滚。

提案与诊断合计最多 10000 项（组操作、组序中的每个 ID、每个排序页及其排序 ID 均计数），变更文本合计最多 4 Mi 个 UTF-16 单元，输出最多 16 MiB，另有 JSON 复杂度上限。宿主先整批预检，越权、重复目标、不可保存文本等会拒绝整份结果。纯标签批次应用后剩余提案丢弃。审核期间可编辑，提交时仍校验**原任务的全部依赖**，不是只校验勾选行。自捕获起 30 分钟后必须重跑。详见[基础契约](../docs/automation-foundation.md)。

**只运行可信代码。** 文件交换与独立进程不是系统沙箱；脚本仍可能访问本机文件和网络。不要把密钥放进普通参数、清单或日志。当前接口不提供图片、原始注释、持久保存、模型后端或流式通信。已有 v2 工具见[兼容指南](../docs/automation-scripting.md)。
