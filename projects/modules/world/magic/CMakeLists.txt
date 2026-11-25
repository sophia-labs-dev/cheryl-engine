if(NOT TARGET Cheryl::Engine)
    message(FATAL_ERROR "Cheryl::Magic requires Cheryl::Engine")
endif()

add_library(${TARGET_LIB_MODULE_MAGIC} ${CHERYL_LIBRARY_TYPE}
    src/compiler.cpp src/learning.cpp src/reference-host.cpp
    src/mechanics.cpp src/lifecycle.cpp src/slowing.cpp src/sound.cpp src/runtime.cpp)
add_library(Cheryl::Magic ALIAS ${TARGET_LIB_MODULE_MAGIC})
cheryl_register_public_component(${TARGET_LIB_MODULE_MAGIC} FEATURE CHERYL_HAS_MAGIC)
target_compile_features(${TARGET_LIB_MODULE_MAGIC} PUBLIC cxx_std_23)
target_include_directories(${TARGET_LIB_MODULE_MAGIC} PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_link_libraries(${TARGET_LIB_MODULE_MAGIC} PUBLIC Cheryl::Engine)
set_target_properties(${TARGET_LIB_MODULE_MAGIC} PROPERTIES
    VERSION "${VERSION_PROJECT_MODULE_MAGIC}"
    OUTPUT_NAME "${OUTPUT_LIB_MODULE_MAGIC}"
    ARCHIVE_OUTPUT_DIRECTORY "${CHERYL_BUILD_ROOT}")
cheryl_configure_library(${TARGET_LIB_MODULE_MAGIC} MAGIC)
