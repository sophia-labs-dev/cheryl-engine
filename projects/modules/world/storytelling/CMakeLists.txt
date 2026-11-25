if(NOT TARGET Cheryl::Engine)
    message(FATAL_ERROR "Cheryl::Storytelling requires Cheryl::Engine")
endif()

add_library(${TARGET_LIB_MODULE_STORYTELLING} ${CHERYL_LIBRARY_TYPE}
    src/validation.cpp src/encounter.cpp src/fixtures.cpp
    src/continuation.cpp src/continuation-fixtures.cpp
    src/bargain.cpp src/bargain-fixtures.cpp src/selection.cpp
    src/payoff.cpp src/play.cpp src/language.cpp src/aftermath.cpp)
add_library(Cheryl::Storytelling ALIAS ${TARGET_LIB_MODULE_STORYTELLING})
cheryl_register_public_component(${TARGET_LIB_MODULE_STORYTELLING} FEATURE CHERYL_HAS_STORYTELLING)
target_compile_features(${TARGET_LIB_MODULE_STORYTELLING} PUBLIC cxx_std_23)
target_include_directories(${TARGET_LIB_MODULE_STORYTELLING} PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_link_libraries(${TARGET_LIB_MODULE_STORYTELLING} PUBLIC Cheryl::Engine)
set_target_properties(${TARGET_LIB_MODULE_STORYTELLING} PROPERTIES
    VERSION "${VERSION_PROJECT_MODULE_STORYTELLING}"
    OUTPUT_NAME "${OUTPUT_LIB_MODULE_STORYTELLING}"
    ARCHIVE_OUTPUT_DIRECTORY "${CHERYL_BUILD_ROOT}")
cheryl_configure_library(${TARGET_LIB_MODULE_STORYTELLING} STORYTELLING)
