from __future__ import annotations

import tempfile
import unittest
import zipfile
from pathlib import Path

from cppux_build.paths import expand
from cppux_build.loader import deep_merge
from cppux_build.schema import validate_schema
from cppux_build.errors import Report, CppuxError
from cppux_build.validate import validate_semantic
from cppux_build.state import validate as validate_state
from cppux_build.cli import build_parser
from cppux_build.codegen import cpp_identifier, emit_app
from cppux_build.acquire import _extract


class RegressionTests(unittest.TestCase):
    def test_by_name_merge_retains_new_items_and_merges_existing(self):
        result = deep_merge(
            {"items": [{"name": "existing", "a": 1}]},
            {"items": [{"name": "existing", "b": 2}, {"name": "new", "c": 3}]},
            "by_name",
        )
        self.assertEqual(result["items"], [
            {"name": "existing", "a": 1, "b": 2},
            {"name": "new", "c": 3},
        ])

    def test_tilde_is_expanded_only_at_path_start(self):
        base = Path("/tmp/project")
        self.assertEqual(expand("assets/~backup", base), base / "assets/~backup")
        self.assertEqual(expand("~/demo", base), Path.home() / "demo")

    def test_schema_ignores_loader_private_metadata(self):
        doc = {
            "apiVersion": "cppux/v1", "kind": "full_desktop",
            "metadata": {"name": "demo"}, "scripts": [],
            "target": {"arch": "x86_64"},
            "__base__": "/tmp", "__file__": "/tmp/demo.yaml",
        }
        report = Report()
        validate_schema(doc, report)
        self.assertFalse(report.errors, [str(e) for e in report.errors])
        doc["__unrecognized__"] = True
        report = Report()
        validate_schema(doc, report)
        self.assertTrue(report.errors)

    def test_default_arch_is_used_when_argparse_arch_is_none(self):
        report = Report()
        validate_semantic({"target": {}, "kind": "full_desktop"}, report, None)
        self.assertFalse(any(d.code == "E220" for d in report.errors))

    def test_invalid_security_iterations_are_diagnostic_not_typeerror(self):
        report = Report()
        validate_state({"security": {"iterations": "many"}}, report)
        self.assertTrue(any(d.code == "E156" for d in report.errors))

    def test_cli_defaults_defer_to_definition(self):
        parser = build_parser()
        package = parser.parse_args(["package", "demo.yaml"])
        image = parser.parse_args(["image", "demo.yaml"])
        self.assertIsNone(package.format)
        self.assertIsNone(image.boot_mode)
        self.assertIsNone(image.media)
        self.assertIsNone(image.image_mode)
        self.assertIsNone(image.bootloader)

    def test_generated_cpp_namespace_uses_safe_identifier(self):
        self.assertEqual(cpp_identifier("my-app.demo"), "my_app_demo")
        with tempfile.TemporaryDirectory() as td:
            out = Path(td)
            emit_app("demo", out, "aot", ["my-app"], [])
            generated = (out / "app.cpp").read_text()
            self.assertIn("cppux_gen::my_app::register_handlers", generated)

    def test_archive_traversal_is_rejected(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            archive = root / "bad.zip"
            with zipfile.ZipFile(archive, "w") as z:
                z.writestr("../escape.txt", "owned")
            with self.assertRaises(CppuxError):
                _extract(archive, root / "out")
            self.assertFalse((root / "escape.txt").exists())

    def test_archive_symlinks_are_rejected(self):
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            archive = root / "link.zip"
            info = zipfile.ZipInfo("link")
            info.create_system = 3
            info.external_attr = (0o120777 << 16)
            with zipfile.ZipFile(archive, "w") as z:
                z.writestr(info, "../../outside")
            with self.assertRaises(CppuxError):
                _extract(archive, root / "out")


    def test_cppux_library_is_found_in_multiconfig_release_directory(self):
        import tempfile
        from pathlib import Path
        from cppux_build.build import _find_cppux_library
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            release = root / "Release"
            release.mkdir()
            artifact = release / "libcppux.a"
            artifact.write_bytes(b"archive")
            self.assertEqual(_find_cppux_library(root, "linux"), artifact)

    def test_cppux_windows_import_library_is_found(self):
        import tempfile
        from pathlib import Path
        from cppux_build.build import _find_cppux_library
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            release = root / "Release"
            release.mkdir()
            artifact = release / "cppux.lib"
            artifact.write_bytes(b"archive")
            self.assertEqual(_find_cppux_library(root, "windows"), artifact)

