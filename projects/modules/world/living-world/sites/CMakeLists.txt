if(NOT TARGET Cheryl::LivingWorld OR NOT TARGET Cheryl::Generation)
    message(FATAL_ERROR "Cheryl::LivingWorld::Sites requires LivingWorld and Generation")
endif()

add_library(${TARGET_LIB_MODULE_LIVING_WORLD_SITES} ${CHERYL_LIBRARY_TYPE} src/sites.cpp)
add_library(Cheryl::LivingWorld::Sites ALIAS ${TARGET_LIB_MODULE_LIVING_WORLD_SITES})
cheryl_register_public_component(${TARGET_LIB_MODULE_LIVING_WORLD_SITES} FEATURE CHERYL_HAS_LIVING_WORLD_SITES)
target_compile_features(${TARGET_LIB_MODULE_LIVING_WORLD_SITES} PUBLIC cxx_std_23)
target_include_directories(${TARGET_LIB_MODULE_LIVING_WORLD_SITES} PUBLIC
    "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>")
target_link_libraries(${TARGET_LIB_MODULE_LIVING_WORLD_SITES} PUBLIC Cheryl::LivingWorld Cheryl::Generation)
set_target_properties(${TARGET_LIB_MODULE_LIVING_WORLD_SITES} PROPERTIES
    VERSION "${VERSION_PROJECT_MODULE_LIVING_WORLD_SITES}"
    OUTPUT_NAME "${OUTPUT_LIB_MODULE_LIVING_WORLD_SITES}"
    ARCHIVE_OUTPUT_DIRECTORY "${CHERYL_BUILD_ROOT}")
cheryl_configure_library(${TARGET_LIB_MODULE_LIVING_WORLD_SITES} LIVING_WORLD_SITES)
