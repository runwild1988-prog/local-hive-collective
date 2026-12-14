"""bin/prove-package's dependency check: what counts as "everything its programs load comes with a declared dependency".

The commands it asks (pactree, pacman, ldd) are answered here by the test, so the cases do not depend on what
this computer has installed.
"""
import importlib.machinery
import importlib.util
import subprocess
import sys
import tempfile
import unittest
from pathlib import Path
from unittest.mock import patch

sys.dont_write_bytecode = True
TOOL = Path(__file__).resolve().parents[1] / "bin/prove-package"
loader = importlib.machinery.SourceFileLoader("prove_package_under_test", str(TOOL))
tool = importlib.util.module_from_spec(importlib.util.spec_from_loader(loader.name, loader))
loader.exec_module(tool)


class DependencyCheck(unittest.TestCase):
    def problems(self, depends, ldd=("", 0), installed=("qt6-base",), known=("ttf-jetbrains-mono",), owners=None):
        """Run the check on a made-up package with one program, on a made-up computer."""
        owners = owners or {}

        def run(command, **more):
            code, out = 0, ""
            if command[0] == "pactree":
                code, out = (0, command[-1] + "\nglibc\n") if command[-1] in installed else (1, "")
            elif command[0] == "pacman":
                code = 0 if command[-1] in installed + known else 1
            elif command[0] == "ldd":
                out, code = ldd
            else:
                raise AssertionError(command)
            return subprocess.CompletedProcess(command, code, out, "")

        with tempfile.TemporaryDirectory() as folder:
            package = Path(folder)
            (package / ".PKGINFO").write_text("".join(f"depend = {name}\n" for name in depends))
            (package / "app").write_bytes(b"\x7fELF made-up program")
            ldd = (ldd[0].replace("{package}", str(package)), ldd[1])
            with patch.object(tool.subprocess, "run", run), patch.object(tool.shutil, "which", return_value="/usr/bin/pactree"), \
                 patch.object(tool, "owner_of", lambda path: owners.get(path, "")):
                return tool.undeclared(package)

    def test_a_package_whose_libraries_all_come_with_its_dependencies_passes(self):
        found = self.problems(["qt6-base"], ldd=("\tlibQt6Core.so.6 => /usr/lib/libQt6Core.so.6 (0x1)\n", 0), owners={"/usr/lib/libQt6Core.so.6": "qt6-base"})
        self.assertEqual(found, [])

    def test_a_library_from_a_package_that_is_not_a_dependency_fails(self):
        found = self.problems(["qt6-base"], ldd=("\tlibother.so => /usr/lib/libother.so (0x1)\n", 0), owners={"/usr/lib/libother.so": "other-package"})
        self.assertEqual(len(found), 1)
        self.assertIn("other-package, which is not a dependency", found[0])

    def test_a_library_that_no_package_owns_fails(self):
        found = self.problems(["qt6-base"], ldd=("\tlibhandmade.so => /usr/local/lib/libhandmade.so (0x1)\n", 0))
        self.assertEqual(len(found), 1)
        self.assertIn("/usr/local/lib/libhandmade.so", found[0])

    def test_a_library_that_comes_inside_the_package_itself_passes(self):
        self.assertEqual(self.problems(["qt6-base"], ldd=("\tlibown.so => {package}/usr/lib/hive/libown.so (0x1)\n", 0)), [])

    def test_a_library_that_is_not_on_this_computer_fails(self):
        found = self.problems(["qt6-base"], ldd=("\tlibmissing.so => not found\n", 0))
        self.assertEqual(len(found), 1)
        self.assertIn("libmissing.so", found[0])

    def test_a_missing_library_fails_too_when_a_dependency_is_not_installed_here(self):
        found = self.problems(["qt6-base", "ttf-jetbrains-mono"], ldd=("\tlibmissing.so => not found\n", 0))
        self.assertEqual(len(found), 1)
        self.assertIn("libmissing.so", found[0])

    def test_a_program_that_ldd_cannot_read_fails(self):
        found = self.problems(["qt6-base"], ldd=("ldd: exited with unknown exit code (139)\n", 1))
        self.assertEqual(len(found), 1)
        self.assertIn("could not be checked", found[0])

    def test_a_program_that_loads_nothing_passes(self):
        self.assertEqual(self.problems(["qt6-base"], ldd=("\tnot a dynamic executable\n", 1)), [])

    def test_a_known_dependency_that_is_not_installed_here_passes(self):
        self.assertEqual(self.problems(["qt6-base", "ttf-jetbrains-mono"]), [])

    def test_a_dependency_no_package_answers_to_fails(self):
        found = self.problems(["qt6-base", "no-such-package"])
        self.assertEqual(len(found), 1)
        self.assertIn("no-such-package", found[0])


if __name__ == "__main__":
    unittest.main()
