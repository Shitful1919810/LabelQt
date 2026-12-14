import io
import unittest
from contextlib import redirect_stdout

import devtool


class ModuleMapTests(unittest.TestCase):
    def output(self, *args):
        options = devtool.build_parser().parse_args(["module-map", *args])
        with redirect_stdout(io.StringIO()) as stream:
            self.assertEqual(options.func(options), 0)
        return stream.getvalue()

    def test_index_and_topic_lookup(self):
        index = self.output()
        self.assertNotIn("Files:", index)
        details = self.output("--all")
        for topic in devtool.MODULE_TOPICS:
            with self.subTest(topic=topic.name):
                self.assertIn(topic.name, index)
                self.assertIn(f"[{topic.name}]", details)
                self.assertEqual(self.output(topic.name).count("Files:"), 1)

    def test_keywords_precede_substring_search(self):
        self.assertEqual(self.output("图校"), self.output("image-review"))
        self.assertEqual(self.output("proofread"), self.output("proofread-diff"))
        self.assertIn("[image-canvas]", self.output("ImagePageViewController"))
        for keyword, topics in (("zip", ("android", "release")), ("report", ("image-review", "proofread-diff"))):
            output = self.output(keyword)
            for name in topics:
                self.assertIn(f"[{name}]", output)

    def test_routes_resolve(self):
        root = devtool.repo_root()
        for topic in devtool.MODULE_TOPICS:
            for pattern in topic.files + topic.docs:
                with self.subTest(topic=topic.name, path=pattern):
                    self.assertTrue(any(root.glob(pattern)), pattern)


if __name__ == "__main__":
    unittest.main()
