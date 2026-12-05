"""Check lean SDK dependency discovery with CMake fixtures and no compiled languages."""

from pathlib import Path
import subprocess
import tempfile
import unittest


ROOT = Path(__file__).resolve().parents[2]


class SdkDependencyTests(unittest.TestCase):
    def configure(self, body, *, system=None):
        with tempfile.TemporaryDirectory(prefix="cheryl-sdk-dependencies-") as directory:
            root = Path(directory)
            (root / "CMakeLists.txt").write_text(
                'cmake_minimum_required(VERSION 3.28)\n'
                + (f'set(CMAKE_SYSTEM_NAME {system})\n' if system else '') +
                'project(sdk_dependencies LANGUAGES NONE)\n'
                f'include("{ROOT.as_posix()}/cmake/CherylSdkDependencies.cmake")\n'
                + body, encoding="utf-8")
            return subprocess.run(["cmake", "-S", str(root), "-B", str(root / "out"), "-G", "Ninja"],
                                  text=True, capture_output=True, check=False)

    def test_supplied_freetype(self):
        result = self.configure('''
add_library(Freetype::Freetype SHARED IMPORTED)
set_target_properties(Freetype::Freetype PROPERTIES IMPORTED_LOCATION "/consumer/libfreetype.so.6" IMPORTED_SONAME "libfreetype.so.6")
function(find_package)
  message(FATAL_ERROR "Supplied dependencies must be reused")
endfunction()
cheryl_sdk_find_external(Freetype "2.13")
get_target_property(links Cheryl::External_Freetype INTERFACE_LINK_LIBRARIES)
if(NOT links STREQUAL "Freetype::Freetype")
  message(FATAL_ERROR "Consumer package target was not retained")
endif()
cheryl_sdk_assert_runtime_abi(Cheryl::External_Freetype "libfreetype.so.6")
''')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_freetype_config(self):
        result = self.configure('''
function(find_package package)
  if(NOT package STREQUAL "Freetype" OR NOT "${ARGN}" STREQUAL "2.13;CONFIG;QUIET")
    message(FATAL_ERROR "FreeType must prefer the package's shared runtime target: ${package} ${ARGN}")
  endif()
  add_library(freetype SHARED IMPORTED)
  set_target_properties(freetype PROPERTIES IMPORTED_LOCATION "/consumer/freetype.dll")
  add_library(Freetype::Freetype INTERFACE IMPORTED)
  set_target_properties(Freetype::Freetype PROPERTIES INTERFACE_LINK_LIBRARIES freetype)
endfunction()
cheryl_sdk_find_external(Freetype "2.13")
cheryl_sdk_assert_runtime_abi(Cheryl::External_Freetype "freetype.dll")
''')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_freetype_optimized_configuration(self):
        result = self.configure('''
set(CMAKE_BUILD_TYPE RelWithDebInfo)
function(find_package)
  add_library(freetype SHARED IMPORTED)
  set_target_properties(freetype PROPERTIES IMPORTED_CONFIGURATIONS "DEBUG;RELEASE"
    IMPORTED_LOCATION_DEBUG "/native/debug/bin/freetyped.dll"
    IMPORTED_LOCATION_RELEASE "/native/bin/freetype.dll")
  add_library(Freetype::Freetype INTERFACE IMPORTED)
  target_link_libraries(Freetype::Freetype INTERFACE freetype)
endfunction()
cheryl_sdk_find_external(Freetype "")
cheryl_sdk_assert_runtime_abi(Cheryl::External_Freetype "freetype.dll")
foreach(configuration IN ITEMS RELWITHDEBINFO MINSIZEREL)
  get_target_property(mapped freetype MAP_IMPORTED_CONFIG_${configuration})
  if(NOT mapped STREQUAL "RELEASE")
    message(FATAL_ERROR "Optimized native configuration did not select Release: ${mapped}")
  endif()
endforeach()
''')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_freetype_supplied_mapping(self):
        result = self.configure('''
set(CMAKE_BUILD_TYPE RelWithDebInfo)
add_library(Freetype::Freetype SHARED IMPORTED)
set_target_properties(Freetype::Freetype PROPERTIES IMPORTED_CONFIGURATIONS "DEBUG;RELEASE"
  MAP_IMPORTED_CONFIG_RELWITHDEBINFO DEBUG
  IMPORTED_LOCATION_DEBUG "/native/debug/bin/freetyped.dll"
  IMPORTED_LOCATION_RELEASE "/native/bin/freetype.dll")
cheryl_sdk_find_external(Freetype "")
cheryl_sdk_assert_runtime_abi(Cheryl::External_Freetype "freetype.dll")
''')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("found freetyped.dll", result.stderr)

    def test_runtime_abi(self):
        result = self.configure('''
file(WRITE "${CMAKE_BINARY_DIR}/libicuuc.so.78.1" "fixture")
file(CREATE_LINK "libicuuc.so.78.1" "${CMAKE_BINARY_DIR}/libicuuc.so" SYMBOLIC)
add_library(ICU::uc UNKNOWN IMPORTED)
set_target_properties(ICU::uc PROPERTIES IMPORTED_LOCATION "${CMAKE_BINARY_DIR}/libicuuc.so" IMPORTED_SONAME "libicuuc.so.78")
cheryl_sdk_find_external(ICU_uc "78.1")
cheryl_sdk_assert_runtime_abi(Cheryl::External_ICU_uc "libicuuc.so.78")
''')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_incompatible_abi(self):
        result = self.configure('''
add_library(ICU::uc UNKNOWN IMPORTED)
set_target_properties(ICU::uc PROPERTIES IMPORTED_LOCATION "/consumer/libicuuc.so.79.1" IMPORTED_SONAME "libicuuc.so.79")
cheryl_sdk_find_external(ICU_uc "78.1")
cheryl_sdk_assert_runtime_abi(Cheryl::External_ICU_uc "libicuuc.so.78")
''')
        self.assertNotEqual(result.returncode, 0)
        self.assertRegex(result.stderr, r"runtime ABI\s+libicuuc.so.78")
        self.assertIn("libicuuc.so.79", result.stderr)

    def test_dependency_abi_is_direct(self):
        result = self.configure('''
add_library(native SHARED IMPORTED)
add_library(compression SHARED IMPORTED)
set_target_properties(compression PROPERTIES IMPORTED_LOCATION "/consumer/libz.so.1" IMPORTED_SONAME "libz.so.1")
set_target_properties(native PROPERTIES IMPORTED_LOCATION "/consumer/libfreetype.so.7" IMPORTED_SONAME "libfreetype.so.7"
  INTERFACE_LINK_LIBRARIES compression)
cheryl_sdk_assert_runtime_abi(native "libfreetype.so.6")
''')
        self.assertNotEqual(result.returncode, 0)
        self.assertNotIn("found libz", result.stderr)

    def test_missing_soname(self):
        result = self.configure('''
add_library(native SHARED IMPORTED)
set_target_properties(native PROPERTIES IMPORTED_LOCATION "/consumer/libdw-0.196.so")
set(CMAKE_READELF mock-readelf)
function(execute_process)
  cmake_parse_arguments(probe "" "OUTPUT_VARIABLE;RESULT_VARIABLE;ERROR_VARIABLE" "COMMAND" ${ARGN})
  set(${probe_RESULT_VARIABLE} 1 PARENT_SCOPE)
  set(${probe_ERROR_VARIABLE} "fixture reader failure" PARENT_SCOPE)
endfunction()
cheryl_sdk_runtime_abis(native actual)
''')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("Cannot determine the runtime SONAME", result.stderr)
        self.assertIn("fixture reader failure", result.stderr)

    def test_windows_configurations(self):
        result = self.configure('''
set(CMAKE_BUILD_TYPE Release)
add_library(native SHARED IMPORTED)
set_target_properties(native PROPERTIES IMPORTED_CONFIGURATIONS "RELEASE;DEBUG"
  IMPORTED_LOCATION_RELEASE "/consumer/freetype.dll"
  IMPORTED_IMPLIB_RELEASE "/consumer/freetype.lib"
  IMPORTED_LOCATION_DEBUG "/consumer/freetyped.dll")
cheryl_sdk_assert_runtime_abi(native "freetype.dll")
cheryl_sdk_runtime_abis(native actual)
if(NOT actual STREQUAL "freetype.dll")
  message(FATAL_ERROR "Inactive imported configurations entered the ABI contract: ${actual}")
endif()
''')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_active_configuration_abi(self):
        result = self.configure('''
set(CMAKE_BUILD_TYPE Release)
add_library(native SHARED IMPORTED)
set_target_properties(native PROPERTIES IMPORTED_CONFIGURATIONS "RELEASE;DEBUG"
  IMPORTED_LOCATION_RELEASE "/consumer/freetype7.dll"
  IMPORTED_LOCATION_DEBUG "/consumer/freetype6.dll")
cheryl_sdk_assert_runtime_abi(native "freetype6.dll")
''')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("freetype7.dll for Release", result.stderr)

    def test_mapped_configuration(self):
        result = self.configure('''
set(CMAKE_BUILD_TYPE RelWithDebInfo)
add_library(native SHARED IMPORTED)
set_target_properties(native PROPERTIES IMPORTED_CONFIGURATIONS "RELEASE;DEBUG"
  MAP_IMPORTED_CONFIG_RELWITHDEBINFO DEBUG
  IMPORTED_LOCATION_RELEASE "/consumer/release/freetype7.dll"
  IMPORTED_LOCATION_DEBUG "/consumer/debug/freetype6.dll")
cheryl_sdk_map_optimized_configurations(native)
cheryl_sdk_assert_runtime_abi(native "freetype6.dll")
cheryl_sdk_runtime_directories(native directories)
if(NOT directories STREQUAL "/consumer/debug")
  message(FATAL_ERROR "Mapped runtime directories were not selected: ${directories}")
endif()
''')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_mapped_generic_configuration(self):
        result = self.configure('''
set(CMAKE_BUILD_TYPE Release)
add_library(native SHARED IMPORTED)
set_target_properties(native PROPERTIES IMPORTED_CONFIGURATIONS RELEASE
  MAP_IMPORTED_CONFIG_RELEASE ";RELEASE"
  IMPORTED_LOCATION "/consumer/generic/freetype6.dll"
  IMPORTED_LOCATION_RELEASE "/consumer/release/freetype7.dll")
cheryl_sdk_assert_runtime_abi(native "freetype6.dll")
''')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_runtime_tool_discovery(self):
        result = self.configure('''
unset(CMAKE_READELF)
unset(CMAKE_OBJDUMP)
add_library(native SHARED IMPORTED)
set_target_properties(native PROPERTIES IMPORTED_LOCATION "/consumer/libdw-0.196.so")
function(find_program variable)
  if(DEFINED ${variable})
    message(FATAL_ERROR "A predefined empty variable prevents tool discovery")
  endif()
  set(${variable} fixture-readelf PARENT_SCOPE)
endfunction()
function(execute_process)
  cmake_parse_arguments(probe "" "OUTPUT_VARIABLE;RESULT_VARIABLE;ERROR_VARIABLE" "COMMAND" ${ARGN})
  list(GET probe_COMMAND 0 executable)
  if(NOT executable STREQUAL "fixture-readelf")
    message(FATAL_ERROR "The discovered ELF reader was not used: ${executable}")
  endif()
  set(${probe_OUTPUT_VARIABLE} "(SONAME) Library soname: [libdw.so.1]" PARENT_SCOPE)
  set(${probe_RESULT_VARIABLE} 0 PARENT_SCOPE)
endfunction()
cheryl_sdk_assert_runtime_abi(native "libdw.so.1")
''')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_icu_discovery(self):
        result = self.configure('''
function(find_package package)
  if(NOT package STREQUAL "ICU" OR NOT "${ARGN}" MATCHES "78.1;COMPONENTS;uc;i18n;data")
    message(FATAL_ERROR "ICU version or components were lost: ${package} ${ARGN}")
  endif()
  foreach(component IN ITEMS uc i18n data)
    add_library(ICU::${component} UNKNOWN IMPORTED)
    set_target_properties(ICU::${component} PROPERTIES IMPORTED_LOCATION "/consumer/libicu${component}.so.78" IMPORTED_SONAME "libicu${component}.so.78")
  endforeach()
  set(ICU_FOUND TRUE PARENT_SCOPE)
endfunction()
cheryl_sdk_find_external(ICU_uc "78.1")
cheryl_sdk_find_external(ICU_i18n "78.1")
cheryl_sdk_find_external(ICU_data "78.1")
''')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_custom_toolkit(self):
        result = self.configure('''
add_library(TGUI::TGUI SHARED IMPORTED)
set_target_properties(TGUI::TGUI PROPERTIES IMPORTED_LOCATION "/consumer/libtgui.so.1.13.0")
cheryl_sdk_find_external(TGUI "1.13.0")
''')
        self.assertNotEqual(result.returncode, 0)
        self.assertIn("custom TGUI Engine services runtime", result.stderr)

    def test_missing_package(self):
        result = self.configure('''
function(find_package package)
  if(package STREQUAL "PkgConfig")
    set(PkgConfig_FOUND TRUE PARENT_SCOPE)
  endif()
endfunction()
function(pkg_check_modules)
endfunction()
file(WRITE "${CMAKE_BINARY_DIR}/dependency.cmake" [=[
cheryl_sdk_find_external(HarfBuzz "10.0")
message(FATAL_ERROR "Missing dependency returned success")
]=])
include("${CMAKE_BINARY_DIR}/dependency.cmake")
if(Cheryl_FOUND OR NOT Cheryl_NOT_FOUND_MESSAGE MATCHES "external shared dependency HarfBuzz")
  message(FATAL_ERROR "Missing dependency did not report the Cheryl package failure")
endif()
''')
        # A missing optional find_package(Cheryl) returns from its config and lets
        # CMake report Cheryl_NOT_FOUND_MESSAGE at the call site.
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_windows_prefix(self):
        result = self.configure('''
set(WIN32 TRUE)
set(CMAKE_FIND_LIBRARY_PREFIXES "")
set(CMAKE_FIND_LIBRARY_SUFFIXES ".lib")
set(CMAKE_PREFIX_PATH "${CMAKE_BINARY_DIR}/native")
file(MAKE_DIRECTORY "${CMAKE_PREFIX_PATH}/include/harfbuzz" "${CMAKE_PREFIX_PATH}/lib" "${CMAKE_PREFIX_PATH}/bin")
file(WRITE "${CMAKE_PREFIX_PATH}/include/hwloc.h" "#define HWLOC_API_VERSION 0x00020c00\\n")
file(WRITE "${CMAKE_PREFIX_PATH}/include/harfbuzz/hb.h" "fixture")
file(WRITE "${CMAKE_PREFIX_PATH}/include/harfbuzz/hb-version.h" "#define HB_VERSION_STRING \\"12.0.0\\"\\n")
foreach(name IN ITEMS hwloc harfbuzz)
  file(WRITE "${CMAKE_PREFIX_PATH}/lib/${name}.lib" "import library")
endforeach()
foreach(name IN ITEMS hwloc-15 harfbuzz)
  file(WRITE "${CMAKE_PREFIX_PATH}/bin/${name}.dll" "runtime")
endforeach()
function(find_package package)
  if(NOT package STREQUAL "hwloc" AND NOT package STREQUAL "HWLOC")
    message(FATAL_ERROR "Prepared native prefix unexpectedly required another discovery tool: ${package}")
  endif()
endfunction()
cheryl_sdk_find_external(HarfBuzz "12.0.0")
cheryl_sdk_assert_runtime_abi(Cheryl::External_HarfBuzz "harfbuzz.dll")
cheryl_sdk_find_external(Hwloc "2.5")
cheryl_sdk_assert_runtime_abi(Cheryl::External_Hwloc "hwloc-15.dll")
''')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_sdk_producer(self):
        for shared in (False, True):
            with self.subTest(shared=shared):
                result = self.configure(f'''
include("{ROOT.as_posix()}/cmake/CherylTargets.cmake")
include("{ROOT.as_posix()}/cmake/CherylVersions.cmake")
include("{ROOT.as_posix()}/cmake/CherylLibraries.cmake")
include("{ROOT.as_posix()}/cmake/CherylGame.cmake")
set(CHERYL_REPOSITORY_ROOT "{ROOT.as_posix()}")
set(CHERYL_BUILD_ROOT "${{CMAKE_BINARY_DIR}}")
set(CHERYL_BUILD_SHARED_LIBS {"ON" if shared else "OFF"})
set(CHERYL_LOG_PROFILE shipping)
set(CMAKE_INSTALL_LIBDIR lib)
set(CMAKE_INSTALL_BINDIR bin)
set(CMAKE_INSTALL_INCLUDEDIR include)
foreach(name IN ITEMS cengine cheryl_assembly cengine_logging_config ctti glm_headers backward_interface cheryl_icu)
  add_library(${{name}} INTERFACE)
endforeach()
add_library(glm::glm-header-only ALIAS glm_headers)
add_library(Backward::Interface ALIAS backward_interface)
add_library(Cheryl::ICU ALIAS cheryl_icu)
add_library(Freetype::Freetype SHARED IMPORTED)
set_target_properties(Freetype::Freetype PROPERTIES IMPORTED_LOCATION "/producer/libfreetype.so.6.20.4" IMPORTED_SONAME "libfreetype.so.6")
set(HARFBUZZ_VERSION 15.1.0)
add_library(harfbuzz::harfbuzz SHARED IMPORTED)
set_target_properties(harfbuzz::harfbuzz PROPERTIES IMPORTED_LOCATION "/producer/libharfbuzz.so.0.61000.0" IMPORTED_SONAME "libharfbuzz.so.0")
foreach(component IN ITEMS uc i18n data)
  add_library(ICU::${{component}} UNKNOWN IMPORTED)
  set_target_properties(ICU::${{component}} PROPERTIES IMPORTED_LOCATION "/producer/libicu${{component}}.so.78.1" IMPORTED_SONAME "libicu${{component}}.so.78")
  target_link_libraries(cheryl_icu INTERFACE ICU::${{component}})
endforeach()
target_link_libraries(cengine INTERFACE Freetype::Freetype harfbuzz::harfbuzz)
if(NOT CHERYL_BUILD_SHARED_LIBS)
  target_link_libraries(cengine INTERFACE cheryl_icu)
endif()
cheryl_shared_dependency(Freetype::Freetype OWNER cengine)
cheryl_shared_dependency(harfbuzz::harfbuzz OWNER cengine)
cheryl_shared_dependency(Cheryl::ICU OWNER cengine)
# The fixture has interface stand-ins for owned binaries. Capture generated
# metadata without evaluating TARGET_FILE expressions for those stand-ins.
function(file operation)
  if(operation STREQUAL "GENERATE")
    cmake_parse_arguments(generated "" "OUTPUT;CONTENT;INPUT" "" ${{ARGN}})
    if(generated_INPUT)
      _file(READ "${{generated_INPUT}}" generated_CONTENT)
    endif()
    _file(WRITE "${{generated_OUTPUT}}" "${{generated_CONTENT}}")
  elseif(operation STREQUAL "READ")
    list(GET ARGN 1 result)
    _file(${{operation}} ${{ARGN}})
    set(${{result}} "${{${{result}}}}" PARENT_SCOPE)
  else()
    _file(${{operation}} ${{ARGN}})
  endif()
endfunction()
include("{ROOT.as_posix()}/cmake/CherylSdk.cmake")
file(READ "${{CMAKE_BINARY_DIR}}/CherylNativeTargets.cmake" native)
if(native MATCHES "/producer/" OR NOT native MATCHES "cheryl_sdk_find_external[(]Freetype")
  message(FATAL_ERROR "Native imports retain producer paths or omit discovery: ${{native}}")
endif()
string(FIND "${{native}}" [=[cheryl_sdk_find_external(HarfBuzz "15.1.0")]=] harfbuzz_requirement)
if(harfbuzz_requirement EQUAL -1)
  message(FATAL_ERROR "The upstream HarfBuzz version was omitted from the installed requirement: ${{native}}")
endif()
foreach(helper IN ITEMS CherylSdkDependencies.cmake CherylNativePackages.cmake)
  configure_file("{ROOT.as_posix()}/cmake/${{helper}}" "${{CMAKE_BINARY_DIR}}/${{helper}}" COPYONLY)
endforeach()
set(Cheryl_RUNTIME_DIRECTORIES)
include("${{CMAKE_BINARY_DIR}}/CherylNativeTargets.cmake")
if(NOT "/producer" IN_LIST Cheryl_RUNTIME_DIRECTORIES)
  message(FATAL_ERROR "External runtime directories are missing for private shared dependencies")
endif()
get_target_property(links cengine INTERFACE_LINK_LIBRARIES)
if(NOT links MATCHES "INSTALL_INTERFACE:Cheryl::External_Freetype;Cheryl::External_HarfBuzz")
  message(FATAL_ERROR "Installed exports do not use consumer package targets: ${{links}}")
endif()
if(NOT sdk_shared_runtime_dependencies MATCHES "deployment\\":\\"external")
  message(FATAL_ERROR "Imported native dependencies were not declared external")
endif()
if(sdk_shared_runtime_dependencies MATCHES "deployment\\":\\"sdk")
  message(FATAL_ERROR "Imported native dependencies were bundled")
endif()
''', system="Linux")
                self.assertEqual(result.returncode, 0, result.stdout + result.stderr)

    def test_native_library(self):
        result = self.configure('''
file(WRITE "${CMAKE_BINARY_DIR}/libdw-0.196.so" "fixture")
file(CREATE_LINK "libdw-0.196.so" "${CMAKE_BINARY_DIR}/libdw.so" SYMBOLIC)
set(CMAKE_READELF mock-readelf)
function(execute_process)
  cmake_parse_arguments(probe "" "OUTPUT_VARIABLE;RESULT_VARIABLE;ERROR_VARIABLE" "COMMAND" ${ARGN})
  set(${probe_OUTPUT_VARIABLE} " 0x000000000000000e (SONAME) Library soname: [libdw.so.1]" PARENT_SCOPE)
  set(${probe_RESULT_VARIABLE} 0 PARENT_SCOPE)
endfunction()
set(CMAKE_LIBRARY_PATH "${CMAKE_BINARY_DIR}")
cheryl_sdk_find_external(Library_dw "")
cheryl_sdk_assert_runtime_abi(Cheryl::External_Library_dw "libdw.so.1")
''')
        self.assertEqual(result.returncode, 0, result.stdout + result.stderr)


if __name__ == "__main__":
    unittest.main()
