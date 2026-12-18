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

    def test_svg_paths_with_arcs_and_smooth_curves_parse(self):
        from cppux_build import material
        from cppux_build.assets import _svg_path, rasterize
        for name, path in material.FALLBACK.items():
            polys = _svg_path(f'<svg><path d="{path}"/></svg>')
            self.assertTrue(polys, name)
            self.assertTrue(all(len(poly) >= 3 for poly in polys), name)
            coverage = rasterize(polys, 16.0)
            self.assertEqual(len(coverage), 16 * 16)
            self.assertGreater(max(coverage), 0, name)

    def test_material_icons_do_not_require_a_material_tag(self):
        import tempfile
        from types import SimpleNamespace
        from cppux_build import assets
        spec = SimpleNamespace(name="icons", kind="material", source="material:rounded",
                               options={"sizes": [16.0]}, resolved=None)
        manifest = {"assets": [], "budget_bytes": 0}
        with tempfile.TemporaryDirectory() as td:
            res = Path(td) / "resources"
            for d in ("icons", "images", "sounds"):
                (res / d).mkdir(parents=True)
            assets._icons(spec, res, {"cache_dir": td, "material_offline": True}, manifest)
            self.assertEqual(manifest["assets"][0]["material_tag"], "v1.0.0")
            self.assertEqual(manifest["assets"][0]["sizes"], [16])

    def test_unsafe_component_names_are_rejected(self):
        report = Report()
        validate_semantic({"metadata": {"name": "../escape"}, "kind": "full_desktop",
                           "target": {}}, report, None)
        self.assertTrue(any(d.code == "E020" for d in report.errors))

    def test_package_requires_a_built_executable(self):
        import tempfile
        from cppux_build.package import make
        with tempfile.TemporaryDirectory() as td:
            out = Path(td)
            (out / "bin").mkdir()
            args = type("A", (), {"download": None, "arch": "x86_64"})()
            with self.assertRaises(CppuxError) as ctx:
                make("cxpkg", out, {"metadata": {"name": "demo"}, "kind": "full_desktop"},
                     args, None)
            self.assertEqual(ctx.exception.diag.code, "E900")

    def test_vm_bytecode_uses_resolved_import_specs(self):
        from cppux_build.cx.parser import parse
        from cppux_build.imports import collect
        from cppux_build.cx.compiler import compile_module
        st = parse('from "lib::ui" import ui\n', "test.cx")
        specs = {s.name: s for s in collect(st)}
        mod = compile_module("demo", st, specs)
        self.assertTrue(mod.imports)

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

    def test_runtime_root_wires_include_and_lib_subdirs(self):
        from cppux_build.build import apply_runtime_root
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            (root / "include").mkdir(); (root / "lib").mkdir()
            args = type("A", (), {"runtime_root": str(root),
                                  "include_path": [], "lib_path": []})()
            apply_runtime_root(args)
            self.assertIn(str(root / "include"), args.include_path)
            self.assertIn(str(root / "lib"), args.lib_path)

    def test_runtime_root_accepts_flat_tree(self):
        from cppux_build.build import apply_runtime_root
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            args = type("A", (), {"runtime_root": str(root),
                                  "include_path": [], "lib_path": []})()
            apply_runtime_root(args)
            self.assertIn(str(root), args.include_path)
            self.assertIn(str(root), args.lib_path)

    def test_runtime_root_missing_directory_is_e605(self):
        from cppux_build.build import apply_runtime_root
        args = type("A", (), {"runtime_root": "/nonexistent/runtime/root",
                              "include_path": [], "lib_path": []})()
        with self.assertRaises(CppuxError) as ctx:
            apply_runtime_root(args)
        self.assertEqual(ctx.exception.diag.code, "E605")

    def test_missing_runtime_headers_raises_e602(self):
        from cppux_build.build import check_runtime
        args = type("A", (), {"include_path": []})()
        with self.assertRaises(CppuxError) as ctx:
            check_runtime(args, "aot")
        self.assertEqual(ctx.exception.diag.code, "E602")
        self.assertIn("cppux_app.hpp", str(ctx.exception.diag.msg))

    def test_runtime_headers_present_passes(self):
        from cppux_build.build import check_runtime
        with tempfile.TemporaryDirectory() as td:
            root = Path(td)
            (root / "cppux").mkdir()
            (root / "cppux_app.hpp").write_text("// runtime\n")
            (root / "cppux" / "host.hpp").write_text("// runtime\n")
            args = type("A", (), {"include_path": [str(root)]})()
            check_runtime(args, "aot")
    def test_aot_emitter_uses_cx_namespace_for_script_helpers(self):
        from cppux_build.cx.parser import parse
        from cppux_build.cx.emitter import emit
        src = (
            'from "lib::ui" import ui\n'
            'on boot:\n'
            '    ui.toast(f"hi {ui.title}")\n'
            '    xs = [1, 2, 3]\n'
            '    for i in xs:\n'
            '        ui.set("a", i)\n'
        )
        st = parse(src, "test.cx")
        out = emit("demo", st, {}, False)
        self.assertIn("using cx::value;", out)
        self.assertIn("using cx::truthy;", out)
        self.assertIn("cx::method(", out)
        self.assertIn("cx::attr(", out)
        self.assertIn("cx::fmt(", out)
        self.assertIn("cx::items(", out)
        self.assertNotIn("cppux::value", out)
        self.assertNotIn("cppux::method", out)
        # The native application facade is not part of the scripting layer.
        self.assertIn("cppux::client_app&", out)

    def test_aot_emitter_uses_cx_for_async_and_errors(self):
        from cppux_build.cx.parser import parse
        from cppux_build.cx.emitter import emit
        src = (
            'from "lib::ui" import ui\n'
            'def load():\n'
            '    try:\n'
            '        r = await ui.fetch()\n'
            '    except as e:\n'
            '        ui.log(e)\n'
        )
        out = emit("demo", parse(src, "test.cx"), {}, False)
        self.assertIn("cx::task<", out)
        self.assertIn("cx::host_error", out)
        self.assertNotIn("cppux::task", out)
        self.assertNotIn("cppux::host_error", out)

    def test_icons_add_writes_material_svg_into_assets(self):
        from cppux_build.commands import icons
        with tempfile.TemporaryDirectory() as d:
            code = icons("add", "wifi", style="filled", assets_dir=d,
                         cache_dir=d, offline=True)
            self.assertEqual(code, 0)
            svg = (Path(d) / "wifi.svg").read_text()
            self.assertIn("<svg", svg)
            self.assertIn("<path", svg)

    def test_icons_add_offline_unknown_icon_is_e432(self):
        from cppux_build.commands import icons
        with tempfile.TemporaryDirectory() as d:
            with self.assertRaises(CppuxError) as ctx:
                icons("add", "not_a_real_icon", assets_dir=d, cache_dir=d, offline=True)
            self.assertEqual(ctx.exception.diag.code, "E432")

    def test_icons_add_prefers_cached_svg_over_fallback(self):
        from cppux_build import material
        from cppux_build.commands import icons
        with tempfile.TemporaryDirectory() as d:
            cached = Path(d) / "material" / material.PINNED_TAG / "filled"
            cached.mkdir(parents=True)
            cached.joinpath("clock.svg").write_text("<svg>cached</svg>")
            icons("add", "clock", assets_dir=d, cache_dir=d, offline=True)
            self.assertEqual((Path(d) / "clock.svg").read_text(), "<svg>cached</svg>")

    def test_linker_option_maps_to_fuse_ld_for_gcc_drivers(self):
        from types import SimpleNamespace
        from cppux_build.build import linker_flags
        tc = SimpleNamespace(is_msvc=lambda: False)
        self.assertEqual(linker_flags(SimpleNamespace(linker=None), tc), [])
        self.assertEqual(linker_flags(SimpleNamespace(linker="lld"), tc),
                         ["-fuse-ld=lld"])

    def test_linker_option_is_rejected_for_msvc_drivers(self):
        from types import SimpleNamespace
        from cppux_build.build import linker_flags
        tc = SimpleNamespace(is_msvc=lambda: True)
        with self.assertRaises(CppuxError) as ctx:
            linker_flags(SimpleNamespace(linker="lld"), tc)
        self.assertEqual(ctx.exception.diag.code, "E606")
