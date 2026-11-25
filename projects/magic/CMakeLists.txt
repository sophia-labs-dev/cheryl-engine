if(NOT TARGET Cheryl::Magic)
    message(FATAL_ERROR "Magic examples and tests require CHERYL_BUILD_MAGIC")
endif()
# Compatibility names for the prototype callers all consume the SDK owner.
add_library(magic_compiler ALIAS ${TARGET_LIB_MODULE_MAGIC})
add_library(magic_reference_host ALIAS ${TARGET_LIB_MODULE_MAGIC})
add_library(magic_learning ALIAS ${TARGET_LIB_MODULE_MAGIC})

add_executable(magic_inspect src/main.cpp)
target_link_libraries(magic_inspect PRIVATE Cheryl::Magic)
foreach(entry
    "checks|compiler|contracts" "caller_checks|caller|callers"
    "host_checks|reference-host|host_contracts" "engraving_checks|engraving|engraving_contracts"
    "learning_checks|learning|learning_contracts" "annular_checks|annular|annular_contracts"
    "perception_checks|perception|perception_contracts" "mechanics_checks|mechanics|mechanics_contracts"
    "lifecycle_checks|lifecycle|lifecycle_contracts" "interruption_checks|interruption|interruption_contracts"
    "slow_checks|slowing|slow_contracts" "sound_checks|sound|sound_contracts")
    string(REPLACE "|" ";" fields "${entry}")
    list(GET fields 0 executable)
    list(GET fields 1 source)
    list(GET fields 2 test)
    add_executable(magic_${executable} tests/${source}.cpp)
    target_link_libraries(magic_${executable} PRIVATE Cheryl::Magic)
    target_compile_definitions(magic_${executable} PRIVATE MAGIC_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
    add_test(NAME magic_${test} COMMAND magic_${executable})
    set_tests_properties(magic_${test} PROPERTIES TIMEOUT 30 LABELS "magic")
endforeach()
foreach(demo reference engraving learning annular perception mechanics material lifecycle interruption slow sound)
    add_executable(magic_${demo}_demo src/${demo}-demo.cpp)
    target_link_libraries(magic_${demo}_demo PRIVATE Cheryl::Magic)
    target_compile_definitions(magic_${demo}_demo PRIVATE MAGIC_FIXTURE_DIR="${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
    add_test(NAME magic_${demo}_caller COMMAND magic_${demo}_demo)
    set_tests_properties(magic_${demo}_caller PROPERTIES TIMEOUT 30 LABELS "magic")
endforeach()
foreach(fixture S1 S2 S3 S4 S5 mixed-schools)
    add_test(NAME magic_inspect_${fixture} COMMAND magic_inspect "${CMAKE_CURRENT_SOURCE_DIR}/fixtures/${fixture}.verse")
    set_tests_properties(magic_inspect_${fixture} PROPERTIES TIMEOUT 10 LABELS "magic")
endforeach()
find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_test(NAME magic_cli COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/tests/cli.py"
    "$<TARGET_FILE:magic_inspect>" "${CMAKE_CURRENT_SOURCE_DIR}/fixtures")
set_tests_properties(magic_cli PROPERTIES TIMEOUT 30 LABELS "magic")
