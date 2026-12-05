"""Check packaged game orchestration with disposable archives and mocked binary tools."""

import importlib.util
import io
import json
import os
from pathlib import Path
import subprocess
import tarfile
import tempfile
import unittest
from unittest.mock import patch
import zipfile


CI = Path(__file__).resolve().parent
spec = importlib.util.spec_from_file_location("package", CI / "package.py")
package = importlib.util.module_from_spec(spec)
spec.loader.exec_module(package)
spec = importlib.util.spec_from_file_location("verify_game", CI / "verify_game.py")
verify_game = importlib.util.module_from_spec(spec)
with patch.dict("sys.modules", {"package": package}):
    spec.loader.exec_module(verify_game)


class PackagedGameTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="cheryl-verify-game-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve()
        self.build = self.root / "consumer build"
        self.build.mkdir()
        self.work = self.root / "game verification"
        self.metadata = {"system": "Linux", "configuration": "Release"}
        self.environment = {"PATH": "/tools:/prepared/bin:/sdk/bin", "LD_LIBRARY_PATH": "/producer/lib",
                            "LD_PRELOAD": "/producer/preload.so", "SystemRoot": str(self.root / "Windows")}
        self.development = False
        self.escape = False
        self.commands = []

    def command(self, command, **kwargs):
        self.commands.append((command, kwargs))
        if command[0] == "cpack":
            output = Path(command[command.index("-B") + 1])
            windows = self.metadata["system"] == "Windows"
            files = {"game/bin/sdk-game" + (".exe" if windows else ""): b"executable fixture",
                     "game/bin/sdk-game-assets/message.txt": b"Cheryl packaged game asset\n",
                     "game/share/licenses/cheryl/LICENSE": b"Cheryl notice",
                     ("game/bin/fixture.dll" if windows else "game/lib/sdk-game/libfixture.so.1"): b"library fixture"}
            if self.development:
                files["game/include/cheryl/core.h"] = b"SDK header"
            if self.escape:
                files["../../escaped"] = b"escaped fixture"
            if windows:
                with zipfile.ZipFile(output / "game.zip", "w") as archive:
                    for name, contents in files.items():
                        archive.writestr(name, contents)
            else:
                with tarfile.open(output / "game.tar.gz", "w:gz") as archive:
                    for name, contents in files.items():
                        entry = tarfile.TarInfo(name)
                        entry.size = len(contents)
                        archive.addfile(entry, io.BytesIO(contents))
        stdout = ""
        if command[0] == "readelf":
            rpath = "$ORIGIN/../lib/sdk-game" if Path(command[-1]).name == "sdk-game" else "$ORIGIN"
            stdout = f"(RUNPATH) Library runpath: [{rpath}]\n"
        elif command[0] == "ldd":
            binary = Path(command[-1])
            root = binary.parent.parent if binary.parent.name == "bin" else binary.parent.parent.parent
            stdout = f"libfixture.so.1 => {root}/lib/sdk-game/libfixture.so.1 (0x1234)\nlibc.so.6 => /system/libc.so.6 (0x1234)\n"
        return subprocess.CompletedProcess(command, 0, stdout=stdout, stderr="")

    def imports(self, binary, system):
        return ["fixture.dll", "KERNEL32.dll"] if system == "Windows" else ["libfixture.so.1", "libc.so.6"]

    def create(self):
        with patch.object(verify_game.subprocess, "run", side_effect=self.command), \
                patch.object(verify_game, "runtime_imports", side_effect=self.imports):
            return verify_game.package_game(self.build, self.work, self.metadata, self.environment)

    def test_linux(self):
        executable = self.create()
        self.assertFalse(executable.is_relative_to(self.build))
        self.assertTrue(executable.is_relative_to(self.work))
        self.assertEqual(self.commands[0][0][self.commands[0][0].index("-G") + 1], "TGZ")
        ldd = [kwargs for command, kwargs in self.commands if command[0] == "ldd"]
        self.assertTrue(ldd)
        self.assertTrue(all("LD_LIBRARY_PATH" not in kwargs["env"] for kwargs in ldd))
        with patch.object(verify_game.subprocess, "run", side_effect=self.command):
            result = verify_game.run_game(self.work, self.metadata, self.environment)
        self.assertEqual(result, executable)
        command, kwargs = self.commands[-1]
        self.assertEqual(command, [executable])
        self.assertFalse(Path(kwargs["cwd"]).is_relative_to(executable.parent.parent))
        self.assertNotIn("LD_LIBRARY_PATH", kwargs["env"])
        self.assertNotIn("LD_PRELOAD", kwargs["env"])

    def test_windows(self):
        self.metadata["system"] = "Windows"
        executable = self.create()
        self.assertEqual(executable.name, "sdk-game.exe")
        self.assertEqual(self.commands[0][0][self.commands[0][0].index("-G") + 1], "ZIP")
        with patch.object(verify_game.subprocess, "run", side_effect=self.command):
            verify_game.run_game(self.work, self.metadata, self.environment)
        environment = self.commands[-1][1]["env"]
        self.assertNotIn("/sdk/bin", environment["PATH"])
        self.assertNotIn("/prepared/bin", environment["PATH"])
        self.assertEqual(environment["PATH"].split(os.pathsep)[0], str(Path(environment["SystemRoot"]) / "System32"))

    def test_development_files(self):
        self.development = True
        with self.assertRaisesRegex(ValueError, "SDK development files"):
            self.create()

    def test_missing_runtime(self):
        with patch.object(verify_game, "runtime_imports", return_value=["libmissing.so.1"]), \
                patch.object(verify_game.subprocess, "run", side_effect=self.command):
            with self.assertRaisesRegex(ValueError, "missing a required shared runtime"):
                verify_game.package_game(self.build, self.work, self.metadata, self.environment)

    def test_external_runtime(self):
        original = self.command

        def external(command, **kwargs):
            result = original(command, **kwargs)
            if command[0] == "ldd":
                result.stdout = "libfixture.so.1 => /producer/libfixture.so.1 (0x1234)\n"
            return result

        with patch.object(verify_game, "runtime_imports", side_effect=self.imports), \
                patch.object(verify_game.subprocess, "run", side_effect=external):
            with self.assertRaisesRegex(ValueError, "outside its package"):
                verify_game.package_game(self.build, self.work, self.metadata, self.environment)

    def test_archive_escape(self):
        self.metadata["system"] = "Windows"
        self.escape = True
        with self.assertRaisesRegex(ValueError, "Invalid game archive path"):
            self.create()
        self.assertFalse((self.root / "escaped").exists())

    def test_host_interface_closure(self):
        original = self.command

        def host_closure(command, **kwargs):
            result = original(command, **kwargs)
            if command[0] == "ldd":
                result.stdout += "libudev.so.1 => /system/libudev.so.1 (0x1234)\nlibcap.so.2 => /system/libcap.so.2 (0x2345)\n"
            return result

        with patch.object(verify_game, "runtime_imports", side_effect=self.imports), \
                patch.object(verify_game.subprocess, "run", side_effect=host_closure):
            self.assertTrue(verify_game.package_game(self.build, self.work, self.metadata, self.environment).is_file())

    def test_preserves_outputs(self):
        first = self.create()
        second = self.create()
        self.assertNotEqual(first, second)
        self.assertTrue(first.is_file())
        self.assertTrue(second.is_file())

    def test_phase_identity(self):
        self.create()
        self.metadata["configuration"] = "Debug"
        with self.assertRaisesRegex(ValueError, "does not match"):
            verify_game.run_game(self.work, self.metadata, self.environment)


if __name__ == "__main__":
    unittest.main()
