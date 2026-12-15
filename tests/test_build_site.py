import html
import re
import sys
import unittest
from pathlib import Path


ROOT = Path(__file__).resolve().parents[1]
sys.path.insert(0, str(ROOT / "scripts"))

from build_site import BOM_COMPONENTS, INLINE_SCRIPT_ASSETS, transform_index


class BuildSiteTests(unittest.TestCase):
    @classmethod
    def setUpClass(cls):
        cls.source = (ROOT / "index.html").read_bytes().decode("utf-8")
        cls.generated, cls.assets = transform_index(cls.source)

    def test_generated_index_is_substantially_smaller(self):
        source_bytes = len(self.source.encode("utf-8"))
        generated_bytes = len(self.generated.encode("utf-8"))
        self.assertLess(generated_bytes, source_bytes / 2)

    def test_css_and_scripts_are_externalized_without_changing_content_or_order(self):
        original_style = re.search(
            r"<style\b[^>]*>(.*?)</style\s*>", self.source, re.IGNORECASE | re.DOTALL
        ).group(1)
        self.assertEqual(self.assets["assets/site.css"], original_style.encode("utf-8"))

        original_scripts = [
            match.group("body")
            for match in re.finditer(
                r"<script\b(?P<attrs>[^>]*)>(?P<body>.*?)</script\s*>",
                self.source,
                re.IGNORECASE | re.DOTALL,
            )
            if not re.search(r"(?<![\w:-])src\s*=", match.group("attrs"), re.IGNORECASE)
        ]
        self.assertEqual(len(original_scripts), len(INLINE_SCRIPT_ASSETS))
        for asset_path, script in zip(INLINE_SCRIPT_ASSETS, original_scripts):
            self.assertEqual(self.assets[asset_path], script.encode("utf-8"))
            self.assertIn(f'<script src="{asset_path}"></script>', self.generated)

        self.assertLess(
            self.generated.index('<script src="assets/site.js"></script>'),
            self.generated.index("https://cdn.jsdelivr.net/npm/three@0.128.0/"),
        )
        self.assertLess(
            self.generated.index(
                "https://cdn.jsdelivr.net/npm/three@0.128.0/examples/js/loaders/STLLoader.js"
            ),
            self.generated.index('<script src="assets/ti-model-data.js"></script>'),
        )
        self.assertLess(
            self.generated.index('<script src="assets/ti-model-data.js"></script>'),
            self.generated.index('<script src="assets/ti-model-viewer.js"></script>'),
        )

    def test_bom_srcdocs_are_replaced_by_same_origin_loaders(self):
        source_iframes = list(re.finditer(r"<iframe\b", self.source, re.IGNORECASE))
        generated_iframes = list(re.finditer(r"<iframe\b", self.generated, re.IGNORECASE))
        self.assertEqual(len(source_iframes), len(BOM_COMPONENTS))
        self.assertEqual(len(generated_iframes), len(BOM_COMPONENTS))

        for iframe_match, component_path in zip(generated_iframes, BOM_COMPONENTS):
            tag_start = iframe_match.start()
            quote = None
            tag_end = None
            for position in range(tag_start, len(self.generated)):
                char = self.generated[position]
                if quote:
                    if char == quote:
                        quote = None
                elif char in ("'", '"'):
                    quote = char
                elif char == ">":
                    tag_end = position + 1
                    break
            self.assertIsNotNone(tag_end)
            tag = self.generated[tag_start:tag_end]
            srcdoc = re.search(r'srcdoc="(.*?)"', tag, re.IGNORECASE | re.DOTALL)
            self.assertIsNotNone(srcdoc)
            loader_markup = html.unescape(srcdoc.group(1))
            self.assertIn('src="assets/iframe-component-loader.js"', loader_markup)
            self.assertIn(f'data-component="{component_path}"', loader_markup)
            component_file = ROOT / Path(component_path)
            self.assertTrue(component_file.is_file())
            self.assertLess(len(loader_markup), 200)

        self.assertEqual(
            self.assets["assets/iframe-component-loader.js"],
            (ROOT / "assets/iframe-component-loader.js").read_bytes(),
        )


if __name__ == "__main__":
    unittest.main()
