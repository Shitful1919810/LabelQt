# LabelQt 自动化 v2 开发指南

## 当前边界

本页仅介绍 v2 兼容入口。新命令请使用 [v3 SDK](../sdk/README.md)。没有 v1 SDK、`operations` 或页名/行号转换器。
脚本运行于独立 Python 进程；读取按范围裁剪的值快照，返回一个原子变更批次。
不提供实时工程对象，不允许脚本通过 API 保存 TXT、重命名图片或修改任意元数据。

当前是一次性文件传输，不是常驻 worker/双向 IPC。运行期间界面仍保护工程编辑；
宿主底座已具备字段级冲突判断，但这不意味着按页并行 UI 已开放。
完整身份、版本和线程规则见 [基础契约](automation-foundation.md)。
后续路线见 [第三方自动化实施方案](automation-v3-plan.md)。本页描述阶段 0 加固后的 v2。

## 安装与示例

从“自动化 > 打开用户脚本目录”进入，给每个扩展建立独立子目录，
放入 `script.json` 和 Python 入口。可附带 `requirements.txt`。
官方脚本优先从 exe 旁的 `scripts/official` 读取，否则从安装数据目录读取；
用户目录和便携目录的选择规则见 `core/RuntimePaths`。

SDK 为 [labelqt_task.py](../scripts/official/sdk/labelqt_task.py)，仅依赖 Python 3.10+ 标准库。
自定义扩展可将该文件与其 MIT 许可证一起放在入口旁边，然后 `from labelqt_task import Task`。
无需 Qt、PySide、PyQt 或模型库。当前尚未提供 PyPI/wheel 发布和脚手架。

开发构建的 `Test` 子菜单包含三个 v2 示例（发行打包仍排除该目录）：

- `word_count.py`：只读整个工程的文本。
- `prefix_selected.py`：只修改运行时所选 Label 的文本。
- `add_label.py`：在当前页新增 Label，由宿主分配新 ID。

旧 OCR/AI 翻译脚本、配置脚本和旧 SDK 已移除，不再宣称这些具体后端开箱即用。
不删除用户已保存的密钥、配置或自定义脚本；旧脚本清单会被跳过并报告版本错误。

## 清单与授权范围

```json
{
  "apiVersion": 2,
  "name": "Text Tools",
  "scripts": [{
    "id": "prefix",
    "name": "Prefix Selected Labels",
    "entry": "prefix.py",
    "task": {
      "scope": "selectedLabels",
      "read": ["text"],
      "write": ["text"]
    },
    "parameters": [{
      "key": "prefix", "label": "Prefix", "type": "text", "default": "[Review] "
    }]
  }]
}
```

清单也可直接在顶层声明单个入口及 `task`。
`apiVersion` 必须是数字 2；包和入口都需要非空 `name`。多入口的每条命令必须有显式 `id`；
顶层单入口仍使用固定的 `single` 后缀。目录和命令 ID 不得含冒号、斜杠、控制字符或首尾空白。
同一完整 ID 冲突时所有同名命令均跳过，不按扫描顺序覆盖。

`entry` 是包内相对路径，用 `/` 分隔；禁止绝对路径、空段、`.`、`..`、反斜杠、冒号和以点或空格结尾的路径段。
包目录和入口路径不能经过包内链接；清单、入口和可选依赖清单必须是普通文件。
清单和依赖清单分别最多 1 MiB，单入口 16 MiB，按命令累计入口与依赖清单最多 64 MiB。
清单或任一命令格式错误时整包不加载；修改后使用“刷新脚本”。

| task 字段 | 语义 |
| --- | --- |
| scope（必填） | `project`、`currentPage`、`selectedLabels` |
| read（必填数组） | `text`、`position`、`group`、`deleted`、`imageSource` |
| write（必填数组） | 前四种字段；空数组表示不允许修改已有 Label |
| allowBlindWrites | 默认 false；显式允许写入未请求读取的字段，不提供其原值 |
| allowCreate | 默认 false；独立授权在捕获的页面新增 Label，不授权修改已有 Label |
| pageOrder | 默认 false；读取页序并加入页序依赖 |
| groups | 默认 false；请求分组 ID/名称目录 |
| metadata | 默认 false；请求只读工程注释 |

`selectedLabels` 没有选中时拒绝启动，**不会回退为整页或全工程**，也不能申请新增。
范围固定在运行前，不随之后的浏览选择变化。未知 task 字段、重复/未知权限和错误类型会被拒绝。

**已有 v2 脚本迁移**：旧宿主把读写字段的并集交给脚本。现在只按 `read` 返回文本、位置和分组 ID。
若脚本要改写原文，必须同时声明 `"read": ["text"], "write": ["text"]`。若只是覆盖文本，
可用 `"read": [], "write": ["text"], "allowBlindWrites": true`，此时 SDK 的 `label.text` 为
`None`，不等于空字符串。未明确选择的旧声明会被拒绝，以免脚本误处理缺失值。旧宿主也会拒绝新字段。
标签 ID、所属页和 `deleted` 仍是必有结构信息。请求 `groups`、读取 `group` 或授权 `allowCreate`
会包含分组目录。所有写入字段即使不读取仍受冲突校验保护。

当前范围授权方式是用户主动运行受信任的本机脚本，宿主根据清单和当前选择构造权限；
尚无插件安装权限确认、独立参考范围选择或沙箱。脚本不能通过返回值扩大权限。
只读上下文与写目标分离的 C++ 服务能力见基础契约，清单首版只提供以上三个范围。

## SDK 用法

```python
from labelqt_task import Task

task = Task.from_cli()
for label in task.active_labels:
    task.update(label, text=task.parameters["prefix"] + label.text)
task.finish(summary="Text changes proposed", quiet=True)
```

- `task.pages` / `task.labels` 是不可变快照值；未读取字段为 None，而不是伪造空文本或零坐标。
- `task.active_labels` 排除软删除标签。
- `task.groups` 是分组 UUID 到名称的只读映射；`task.parameters`、`selection` 也只读。
- `task.update(label, text=..., position=(x,y), group_id=..., deleted=True)` 累积字段变更。
  同一 Label 的多次调用合并为一项，后写字段覆盖此前提案；不修改输入快照。
- `task.create(page, text=..., group_id=..., position=(x,y))` 提议新增，不生成假 Label ID。
- `task.finish(...)` 原子写出一次提案；不代表工程已经提交或保存。
  错误应抛异常/非零退出，不能用成功报告掩盖失败。

文本原样保留，包括真正的空字符串。位置为有限的 [0,1] 归一化坐标。
新增和修改的文本不得含 NUL、无效 UTF-16 或独占一行的 LabelPlus 图片头、标签头（忽略两端空白）。
任一条不合法则整批拒绝，不产生撤销记录。
未知字段、错误类型、重复结果项、越权和陈旧任务会在宿主侧再次验证，不能依赖 SDK 自律。

## 线上格式

调用：`python entry.py --input input.json --output output.json`。
普通脚本的 stdout/stderr 是日志，不能包含密钥。输入顶层包括：

- `apiVersion: 2`、`taskId`、`sessionId`、`projectId`；
- `revision`：十进制字符串，避免 JSON 浮点数损失 64 位精度；
- `pages: [{id, imageSource?: {name, path}}]`；
- `labels: [{id, pageId, deleted, text?, position?: {x,y}, groupId?}]`；
- `groups`：UUID 到名称的对象；`metadata`：注释数组；
- `parameters` 与 `selection`；无图像选区时 selection 为 {}，
  否则为 `{pageId,x,y,width,height}`，仅在选区页包含于快照时提供。

字段读取与写依赖都由宿主记录。文本任务不会得到全部图片路径；
`imageSource` 会产生文件哈希 IO，且不保证图片文件不可被其他进程修改。
只有声明 `pageOrder` 时才保证页面按工程顺序排列。

输出最小示例（UUID 应复制实际输入中的值）：

```json
{
  "apiVersion": 2,
  "taskId": "11111111-1111-4111-8111-111111111111",
  "sessionId": "22222222-2222-4222-8222-222222222222",
  "changes": [{
    "pageId": "33333333-3333-4333-8333-333333333333",
    "labelId": "44444444-4444-4444-8444-444444444444",
    "text": "New text"
  }],
  "summary": "One change proposed",
  "quiet": true
}
```

UUID 使用小写、无花括号的规范字符串；不得为空 UUID。
已有 Label 必须提供 `pageId + labelId`；新增必须**省略** labelId 并提供 text/groupId/position。
省略的字段不修改，不能用 null 代表“忽略”。
同一 Label 只允许一项结果，可同时修改多个字段。`deleted: true` 表示软删除。
可选展示字段为 `summary`、`title`、`text`、`quiet`；quiet 只影响成功提示，不影响校验或权限。

结果必须回显当前 taskId/sessionId，不能回显任意任务凭证。清单/输出读取上限 16 MiB，
一次最多 10,000 项变更与 4 Mi 个 UTF-16 文本单元。写入提案与 v3 共用“自动化结果”面板；
`quiet` 不能跳过审核。用户确认后，勾选的变更整体提交，只形成一条普通撤销记录。
取消、失败、超时、错误身份或冲突不应用任何变更。

当前 runner 对每个启动成功的进程阶段设置 5 分钟超时；安装依赖和执行脚本分别计时。
任务服务的 30 分钟凭证有效期是提交校验上限，不代表脚本可以运行 30 分钟。

## 参数和密钥

保留现有原生参数表单：text、textarea/multiline、group、choice/select/enum、
boolean/bool、file/path、directory、secret。group 参数返回名称，修改时应从快照 groups 查到对应 UUID。

在**同一个命令**中声明输入框和用途，以下为命令内的字段示例：

```json
{
  "parameters": [{"key": "token", "label": "API Key", "type": "secret"}],
  "secrets": [{"key": "token", "environment": "TRANSLATION_TOKEN", "required": true}]
}
```

使用 `os.environ["TRANSLATION_TOKEN"]` 读取。参数键必须唯一；secret 不允许默认值，
其 `secretKey`（省略时为参数的 `key`）与 `secrets[].key` 一一对应。输入留空保留已存值；
`required` 默认 true。可选凭据未设置时不注入对应变量。环境名称限 ASCII 字母、数字和下划线，
不可由数字开头，普通与密钥变量间不得重名（不区分大小写）。普通 `environment` 只放非敏感选项。

**密钥迁移**：旧的 `service/account` 不再参与读写。把独立配置命令中的密钥输入框移到使用它的命令内，
核实来源后重新输入。宿主按包规范路径、完整命令 ID、清单、入口与依赖清单的内容摘要及别名在
QtKeychain 中定位凭据。移动目录或更改上述内容后需要重新绑定，不迁移或删除原账户。
摘要不是代码签名，不涵盖间接导入的模块、解释器及实际安装的依赖。

## 进程与日志

- 两阶段只继承必要的系统路径、用户目录、临时目录、语言、虚拟环境和证书路径等基础变量。
  不再从父进程自动转发自定义变量或 `PYTHONPATH`。解释器和额外参数由用户配置，两阶段共用。
- 自动安装默认关闭。开启时，在独立临时工作目录执行 `python -I -m pip install -r <绝对路径>`，
  不传脚本环境、钥匙串值或任务文件。不要依赖当前目录的相对路径、用户级 pip 或在镜像 URL 中嵌入凭据。
  建议配置专用虚拟环境，安装仍会修改所选 Python 环境。
- 脚本启动前复核包摘要，通过后才在新的临时目录写入任务输入。脚本工作目录为包目录。
  日志不显示启动参数，安装过程与注入密钥的脚本仅显示阶段和状态，不采集原始 stdout/stderr。
  脚本仍必须保证日志、报告、JSON、工程和配置不含密钥。

独立进程是故障隔离，不是操作系统安全沙箱；只运行可信脚本。
SDK 不提供写 TXT/图片的接口，但无法阻止用户安装的任意 Python 代码绕开接口访问磁盘和网络。

## 验证

```bash
python scripts/test_automation_sdk.py
python scripts/devtool.py automation-validate
cmake --build --preset linux-debug
ctest --preset linux-debug --output-on-failure
```

`AutomationProtocolTests` 覆盖严格协议、范围和真实 Python SDK → C++ 提交 → 撤销/重做；
`AutomationTaskTests` 覆盖并发依赖、身份和会话失效。未来的持续通信/profile 设计仍见
[API 边界](automation-api-boundaries.md)，其示例不是本版本已经提供的 SDK 接口。
