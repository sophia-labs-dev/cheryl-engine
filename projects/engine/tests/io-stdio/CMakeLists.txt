if(NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
    return()
endif()

find_package(Python3 REQUIRED COMPONENTS Interpreter)
add_executable(tests-io-stdio main.cpp)
target_link_libraries(tests-io-stdio PRIVATE Cheryl::Engine)
target_compile_features(tests-io-stdio PRIVATE cxx_std_23)
set_target_properties(tests-io-stdio PROPERTIES CXX_EXTENSIONS OFF)
if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
    target_compile_options(tests-io-stdio PRIVATE -Wall -Wextra -Wpedantic)
endif()
foreach(check IN ITEMS capture input overflow lifecycle logger pressure)
    add_test(NAME io_stdio.${check}
        COMMAND "${Python3_EXECUTABLE}" "${CMAKE_CURRENT_SOURCE_DIR}/stdio.py"
            --helper $<TARGET_FILE:tests-io-stdio> --case "${check}")
    set_tests_properties(io_stdio.${check} PROPERTIES TIMEOUT 45 LABELS "io;subprocess")
endforeach()
