if(NOT TARGET Cheryl::Engine OR NOT TARGET Cheryl::Magic)
    message(FATAL_ERROR "Cheryl::LivingWorld requires Engine and Magic")
endif()

add_library(${TARGET_LIB_MODULE_LIVING_WORLD} ${CHERYL_LIBRARY_TYPE}
    src/host/host.cpp src/acquisition/delivery.cpp src/magic/contact/view.cpp
    src/story/scene/scene.cpp src/recovery/paired.cpp src/magic/authoring/authoring.cpp
    src/language/fragment.cpp src/language/projection.cpp src/language/drafts.cpp src/language/practice.cpp)
add_library(Cheryl::LivingWorld ALIAS ${TARGET_LIB_MODULE_LIVING_WORLD})
add_library(Cheryl::LivingWorld::Host ALIAS ${TARGET_LIB_MODULE_LIVING_WORLD})
add_library(Cheryl::LivingWorld::MagicAuthoring ALIAS ${TARGET_LIB_MODULE_LIVING_WORLD})
add_library(Cheryl::LivingWorld::MagicCompiler ALIAS ${TARGET_LIB_MODULE_MAGIC})
add_library(Cheryl::LivingWorld::MagicContact ALIAS ${TARGET_LIB_MODULE_MAGIC})
cheryl_register_public_component(${TARGET_LIB_MODULE_LIVING_WORLD} FEATURE CHERYL_HAS_LIVING_WORLD)
target_compile_features(${TARGET_LIB_MODULE_LIVING_WORLD} PUBLIC cxx_std_23)
target_include_directories(${TARGET_LIB_MODULE_LIVING_WORLD} PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_link_libraries(${TARGET_LIB_MODULE_LIVING_WORLD} PUBLIC Cheryl::Engine Cheryl::Magic)
set_target_properties(${TARGET_LIB_MODULE_LIVING_WORLD} PROPERTIES
    VERSION "${VERSION_PROJECT_MODULE_LIVING_WORLD}"
    OUTPUT_NAME "${OUTPUT_LIB_MODULE_LIVING_WORLD}"
    ARCHIVE_OUTPUT_DIRECTORY "${CHERYL_BUILD_ROOT}")
cheryl_configure_library(${TARGET_LIB_MODULE_LIVING_WORLD} LIVING_WORLD)

if(TARGET Cheryl::Console)
    add_subdirectory(console)
endif()
