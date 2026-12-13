"""LabelQt command API. All edits are local proposals until the user applies them."""
from __future__ import annotations

import math
from dataclasses import dataclass
from types import MappingProxyType
from typing import Any, Iterable, Mapping
from uuid import UUID, uuid4


@dataclass(frozen=True)
class Group:
    id: UUID
    name: str


@dataclass(frozen=True)
class Page:
    id: UUID


@dataclass(frozen=True)
class Label:
    id: UUID
    page: Page
    text: str | None
    position: tuple[float, float] | None
    group: Group | None


@dataclass(frozen=True)
class Targets:
    pages: tuple[Page, ...]
    labels: tuple[Label, ...]
    groups: tuple[Group, ...]


def _position(value: tuple[float, float]) -> dict[str, float]:
    x, y = value
    if not all(type(v) in (float, int) and math.isfinite(v) and 0 <= v <= 1 for v in (x, y)):
        raise ValueError("Expected normalized coordinates")
    return {"x": x, "y": y}


def _text(value: str) -> str:
    if not isinstance(value, str) or "\0" in value:
        raise ValueError("Expected a text string without NUL")
    value.encode("utf-8")
    return value


@dataclass(frozen=True)
class NewLabel:
    """A plan-local reference for insertion and ordering, not a document ID."""
    id: UUID
    page: Page


def _name(value: str) -> str:
    if (not _text(value) or value.strip() != value or value == "-" or "\n" in value or "\r" in value
            or len(value.encode("utf-16-le")) > 512):
        raise ValueError("Invalid group name")
    return value


class Edit:
    def __init__(self, targets: Targets, groups: tuple[Group, ...]) -> None:
        self._targets = targets
        self._groups = groups
        self._created: dict[UUID, Group] = {}
        self._implicit: set[UUID] = set()
        self._renamed: dict[UUID, str] = {}
        self._removed: dict[UUID, UUID] = {}
        self._group_order: list[UUID] | None = None
        self._sequences: dict[Page, list[UUID]] = {page: [] for page in targets.pages}
        for label in targets.labels:
            self._sequences[label.page].append(label.id)
        self._ordered: set[Page] = set()
        self._new: dict[UUID, dict[str, Any]] = {}
        self._changes: list[dict[str, Any]] = []
        self._updates: dict[UUID, dict[str, Any]] = {}

    def _update(self, label: Label, **values: Any) -> None:
        item = self._updates.get(label.id)
        if item is None:
            item = {"pageId": str(label.page.id), "labelId": str(label.id)}
            self._updates[label.id] = item
            self._changes.append(item)
        elif "deleted" in item or "deleted" in values:
            raise ValueError("A deletion cannot be combined with another edit")
        item.update(values)

    def set_text(self, label: Label, text: str) -> None:
        self._update(label, text=_text(text))

    def move(self, label: Label, position: tuple[float, float]) -> None:
        self._update(label, position=_position(position))

    def set_group(self, label: Label, group: Group) -> None:
        self._update(label, groupId=str(group.id))

    def delete(self, label: Label) -> None:
        self._update(label, deleted=True)

    def create_label(self, page: Page, *, text: str, group: Group, position: tuple[float, float],
                     before: Label | NewLabel | None = None) -> NewLabel:
        sequence = self._sequences[page]
        index = len(sequence) if before is None else sequence.index(before.id)
        item = {"pageId": str(page.id), "text": _text(text),
                "groupId": str(group.id), "position": _position(position)}
        ref = NewLabel(uuid4(), page)
        self._new[ref.id] = item
        self._changes.append(item)
        sequence.insert(index, ref.id)
        if before is not None:
            self._ordered.add(page)
        return ref

    def _live(self, page: Page) -> list[UUID]:
        return [key for key in self._sequences[page] if not self._updates.get(key, {}).get("deleted")]

    def reorder(self, page: Page, labels: Iterable[Label | NewLabel]) -> None:
        order = [label.id for label in labels]
        if sorted(order) != sorted(self._live(page)):
            raise ValueError("Expected each surviving target on this page exactly once")
        self._sequences[page] = order
        self._ordered.add(page)

    def create_group(self, name: str) -> Group:
        group = Group(uuid4(), _name(name))
        self._created[group.id] = group
        return group

    def ensure_group(self, name: str) -> Group:
        for group in (*self._groups, *self._created.values()):
            if group.id not in self._removed and self._renamed.get(group.id, group.name) == name:
                return group
        group = self.create_group(name)
        self._implicit.add(group.id)
        return group

    def rename_group(self, group: Group, name: str) -> None:
        if group not in self._groups or group.id in self._removed:
            raise ValueError("Expected a surviving original group")
        self._renamed[group.id] = _name(name)

    def move_members(self, source: Group, target: Group) -> None:
        """Move only matching snapshot targets, never hidden or out-of-range members."""
        for label in self._targets.labels:
            if label.group is None:
                raise ValueError("move_members requires label.group read access")
            if label.group == source and not self._updates.get(label.id, {}).get("deleted"):
                self.set_group(label, target)

    def remove_group(self, group: Group, *, fallback: Group) -> None:
        if group not in self._groups or group.id in self._removed or group.id in self._renamed:
            raise ValueError("Expected an unmodified original group")
        self._removed[group.id] = fallback.id

    def reorder_groups(self, groups: Iterable[Group]) -> None:
        self._group_order = [group.id for group in groups]

    def _structure(self) -> dict[str, Any]:
        used = {row["groupId"] for row in self._changes if "groupId" in row}
        used.update(map(str, self._removed.values()))
        used.update(map(str, self._group_order or []))
        created = [g for g in self._created.values() if g.id not in self._implicit or str(g.id) in used]
        final = {g.id: self._renamed.get(g.id, g.name) for g in (*self._groups, *created)
                 if g.id not in self._removed}
        if (len(final) != len(set(final.values())) or not used.issubset(map(str, final))
                or (self._groups and not final)):
            raise ValueError("Duplicate group name, invalid group or missing fallback")
        if self._group_order is not None and sorted(self._group_order) != sorted(final):
            raise ValueError("Expected all surviving groups exactly once")
        orders = []
        for page in self._targets.pages:
            if page not in self._ordered:
                continue
            sequence = self._live(page)
            if not sequence:
                continue
            for key in sequence:
                if key in self._new:
                    self._new[key]["ref"] = str(key)
            orders.append({"pageId": str(page.id), "labels": list(map(str, sequence))})
        fields = {
            "createGroups": [{"ref": str(g.id), "name": g.name} for g in created],
            "renameGroups": [{"id": str(key), "name": name} for key, name in self._renamed.items()],
            "removeGroups": [{"id": str(key), "fallback": str(dest)} for key, dest in self._removed.items()],
            "groupOrder": list(map(str, self._group_order or [])),
            "labelOrders": orders,
        }
        return {key: value for key, value in fields.items() if value}


class Report:
    def __init__(self) -> None:
        self._rows: list[dict[str, str]] = []

    def _add(self, level: str, label: Label, code: str, message: str) -> None:
        for value, maximum in ((code, 80), (message, 4096)):
            if not _text(value).strip() or len(value.encode("utf-16-le")) > maximum * 2:
                raise ValueError("Invalid diagnostic code or message")
        self._rows.append({"level": level, "pageId": str(label.page.id), "labelId": str(label.id),
                           "code": code, "message": message})

    def info(self, label: Label, *, code: str, message: str) -> None:
        self._add("info", label, code, message)

    def warning(self, label: Label, *, code: str, message: str) -> None:
        self._add("warning", label, code, message)

    def error(self, label: Label, *, code: str, message: str) -> None:
        self._add("error", label, code, message)


@dataclass(frozen=True)
class CommandContext:
    targets: Targets
    groups: tuple[Group, ...]
    params: Mapping[str, str | bool | int | Group]
    edit: Edit
    report: Report

    @classmethod
    def from_snapshot(cls, data: Mapping[str, Any]) -> CommandContext:
        if data.get("apiVersion") != 3:
            raise ValueError("Expected a v3 command snapshot")
        groups = {key: Group(UUID(key), data["groups"][key]) for key in data["groupOrder"]}
        pages = {p["id"]: Page(UUID(p["id"])) for p in data["pages"]}
        labels = []
        for row in data["labels"]:
            if row.get("deleted"):
                continue
            pos = row.get("position")
            labels.append(Label(UUID(row["id"]), pages[row["pageId"]], row.get("text"),
                                (pos["x"], pos["y"]) if pos else None,
                                groups[row["groupId"]] if "groupId" in row else None))
        params = dict(data["parameters"])
        for key in data["groupParameters"]:
            params[key] = groups[params[key]]
        targets = Targets(tuple(pages.values()), tuple(labels), tuple(groups[key] for key in data["targetGroups"]))
        return cls(targets, tuple(groups.values()), MappingProxyType(params), Edit(targets, tuple(groups.values())), Report())
