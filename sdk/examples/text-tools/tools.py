from labelqt import CommandContext


def normalize(ctx: CommandContext) -> None:
    spaces = " \t\u3000" if ctx.params["trimFullWidth"] else " \t"
    for label in ctx.targets.labels:
        if label.text is None:
            raise ValueError("Missing label.text permission")
        new = "\n".join(line.rstrip(spaces) for line in label.text.split("\n"))
        if new != label.text:
            ctx.edit.set_text(label, new)


def empty(ctx: CommandContext) -> None:
    for label in ctx.targets.labels:
        if label.text is not None and not label.text.strip():
            ctx.report.warning(label, code="empty_text", message="空标签")
