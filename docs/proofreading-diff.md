# 校对差异算法说明

本文说明 LabelQt 当前校对差异和工程对比功能使用的 diff 逻辑。这个功能服务于校对人员快速查看文本工程发生了哪些变化，不是严格的版本控制或三方合并系统。

## 目标

校对人员通常会像翻译一样直接编辑工程：修改文本、增删 label、调整 label 顺序、移动 marker 或改类别。因此 diff 系统需要回答几个问题：

- 哪些 label 是新增或删除。
- 哪些 label 的文本、类别或 marker 坐标发生变化。
- 哪些 label 只是页内顺序移动。
- 内部校对轮次和外部“与另一个工程对比”应使用同一套判断逻辑。

LabelQt 在可信的同一工程身份谱系内优先按页面与 Label UUID 比较，并用页面的 Label 身份代次判断
能否信任对象对应关系。外部改写使身份失效时保留原序列算法回退，不能凭序号恢复批注。
轮次、完成稿及批注生命周期见 [校对轮次](proofreading-rounds.md)，身份基础见 [自动化基础契约](automation-foundation.md)。

## 模块职责

- `ReviewRoundService` / `ReviewRoundEditService`：轮次快照、批注、结果组合，以及版本约束的提交与撤销。
- `ReviewMetadataService`：旧基线的读取和比较服务使用的轻量 label 快照。新轮次快照另由 `ReviewRoundService` 保存。
- `ProjectComparisonService`：负责按页组织比较，把当前工程和基线快照转换为每页的 label 快照列表，然后把页内匹配交给 `LabelSequenceDiffService`。
- `LabelSequenceDiffService`：只负责一页内的 label 序列对齐，输出旧 label 和新 label 的对应关系，以及新增、删除和移动信息。
- `TextDiffService`：只负责单个已匹配 label 的文本内部差异切分。它使用 `diff-match-patch`，失败时退化为整段删除/插入，不能把异常抛到 UI 层。
- `TextDiffHtmlRenderer`：把 `TextDiffService` 的结构化结果渲染为可嵌入对话框或报告的 HTML 片段。
- `ProofreadReportService`：生成校对 HTML/PDF 报告，不弹文件选择窗口或读取 UI 状态。报告按左右页面配对分组，双图展示 marker；轮次使用原译稿与校对稿，外部比较使用“当前工程 / 目标工程”。HTML 图像内嵌 base64，同路径只嵌入一次；PDF 原生分页并按图片对释放预览资源。页面级或失联批注不生成无依据的 marker，同名删除页和新增页不能混为同一配对。共享内容及事务边界见 [报告设计](proofreading-reports.md)。
- `ProofreadChangesDialog`：展示 `ReviewChange`，接收服务层的完整比较计划；人工配对调用同一计划，不能由 UI 从差异行反推页面关系。预览标签直接取左右快照。

这个边界很重要：UI 不应该知道 label 如何匹配，编辑控制器也不应该承担 diff 逻辑。

## 对比流程

无论是内部修订对比还是外部工程对比，最终都走同一条路径：

1. 构造基线快照。
   - 内部校对：读取 `proofreading.before`；进行中与当前正文比较，完成后与冻结的 `after` 比较。旧 `review` 可迁入。
   - 外部工程对比：临时把当前打开的工程捕获成基线快照，把用户选择的工程视为目标工程。
2. `ProjectComparisonService` 建立页面匹配。
   - 同一工程的页面优先按 UUID 匹配，不因重命名丢失对应关系。
   - 外部工程对比优先按规范化文件名匹配，例如不同目录下的 `001.png` 视为同一页。
   - 文件名无法匹配的剩余页面，会尝试读取两边图片路径并用低分辨率灰度指纹匹配。指纹只用于建立页对应关系，不参与 label 文本 diff。
   - 如果文件名和图片指纹都无法匹配足够多页面，但两个工程页数相同，UI 会询问是否改为按当前页序一一匹配。
3. 对每一页分别生成：
   - baseline labels：基线中的非删除 label 快照。
   - current labels：当前工程中的非删除 label 快照。
4. 身份代次相同的可信页面调用 `diffByIdentity()`；否则调用原启发式序列比较。插入/删除导致的序号平移不视为 ID 匹配中的顺序变化。
5. 把对应关系转换为 `ReviewChange`：
   - 旧无新有：`Added`
   - 旧有新无：`Deleted`
   - 旧有新有：`Modified`
6. 对 `Modified` 再判断：
   - 文本不同：`textChanged`
   - 类别不同：`groupChanged`
   - marker 坐标不同：`positionChanged`
   - 被序列算法判定为移动：`orderChanged`

没有变化的匹配项不进入纯差异列表；轮次展示再合入批注，允许 `Comment` 项表示没有正文变化的意见。

页面匹配只决定“哪两页参与 diff”。预览图片路径仍分别来自两个工程各自的 `ImageEntry::path`；也就是说原稿和校对稿放在不同目录时，左右预览会各自读取各自目录下的图源。只有某一侧图片缺失时，预览才会退回使用另一侧可用图片。

## 页面匹配与图片指纹

外部工程对比时，页面匹配由 `ProjectComparisonService` 完成。它不直接比较完整图片，也不会修改两个工程的页序。

当前策略分三层：

1. **规范化文件名匹配**
   - 对 `ImageEntry::name` 取 `QFileInfo(name).fileName()`。
   - 不同目录下的同名文件会视为同一页，例如 `draft/001.png` 与 `proofread/001.png`。
   - 同一工程内如果规范化文件名重复，该名字会视为歧义项，不参与自动同名匹配。

2. **图片指纹匹配**
   - 只处理第一步剩下的未匹配页面。
   - 分别读取 baseline/current 两边 `ImageEntry::path` 指向的图片，因此原稿和校对稿可以在不同目录。
   - 读取失败的图片不参与指纹匹配，后续会退化到新增/删除或按页序 fallback。
   - 指纹生成方式：
     - 使用 `QImageReader` 读取图片并启用 `autoTransform`。
     - 先通过 `QImageReader::size()` 记录原始尺寸，再用 `setScaledSize()` 只解码指纹所需的小缩略图，避免为了匹配页面而完整读入大图。
     - 转成灰度图。
     - 解码为 `32x16` 的低分辨率缩略图。
     - 计算 512 个像素的平均灰度。
     - 每个像素是否大于等于平均值形成一位，最终得到 512-bit average hash。
     - 指纹结果按图片路径、文件大小和修改时间保存在进程级、有容量上限的线程安全 LRU 缓存中；重复比较不会反复读取同一张未变化的图片，也不会让缓存无限增长。
   - 自动匹配要求：
     - 两张图原始尺寸相同。
     - 两个 hash 的 Hamming 距离不超过当前阈值。
   - 这个 hash 只用于识别“这两张图是不是同一页”，不参与 label 文本、坐标或类别的差异判定。

3. **按页序 fallback**
   - 如果文件名和图片指纹仍无法匹配足够多页面，且两个工程页数相同，UI 会询问是否按当前页序一一匹配。
   - 这是最后兜底，适合文件名和图片读取都不可用但用户确认两份工程页序一致的场景。

这种顺序能处理常见的三类工程：

- 两份工程在不同目录，但图片文件名一致。
- 图片文件名不同，甚至页序被调整过，但图源本身相同。
- 自动匹配不足时，由用户明确选择是否信任页序。

外部工程对比会先生成一个 `ProjectComparisonPlan`。这个 plan 保存基线快照、页面配对结果和自动匹配数量，后续询问是否按页序 fallback、生成 diff 结果都会复用同一份计划。不要在 UI 层分别调用多个路径重复做页面匹配或图片指纹读取。

## 页内序列对齐算法

`LabelSequenceDiffService` 的输入是同一页的新旧 label 快照列表。算法分三步。

### 1. 保序精确文本对齐

第一阶段类似 LCS / vimdiff 的行序列对齐，但只允许“归一化文本相同”的 label 进入保序对齐。

归一化目前使用 `QString::simplified()`，主要忽略多余空白差异。

这一步的目的不是发现所有修改，而是找到“顺序基本没变、文本相同”的稳定骨架。这样当某个 label 插入或移动时，后面的未修改 label 不会因为序号变化而被全部误报。

### 2. 未匹配项二次配对

第一阶段结束后，仍未匹配的新旧 label 会进入二次配对。配对使用一个启发式分数：

- 文本完全相同：高分。
- 文本相似：按字符 LCS 相似度给分，并按较短文本长度乘以置信系数。文本越短，单个相同字符越可能只是巧合，因此相似度权重越低。
- 类别相同：少量加分。
- marker 坐标接近：使用快速衰减的平滑函数加分。坐标完全重合或只有小幅移动时会给较高权重，即使短文本被大幅改写，也优先视为同一个 label；距离继续拉开后分数会快速下降，避免把只是大致在同一区域的不同 label 误配。
- 原序号相同：少量加分。
- 原序号距离较远：少量扣分。

分数超过阈值的最佳候选会被配成同一个 label。若旧序号和新序号不同，这个匹配会标记为 `moved`。

这一步用于识别两类情况：

- 文本相同但位置变了：通常是页内顺序移动。
- 文本变化但仍然明显对应：通常是校对修改。

### 3. 剩余项作为新增/删除

二次配对后仍未匹配的旧 label 视为删除，仍未匹配的新 label 视为新增。

## 身份匹配与回退

稳定 ID 的生命周期已由核心层统一维护，但不能直接替代跨工程校对的匹配算法：

- 不同来源工程可能独立生成 ID，不能把 ID 不同直接判作删除和新增。
- 新增、粘贴和合并生成新身份，内容仍可能需要与已有稿件配对。
- 外部工具可能丢弃身份元数据，或改写正文使旧身份映射失效。

因此只有同一工程、页面身份对应且 `labelIdentityGeneration` 相同，才采用 Label UUID 精确配对。
内部正常编辑不会更换代次；外部正文与保存签名不符时生成新代次，比较转为推测，批注仍保留原始身份。
`diffByIdentity()` 用相对顺序的反转判定移动，避免因增删导致整页后续 Label 都被标成移动。

## 已知边界

这个算法不是完美对象追踪，以下情况可能退化：

- 同一页存在大量重复短文本，例如多个“啊”“嗯”“！”。
- 校对同时大幅改写文本、移动顺序、移动 marker。
- 新旧工程本身完全不相关。
- 外部工具重排页面或重排 label 后，又同时重写大量文本。

退化时，LabelQt 可能把某些变化显示为新增/删除或粗粒度修改。要求是不能崩溃，不能阻塞用户继续查看和编辑。

## 后续调整原则

- 改页面匹配策略时优先修改 `ProjectComparisonService`，不要把页面身份判断散落到 UI。
- 改页内 label 匹配策略时优先修改 `LabelSequenceDiffService`，不要把 label 匹配条件散落到 UI 或 `ProjectComparisonService`。
- 新增 diff 展示字段时，先扩展 `ReviewChange`，再让对话框展示。
- 单个 label 的文本内部切分仍由 `TextDiffService` 处理，HTML 展示由 `TextDiffHtmlRenderer` 处理，不要把文本 diff、HTML 生成和 label 序列 diff 混在一起。
- `TextDiffHtmlRenderer` 将真实换行渲染为内嵌 PNG 回车箭头后再换行；灰/绿/红分别表示未变/新增/删除。
  图标不依赖系统的 `↵` 字形，Qt Quick、Widgets、HTML/PDF 共用，避免 Android 缺字方框。
  图片以 data URL 内嵌，无外部文件或网络依赖；每种状态只生成一次，可供并发报告任务复用。
- 校对报告导出逻辑应继续放在 `ProofreadReportService`，对话框只负责收集保存路径和本地化文案。报告图像压缩和内嵌策略属于服务层，不应散落到 UI。
- 身份与代次由 `ProjectIdentityService` 管理，校对服务不另建身份系统。

## 变更筛选与摘要分类

校对变更窗口可以同时按页面、变更类型和摘要项过滤。三个过滤条件取交集；导出 HTML/PDF 校对报告时只导出当前过滤后仍可见的变更。

摘要项由 `ReviewChangeClassifier` 统一计算，UI 表格和 `ProofreadReportService` 不应各自重新判断：

- `文本`：文本变更中出现非空白、非标点字符的新增或删除。
- `格式`：文本变更只涉及或同时涉及空白字符、换行、半角/全角标点等格式性字符。
- `类别`：label group 发生变化。
- `标记`：marker 坐标发生变化。
- `顺序`：页内 label 顺序发生变化。

一条变更可以同时拥有多个摘要项，例如“文本、格式、标记”。当用户过滤摘要项时，只要一条变更包含任一选中的摘要项，就应显示。

## diff-match-patch 使用约定

LabelQt 短期继续使用 `diff-match-patch` 处理单个 label 内部的文本差异，但只能通过 `TextDiffService`
这一层访问。当前安全调用链是：

1. `diff_match_patch::diff_main(beforeText, afterText, false)`：禁用长文本行模式，避免库内部自行调用语义清理
2. 按偏好设置决定是否调用 `diff_match_patch::diff_cleanupSemantic(diffs)`
3. 把 `Diff` 转换成 `TextDiffChunk`
4. 校验每个 chunk 是有效 UTF-16 且能重新拼回修改前后的文本，避免拆开代理对后产生乱码
5. 如果 cleanup 后校验失败，则退回未经 cleanup 的 raw diff；如果 raw diff 也异常或无法还原，再退化为整段删除和整段新增

不要在 UI、HTML 导出或其他服务里直接 new `diff_match_patch`。这样做会让 diff 粒度、异常处理和
输入还原校验分散到多个地方，后续很容易再次引入崩溃。

`proofreading.textDiffCleanup` 控制文本 diff 的 cleanup 策略：

- `auto`：默认策略。统计修改前后文本中的非空白字符，如果 CJK 字符占比大于等于 30%，使用 raw diff；否则使用 semantic cleanup。这个策略适合中文、日文漫画文本和英文文本混用的场景。
- `semantic`：对非 CJK 文本使用 `diff_cleanupSemantic()`。英文等空格分词语言通常更易读；CJK 占比达到安全阈值时仍强制使用 raw diff，不能绕过内存安全保护。
- `raw`：强制只使用 `diff_main()` 原始结果。中文、日文通常更细，但英文可能更碎。

### 上游堆损坏与 Qt 6 适配

未经适配的 Qt/C++ 版在修改 QList 后继续使用旧元素指针。校对报告导出曾出现以下可复现的堆损坏：

- 先 diff `登顶所见绝美风景的代价是` → `登顶见到绝美风景的代价是`
- 再 diff 一段包含换行的中文长文本
- 如果中间调用 `diff_cleanupSemanticLossless()`，第一组结果就可能出现无法还原输入的片段，例如把共同部分错切成类似 `登顶` / 删除 `所` / 插入 `见到` / 相等 `到见...`
- 随后继续 diff 时会触发 `malloc(): unaligned tcache chunk detected` 一类堆损坏崩溃

子模块保持原样。CMake 在构建树中移除上游 merge、semantic 和 lossless 三个实现，
由 `cmake/DiffMatchPatchCleanup.cpp` 提供按索引处理的 Qt 6 版本；不跨结构变化保留指针，
merge 迭代至稳定。升级子模块须检查替换边界，在 ASan/UBSan 下运行 `DiffCleanupTests`
的上游用例、中文复现和随机双向还原测试。没有审查未使用的 patch、match、efficiency 接口，不能据此开放调用。

注意：这个 Qt/C++ port 的 `diff_cleanupSemantic()` 内部也会调用 `diff_cleanupSemanticLossless()`。因此 LabelQt
只在判定为非 CJK 文本时调用 semantic cleanup；该安全门不允许被偏好设置绕过。调用后还必须再次校验输出是否能还原输入。

如果未来需要替换 diff 引擎，应满足这些约束：

- `TextDiffService` 的公开接口保持不变，避免 UI 和报告导出跟具体库耦合。
- 新实现必须保证 diff chunk 能还原修改前和修改后文本。
- 必须保留覆盖中文短句、换行差异、长段落和无关文本的测试。
- 第三方库许可证需要写入 `THIRD_PARTY_NOTICES.md`，并在 CMake 中保持动态/静态构建一致。
