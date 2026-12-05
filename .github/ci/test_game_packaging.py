"""Exercise generated game installation with fixture files and mocked binary tools."""

import importlib.util
from pathlib import Path
import shutil
import subprocess
import tarfile
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]


class GamePackagingTests(unittest.TestCase):
    def setUp(self):
        temporary = tempfile.TemporaryDirectory(prefix="cheryl-game-")
        self.addCleanup(temporary.cleanup)
        self.root = Path(temporary.name).resolve()
        self.source = self.root / "game source"
        self.source.mkdir()
        self.build = self.root / "build"
        self.prefix = self.root / "installed game"
        (self.source / "assets/textures").mkdir(parents=True)
        (self.source / "assets/textures/actor.txt").write_text("game asset\n", encoding="utf-8")
        (self.source / "main.cpp").write_text("", encoding="utf-8")
        (self.source / "development.h").write_text("SDK development header\n", encoding="utf-8")

    def configure(self, *, windows=False, static=False, sdk=False, missing=False, plugin=False,
                  output_name="game", assets="assets", extra="", after=""):
        self.executable_name = output_name
        module = ROOT / "cmake/CherylGame.cmake"
        if sdk:
            package = self.root / "lean sdk"
            module = package / "lib/cmake/Cheryl/CherylGame.cmake"
            module.parent.mkdir(parents=True)
            for name in ("CherylGame.cmake", "CherylGameAssets.h.in", "CherylGameInstall.cmake.in",
                         "CherylRuntimeDependencies.cmake", "CherylNativeNotices.py"):
                shutil.copyfile(ROOT / "cmake" / name, module.with_name(name))
            licenses = package / "share/licenses/cheryl"
            licenses.mkdir(parents=True)
            (licenses / "LICENSE").write_text("Cheryl notice fixture\n", encoding="utf-8")
            extra = (f'set_property(GLOBAL PROPERTY CHERYL_GAME_LICENSE_DIRECTORY '
                     f'"{package.as_posix()}/share/licenses")\n') + extra
        library = "fixture.dll" if windows else "libfixture.so.2.7"
        scanner = f'''
cmake_minimum_required(VERSION 3.28)
include("{module.with_name('CherylRuntimeDependencies.cmake').as_posix()}")
function(file operation)
  if("${{operation}}" STREQUAL "GET_RUNTIME_DEPENDENCIES")
    cmake_parse_arguments(scan "" "RESOLVED_DEPENDENCIES_VAR;UNRESOLVED_DEPENDENCIES_VAR;CONFLICTING_DEPENDENCIES_PREFIX"
      "EXECUTABLES;LIBRARIES;DIRECTORIES;PRE_EXCLUDE_REGEXES;POST_EXCLUDE_REGEXES" ${{ARGN}})
    if(NOT scan_EXECUTABLES STREQUAL "{self.build.as_posix()}/{output_name}")
      message(FATAL_ERROR "Game packaging did not start at its executable: ${{scan_EXECUTABLES}}")
    endif()
    if(NOT "${{scan_LIBRARIES}}" STREQUAL "{(self.build / 'libplugin.so').as_posix() if plugin else ''}")
      message(FATAL_ERROR "Unrelated SDK libraries entered the game closure: ${{scan_LIBRARIES}}")
    endif()
    _file(WRITE "${{CMAKE_INSTALL_PREFIX}}/scan.txt" "executable closure")
    set(${{scan_RESOLVED_DEPENDENCIES_VAR}} "{'' if static else (self.build / library).as_posix()}" PARENT_SCOPE)
    set(${{scan_UNRESOLVED_DEPENDENCIES_VAR}} "{'missing-runtime' if missing else ''}" PARENT_SCOPE)
    set(${{scan_CONFLICTING_DEPENDENCIES_PREFIX}}_FILENAMES "" PARENT_SCOPE)
  elseif(operation STREQUAL "TO_CMAKE_PATH")
    _file(TO_CMAKE_PATH "${{ARGV1}}" ${{ARGV2}})
    set(${{ARGV2}} "${{${{ARGV2}}}}" PARENT_SCOPE)
  else()
    _file(${{ARGV}})
    if(operation MATCHES "^(REAL_PATH|SHA256|READ)$")
      set(${{ARGV2}} "${{${{ARGV2}}}}" PARENT_SCOPE)
    elseif(operation STREQUAL "CREATE_LINK")
      cmake_parse_arguments(PARSE_ARGV 3 link "SYMBOLIC;COPY_ON_ERROR" "RESULT" "")
      if(link_RESULT)
        set(${{link_RESULT}} "${{${{link_RESULT}}}}" PARENT_SCOPE)
      endif()
    elseif(operation STREQUAL "INSTALL")
      set(CMAKE_INSTALL_MANIFEST_FILES "${{CMAKE_INSTALL_MANIFEST_FILES}}" PARENT_SCOPE)
    endif()
  endif()
endfunction()
set(CHERYL_PATCHELF_EXECUTABLE "${{CMAKE_COMMAND}}")
set(CHERYL_NOTICE_PYTHON "${{CMAKE_COMMAND}}")
function(execute_process)
  cmake_parse_arguments(command "" "RESULT_VARIABLE;OUTPUT_VARIABLE;ERROR_VARIABLE" "COMMAND" ${{ARGV}})
  if("--print-soname" IN_LIST command_COMMAND)
    list(GET command_COMMAND -1 library)
    if(library MATCHES "/libplugin.so$")
      set(${{command_OUTPUT_VARIABLE}} "libplugin.so" PARENT_SCOPE)
    else()
      set(${{command_OUTPUT_VARIABLE}} "libfixture.so.2" PARENT_SCOPE)
    endif()
  elseif("--set-rpath" IN_LIST command_COMMAND)
    list(GET command_COMMAND -2 rpath)
    list(GET command_COMMAND -1 library)
    if(NOT rpath STREQUAL "$ORIGIN" OR NOT EXISTS "${{library}}")
      message(FATAL_ERROR "Runtime patch did not use a copied library and relative path")
    endif()
    if(library MATCHES "/libunrelated.so$")
      message(FATAL_ERROR "Game packaging modified an unrelated installed library")
    endif()
    file(APPEND "${{CMAKE_INSTALL_PREFIX}}/patched.txt" "${{library}}\\n")
  elseif("--destination" IN_LIST command_COMMAND)
    list(GET command_COMMAND 1 collector)
    if(NOT EXISTS "${{collector}}" OR NOT collector MATCHES "/CherylNativeNotices.py$")
      message(FATAL_ERROR "Redistribution collector was not supplied by the SDK")
    endif()
    list(FIND command_COMMAND "--destination" index)
    math(EXPR index "${{index}} + 1")
    list(GET command_COMMAND ${{index}} destination)
    file(WRITE "${{destination}}/NATIVE-NOTICES.json" [=[{{"libraries":[]}}]=])
  else()
    message(FATAL_ERROR "Unexpected external command: ${{command_COMMAND}}")
  endif()
  set(${{command_RESULT_VARIABLE}} 0 PARENT_SCOPE)
endfunction()
'''
        (self.source / "binary-tools.cmake").write_text(scanner, encoding="utf-8")
        contents = f'''
cmake_minimum_required(VERSION 3.28)
# Fixture targets use Linux filenames; WIN32 below selects the installer model.
set(CMAKE_SYSTEM_NAME Linux)
project(game_fixture LANGUAGES NONE)
set(CMAKE_INSTALL_LIBDIR lib)
# No compiler is enabled or invoked; generated targets only name fixture files.
set(CMAKE_CXX_COMPILE_OBJECT "unused")
set(CMAKE_CXX_LINK_EXECUTABLE "unused")
set(CMAKE_CXX_CREATE_SHARED_MODULE "unused")
set(WIN32 {'TRUE' if windows else 'FALSE'})
include("{module.as_posix()}")
add_executable(game main.cpp)
set_target_properties(game PROPERTIES LINKER_LANGUAGE CXX BUILD_WITH_INSTALL_RPATH TRUE OUTPUT_NAME "{output_name}")
file(GENERATE OUTPUT "$<TARGET_FILE:game>" CONTENT "game executable fixture\\n")
file(WRITE "${{CMAKE_BINARY_DIR}}/{library}" "runtime fixture\\n")
add_library(unused SHARED IMPORTED)
set_target_properties(unused PROPERTIES IMPORTED_LOCATION "${{CMAKE_BINARY_DIR}}/unused.so")
install(FILES development.h DESTINATION include COMPONENT CherylSDK)
install(SCRIPT "${{CMAKE_CURRENT_SOURCE_DIR}}/binary-tools.cmake" COMPONENT Game)
{extra}
'''
        if plugin:
            contents += '''
add_library(plugin MODULE main.cpp)
set_target_properties(plugin PROPERTIES LINKER_LANGUAGE CXX)
file(GENERATE OUTPUT "$<TARGET_FILE:plugin>" CONTENT "plugin fixture\\n")
'''
        contents += f'''
cheryl_install_game(TARGET game ASSETS "{assets}" COMPONENT Game {'RUNTIME_TARGETS plugin' if plugin else ''})
get_target_property(game_rpath game INSTALL_RPATH)
file(WRITE "${{CMAKE_BINARY_DIR}}/rpath.txt" "${{game_rpath}}")
{after}
'''
        (self.source / "CMakeLists.txt").write_text(contents, encoding="utf-8")
        result = subprocess.run(["cmake", "-S", str(self.source), "-B", str(self.build), "-G", "Ninja"],
                                text=True, capture_output=True, check=False)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def install(self, component="Game"):
        return subprocess.run(["cmake", "--install", str(self.build), "--prefix", self.prefix.as_posix(),
                               "--component", component], text=True, capture_output=True, check=False)

    def assert_game_files(self):
        self.assertEqual((self.prefix / "bin" / self.executable_name).read_text(encoding="utf-8"), "game executable fixture\n")
        self.assertEqual((self.prefix / "bin/game-assets/textures/actor.txt").read_text(encoding="utf-8"), "game asset\n")
        self.assertTrue((self.prefix / "share/licenses/cheryl/LICENSE").is_file())
        self.assertFalse((self.prefix / "include").exists())
        self.assertFalse(list(self.prefix.rglob("unused.so")))

    def test_linux(self):
        self.configure()
        (self.prefix / "lib/game").mkdir(parents=True)
        (self.prefix / "lib/game/libunrelated.so").write_text("unrelated library\n")
        result = self.install()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assert_game_files()
        self.assertTrue((self.prefix / "lib/game/libfixture.so.2.7").is_file())
        self.assertEqual((self.prefix / "lib/game/libfixture.so.2").readlink(), Path("libfixture.so.2.7"))
        self.assertEqual((self.build / "rpath.txt").read_text(), "$ORIGIN/../lib/game")
        self.assertTrue((self.prefix / "share/licenses/native/NATIVE-NOTICES.json").is_file())
        manifest = (self.build / "install_manifest_Game.txt").read_text().splitlines()
        for name in ("lib/game/libfixture.so.2.7", "lib/game/libfixture.so.2",
                     "share/licenses/native/NATIVE-NOTICES.json"):
            self.assertIn((self.prefix / name).as_posix(), manifest)
        self.assertNotIn((self.prefix / "lib/game/libunrelated.so").as_posix(), manifest)
        relocated = self.root / "relocated game"
        self.prefix.rename(relocated)
        self.assertTrue((relocated / "bin/game-assets/textures/actor.txt").is_file())
        self.assertTrue((relocated / "lib/game/libfixture.so.2").resolve().is_file())
        header = (self.build / "cheryl-game/game/cheryl-game-assets.h").read_text()
        self.assertIn('read_symlink("/proc/self/exe").parent_path() / "game-assets"', header)
        self.assertNotIn(str(self.source), header)

    def test_static(self):
        self.configure(static=True)
        result = self.install()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assert_game_files()
        self.assertTrue((self.prefix / "scan.txt").exists())
        self.assertFalse((self.prefix / "lib").exists())
        self.assertFalse((self.prefix / "patched.txt").exists())

    def test_windows(self):
        self.configure(windows=True)
        result = self.install()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assert_game_files()
        self.assertTrue((self.prefix / "bin/fixture.dll").is_file())
        self.assertIn((self.prefix / "bin/fixture.dll").as_posix(),
                      (self.build / "install_manifest_Game.txt").read_text().splitlines())
        self.assertFalse((self.prefix / "lib").exists())
        self.assertFalse((self.prefix / "patched.txt").exists())
        self.assertTrue((self.prefix / "share/licenses/native/NATIVE-NOTICES.json").is_file())

    def test_installed_sdk(self):
        self.configure(sdk=True)
        result = self.install()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assert_game_files()

    def test_plugin(self):
        self.configure(plugin=True)
        result = self.install()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assert_game_files()
        self.assertEqual((self.prefix / "lib/game/libplugin.so").read_text(), "plugin fixture\n")

    def test_output_name(self):
        self.configure(output_name="Space Game")
        result = self.install()
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assert_game_files()

    def test_asset_staging(self):
        output = self.build / "runtime output/nested"
        self.configure(output_name="Space Game", extra=f'set_target_properties(game PROPERTIES RUNTIME_OUTPUT_DIRECTORY "{output.as_posix()}")')
        shutil.rmtree(output.parent)
        command = ["cmake", "-P", str(self.build / "cheryl-game/game/assets.cmake")]
        result = subprocess.run(command, cwd=self.root, text=True, capture_output=True, check=False)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(result.stderr, "")
        staged = output / "game-assets/textures/actor.txt"
        self.assertEqual(staged.read_text(), "game asset\n")
        (self.source / "assets/textures/actor.txt").unlink()
        result = subprocess.run(command, cwd=self.root, text=True, capture_output=True, check=False)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertEqual(result.stderr, "")
        self.assertFalse(staged.exists())

    def test_asset_overlap(self):
        source = self.build / "game-assets"
        source.mkdir(parents=True)
        (source / "preserved.txt").write_text("user generated asset\n")
        self.configure(assets=source.as_posix())
        result = subprocess.run(["cmake", "-P", str(self.build / "cheryl-game/game/assets.cmake")],
                                text=True, capture_output=True, check=False)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("overlaps its staging destination", result.stderr)
        self.assertEqual((source / "preserved.txt").read_text(), "user generated asset\n")

    def test_asset_symlink_overlap(self):
        alias = self.root / "output alias"
        try:
            alias.symlink_to(self.source / "assets", target_is_directory=True)
        except OSError as error:
            self.skipTest(f"Directory-link fixture unavailable: {error}")
        self.configure(extra=f'set_target_properties(game PROPERTIES RUNTIME_OUTPUT_DIRECTORY "{alias.as_posix()}")')
        result = subprocess.run(["cmake", "-P", str(self.build / "cheryl-game/game/assets.cmake")],
                                text=True, capture_output=True, check=False)
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("overlaps its staging destination", result.stderr)
        self.assertNotIn("CMake Warning", result.stderr)
        self.assertFalse((alias / "game-assets").exists())
        self.assertEqual((self.source / "assets/textures/actor.txt").read_text(), "game asset\n")

    def test_owned_notices(self):
        spec = importlib.util.spec_from_file_location("game_native_notices", ROOT / "cmake/CherylNativeNotices.py")
        notices = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(notices)
        owned = self.root / "owned/libplugin.so"
        external = self.root / "external/libplugin.so"
        for library in (owned, external):
            library.parent.mkdir()
            library.write_text("owned library\n" if library == owned else "external library\n")
        prefix = self.root / "native prefix"
        (prefix / "share/plugin").mkdir(parents=True)
        (prefix / "share/plugin/LICENSE").write_text("external plugin notice\n")
        destination = self.root / "notices"
        result = notices.collect_notices([owned, external], destination, owned_libraries=[owned],
                                         native_prefix=prefix, query_packages=False)
        self.assertEqual(result["application_owned"], ["libplugin.so"])
        self.assertEqual(len(result["libraries"]), 1)
        self.assertEqual((destination / "plugin/LICENSE").read_text(), "external plugin notice\n")
        with self.assertRaisesRegex(ValueError, "No native notices"):
            notices.collect_notices([owned, external], self.root / "missing notices", owned_libraries=[owned],
                                    query_packages=False)

    def test_staged_owned_notices(self):
        spec = importlib.util.spec_from_file_location("staged_native_notices", ROOT / "cmake/CherylNativeNotices.py")
        notices = importlib.util.module_from_spec(spec)
        spec.loader.exec_module(notices)
        owned = self.root / "owned/gameplay.dll"
        staged = self.root / "staged/gameplay.dll"
        external = self.root / "external/gameplay.dll"
        for library, contents in ((owned, "owned DLL\n"), (staged, "owned DLL\n"), (external, "external DLL\n")):
            library.parent.mkdir()
            library.write_text(contents)
        ownership = [owned, self.root / "unbuilt/gameplay.dll", self.root / "unbuilt/other.dll"]
        result = notices.collect_notices([staged], self.root / "staged notices", owned_libraries=ownership,
                                         query_packages=False)
        self.assertEqual(result["application_owned"], ["gameplay.dll"])
        self.assertEqual(result["libraries"], [])
        with self.assertRaisesRegex(ValueError, "No native notices"):
            notices.collect_notices([external], self.root / "external notices", owned_libraries=ownership,
                                    query_packages=False)

    def test_cpack(self):
        self.configure(after='''
set(CPACK_PACKAGE_NAME fixture-game)
set(CPACK_PACKAGE_VERSION 1.0.0)
set(CPACK_INSTALL_CMAKE_PROJECTS "${CMAKE_BINARY_DIR};${PROJECT_NAME};Game;/")
include(CPack)
''')
        output = self.root / "archives"
        result = subprocess.run(["cpack", "--config", str(self.build / "CPackConfig.cmake"), "-G", "TGZ", "-B", str(output)],
                                cwd=self.build, text=True, capture_output=True, check=False)
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        archives = list(output.glob("*.tar.gz"))
        self.assertEqual(len(archives), 1)
        with tarfile.open(archives[0]) as archive:
            names = archive.getnames()
        for suffix in ("/bin/game", "/bin/game-assets/textures/actor.txt", "/lib/game/libfixture.so.2.7",
                       "/share/licenses/native/NATIVE-NOTICES.json"):
            self.assertTrue(any(name.endswith(suffix) for name in names), (suffix, names))
        self.assertFalse(any(name.endswith("development.h") for name in names))

    def test_component(self):
        self.configure()
        result = self.install(component="CherylSDK")
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)
        self.assertTrue((self.prefix / "include/development.h").is_file())
        self.assertFalse((self.prefix / "bin").exists())
        self.assertFalse((self.prefix / "scan.txt").exists())

    def test_missing_runtime(self):
        self.configure(missing=True)
        result = self.install()
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Cannot resolve required native runtime dependencies: missing-runtime", result.stderr)


if __name__ == "__main__":
    unittest.main()
