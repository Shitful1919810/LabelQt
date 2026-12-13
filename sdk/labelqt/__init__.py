"""LabelQt command API. All edits are local proposals until the user applies them."""
from __future__ import annotations

import math
from dataclasses import dataclass
from types import MappingProxyType
from typing import Any, Mapping
from uuid import UUID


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


class Edit:
    def __init__(self) -> None:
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

    def create_label(self, page: Page, *, text: str, group: Group, position: tuple[float, float]) -> None:
        self._changes.append({"pageId": str(page.id), "text": _text(text),
                              "groupId": str(group.id), "position": _position(position)})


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
        return cls(targets, tuple(groups.values()), MappingProxyType(params), Edit(), Report())
