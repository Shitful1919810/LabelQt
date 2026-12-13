import json
import pathlib
import sys
import tempfile
import unittest
from uuid import uuid4

from devtool import validate_manifest

sys.path.insert(0, str(pathlib.Path(__file__).parent / "official" / "sdk"))
from labelqt_task import Task

SDK = pathlib.Path(__file__).resolve().parents[1] / "sdk"
sys.path.insert(0, str(SDK))
from labelqt.cli import test_command as run_fixture, validate


class CommandTests(unittest.TestCase):
    examples = SDK / "examples"
    package = examples / "text-tools"

    def setUp(self):
        self.fixture = json.loads((self.examples / "fixture.json").read_bytes())
        self.commands = validate(self.package)

    def test_examples(self):
        normalize = self.commands["normalize"]
        result = run_fixture(self.package, normalize, self.fixture)
        self.assertEqual([row["text"] for row in result["changes"]], ["  第一行\n第二行", "第 2 页"])
        self.assertEqual(result["diagnostics"], [])
        result = run_fixture(self.package, self.commands["empty"], self.fixture)
        self.assertEqual(result["changes"], [])
        self.assertEqual(result["diagnostics"][0]["code"], "empty_text")
        with self.assertRaises(ValueError):
            run_fixture(self.package, normalize | {"propose": []}, self.fixture)
        with self.assertRaises(ValueError):
            run_fixture(self.package, normalize, self.fixture | {"parameters": {"trimFullWidth": 1}})

    def test_structure_examples_and_permissions(self):
        package = self.examples / "group-tools"
        fixture = json.loads((package / "fixture.json").read_bytes())
        commands = validate(package)
        result = run_fixture(package, commands["organize"], fixture)
        group = result["structure"]["createGroups"][0]["ref"]
        self.assertEqual([row["groupId"] for row in result["changes"]], [group] * 3)
        self.assertEqual(result["structure"]["labelOrders"][0]["labels"],
                         [row["labelId"] for row in reversed(result["changes"][:2])])
        merged = run_fixture(package, commands["merge"], fixture)
        self.assertEqual(len(merged["structure"]["removeGroups"]), 1)
        with self.assertRaises(ValueError):
            run_fixture(package, commands["organize"] | {"propose": ["label.group"]}, fixture)

    def test_structure_references_and_rejections(self):
        cmd = self.commands["normalize"] | {
            "read": ["label.group"], "targets": ["project"],
            "propose": ["group.create", "group.remove", "group.rename", "group.reorder",
                        "label.group", "label.create", "label.reorder"],
        }
        with tempfile.TemporaryDirectory() as root:
            package = pathlib.Path(root)
            entry = package / "tools.py"
            entry.write_text("""
def normalize(ctx):
    a, b = ctx.groups
    edit = ctx.edit
    edit.ensure_group("unused")
    new = edit.ensure_group("new")
    assert edit.ensure_group("new") == new
    edit.move_members(a, new)
    edit.rename_group(a, "old")
    edit.remove_group(b, fallback=new)
    edit.reorder_groups([new, a])
    first = ctx.targets.labels[0]
    edit.create_label(first.page, group=new, position=(0, 0), text="", before=first)
""", encoding="utf-8")
            result = run_fixture(package, cmd, self.fixture)
            structure = result["structure"]
            self.assertEqual([row["name"] for row in structure["createGroups"]], ["new"])
            self.assertEqual(structure["removeGroups"][0]["fallback"], structure["groupOrder"][0])
            self.assertEqual(structure["labelOrders"][0]["labels"][0], result["changes"][-1]["ref"])
            self.assertEqual(len(result["changes"]), 3)
            for op in ('reorder(ctx.targets.pages[0], [])', 'create_group("框内")',
                       'remove_group(a, fallback=a)', 'reorder_groups([a, a])', 'rename_group(b, "-")'):
                entry.write_text(f"def normalize(ctx):\n    a,b = ctx.groups\n    ctx.edit.{op}\n", encoding="utf-8")
                with self.assertRaises(ValueError):
                    run_fixture(package, cmd, self.fixture)

    def test_validate_does_not_import(self):
        with tempfile.TemporaryDirectory() as root:
            package = pathlib.Path(root)
            path = package / "script.json"
            entry = package / "tools.py"
            data = json.loads((self.package / path.name).read_bytes())
            data["commands"] = [self.commands["normalize"]]
            path.write_text(json.dumps(data), encoding="utf-8")
            entry.write_text("raise RuntimeError('imported')\ndef normalize(ctx): pass\n", encoding="utf-8")
            self.assertFalse(validate_manifest(path, package))
            entry.write_text("def normalize(ctx, extra): pass\n", encoding="utf-8")
            self.assertTrue(validate_manifest(path, package))
            entry.write_text("def normalize(ctx): pass\n", encoding="utf-8")
            for change in ({"read": ["metadata"]}, {"targets": []}, {"entry": "../tools:normalize"},
                           {"propose": ["label.create"]}, {"unknown": True}):
                data["commands"] = [self.commands["normalize"] | change]
                path.write_text(json.dumps(data), encoding="utf-8")
                self.assertTrue(validate_manifest(path, package))

    def test_typed_parameters_and_proposals(self):
        cmd = self.commands["normalize"] | {
            "parameters": [{"type": "group", "key": "group"}],
            "propose": ["label.text", "label.group", "label.position", "label.delete", "label.create"],
            "targets": ["project"],
        }
        with tempfile.TemporaryDirectory() as root:
            package = pathlib.Path(root)
            entry = package / "tools.py"
            entry.write_text("""
def normalize(ctx):
    group = ctx.params["group"]
    a, b, _ = ctx.targets.labels
    assert group.name == "框内" and a.group is None
    ctx.edit.set_text(a, "")
    ctx.edit.move(a, (0.25, 0.75))
    ctx.edit.set_group(a, group)
    ctx.edit.delete(b)
    ctx.edit.create_label(a.page, text="new", group=group, position=(0, 1))
""", encoding="utf-8")
            rows = run_fixture(package, cmd, self.fixture)["changes"]
            self.assertEqual(len(rows), 3)
            self.assertEqual(rows[0]["text"], "")
            self.assertEqual(rows[0]["groupId"], rows[2]["groupId"])
            self.assertTrue(rows[1]["deleted"])
            self.assertNotIn("labelId", rows[2])
            with entry.open("a", encoding="utf-8") as file:
                file.write('    ctx.edit.set_text(b, "bad")\n')
            with self.assertRaisesRegex(ValueError, "deletion"):
                run_fixture(package, cmd, self.fixture)


class ManifestTests(unittest.TestCase):
    def test_validate_bindings_and_write_only_fields(self):
        with tempfile.TemporaryDirectory() as root:
            package = pathlib.Path(root) / "sample"
            package.mkdir()
            path = package / "script.json"
            (package / "main.py").write_text("pass", encoding="utf-8")
            (package.parent / "outside.py").write_text("pass", encoding="utf-8")
            task = {"scope": "currentPage", "read": [], "write": ["text"], "allowBlindWrites": True}
            entry = {
                "name": "Sample", "id": "test", "entry": "main.py", "task": task,
                "parameters": [{"key": "password", "type": "secret", "secretKey": "key"}],
                "secrets": [{"key": "key", "environment": "TEST_TOKEN"}],
            }

            def validate(*commands):
                manifest = {"apiVersion": 2, "name": "Tools", "scripts": commands}
                path.write_text(json.dumps(manifest), encoding="utf-8")
                return validate_manifest(path, package.parent)

            self.assertFalse(validate(entry))
            self.assertTrue(validate(entry, entry))
            for change in (
                {"task": dict(task, allowBlindWrites=False)}, {"task": dict(task, scope=[])},
                {"id": "bad:id"}, {"entry": "../outside.py"}, {"entry": str(package / "main.py")},
                {"environment": {"test_token": "collision"}}, {"parameters": None}, {"secrets": []},
                {"parameters": [{"type": "secret", "key": "key", "default": "not-allowed"}]},
                {"secrets": [{"key": "key", "environment": "bad=name"}]},
            ):
                with self.subTest(change=change):
                    self.assertTrue(validate(entry | change))


class TaskTests(unittest.TestCase):
    def setUp(self):
        self.directory = tempfile.TemporaryDirectory()
        self.addCleanup(self.directory.cleanup)
        self.output = pathlib.Path(self.directory.name) / "result.json"
        page_id, label_id, group_id = (str(uuid4()) for _ in range(3))
        self.payload = {
            "apiVersion": 2, "taskId": str(uuid4()), "sessionId": str(uuid4()),
            "projectId": str(uuid4()), "revision": "9007199254740993", "parameters": {},
            "selection": {}, "metadata": [], "groups": {group_id: "dialog"},
            "pages": [{"id": page_id}],
            "labels": [{"id": label_id, "pageId": page_id, "deleted": False, "text": "Original"}],
        }
        self.task = Task(self.payload, self.output)

    def test_native_ids_and_merged_fields(self):
        label = self.task.active_labels[0]
        self.task.update(label, text="New")
        self.task.update(label, position=(0.2, 0.3))
        self.task.finish(quiet=True)
        data = json.loads(self.output.read_text())
        self.assertNotIn("operations", data)
        self.assertEqual(data["taskId"], self.payload["taskId"])
        self.assertEqual(len(data["changes"]), 1)
        self.assertEqual(data["changes"][0]["labelId"], label.id)
        self.assertEqual(data["changes"][0]["position"], {"x": 0.2, "y": 0.3})
        self.assertEqual(label.text, "Original")
        self.assertEqual(self.task.revision, 9007199254740993)

    def test_invalid_fields_do_not_change_proposal(self):
        label = self.task.active_labels[0]
        for fields in ({"text": None}, {"position": (float("nan"), 0)}, {"position": (0, 2)},
                       {"group_id": ""}, {"deleted": 1}, {"typo": "oops"}, {}):
            with self.assertRaises(ValueError):
                self.task.update(label, **fields)
        self.task.finish()
        self.assertEqual(json.loads(self.output.read_text())["changes"], [])

    def test_one_shot_and_immutable_snapshot(self):
        with self.assertRaises(TypeError):
            self.task.parameters["test"] = "x"
        self.task.finish()
        with self.assertRaises(RuntimeError):
            self.task.finish()
        with self.assertRaises(RuntimeError):
            self.task.update(self.task.labels[0], text="x")

    def test_creation_has_no_fabricated_label_id(self):
        self.task.create(self.task.pages[0], text="", group_id=next(iter(self.task.groups)), position=(0, 1))
        self.task.finish()
        change = json.loads(self.output.read_text())["changes"][0]
        self.assertNotIn("labelId", change)
        self.assertEqual(change["text"], "")

    def test_legacy_version_rejected(self):
        self.payload["apiVersion"] = 1
        with self.assertRaises(ValueError):
            Task(self.payload, self.output)


if __name__ == "__main__":
    unittest.main()
