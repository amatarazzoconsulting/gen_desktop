import unittest
from unittest.mock import patch
from types import SimpleNamespace
from cppux_build.cli import build_parser
from cppux_build.fonts import convert
from cppux_build.errors import CppuxError


class FontHookTests(unittest.TestCase):
    def test_convert_arguments_are_not_shell_expanded(self):
        args = build_parser().parse_args(["fonts", "a font;name.ttf", "-o", "out font.cxf",
                                         "--converter", "/a path/gen_font", "--charset", "éΩ"])
        with patch("cppux_build.fonts.subprocess.run", return_value=SimpleNamespace(returncode=0)) as run:
            self.assertEqual(convert(args), 0)
        command = run.call_args.args[0]
        self.assertEqual(command[:4], ["/a path/gen_font", "a font;name.ttf", "--output", "out font.cxf"])
        self.assertEqual(command[-2:], ["--charset", "éΩ"])
        self.assertNotIn("shell", run.call_args.kwargs)

    def test_info_and_exit_code(self):
        args = build_parser().parse_args(["fonts", "--info", "test.cxf"])
        with patch("cppux_build.fonts.subprocess.run", return_value=SimpleNamespace(returncode=7)) as run:
            self.assertEqual(convert(args), 7)
        self.assertEqual(run.call_args.args[0], ["gen_font", "--info", "test.cxf"])

    def test_missing_converter_has_build_hint(self):
        args = build_parser().parse_args(["fonts", "--info", "test.cxf"])
        with patch("cppux_build.fonts.subprocess.run", side_effect=FileNotFoundError()):
            with self.assertRaisesRegex(CppuxError, "CPPUX_BUILD_TOOLS"):
                convert(args)

    def test_missing_output_is_diagnostic(self):
        with self.assertRaises(CppuxError):
            convert(build_parser().parse_args(["fonts", "input.ttf"]))
