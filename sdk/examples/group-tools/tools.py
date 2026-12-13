from collections import defaultdict

from labelqt import CommandContext, Group, Label, Page


def organize(ctx: CommandContext) -> None:
    name = ctx.params["name"]
    assert isinstance(name, str)
    group = ctx.edit.ensure_group(name)
    pages: dict[Page, list[Label]] = defaultdict(list)
    for label in ctx.targets.labels:
        if label.group != group:
            ctx.edit.set_group(label, group)
        pages[label.page].append(label)
    for page, labels in pages.items():
        ordered = sorted(labels, key=lambda label: label.position[1] if label.position else 0)
        if ordered != labels:
            ctx.edit.reorder(page, ordered)


def merge(ctx: CommandContext) -> None:
    source, target = ctx.params["source"], ctx.params["target"]
    assert isinstance(source, Group) and isinstance(target, Group)
    if source == target:
        raise ValueError("请选择两个不同的分组")
    ctx.edit.remove_group(source, fallback=target)
