# Compatibility source entrypoint; Startup is a public runtime module.
if(NOT TARGET Cheryl::Startup)
    add_subdirectory("${CHERYL_MODULES_SOURCE_DIR}/runtime/startup"
        "${CMAKE_CURRENT_BINARY_DIR}/module" EXCLUDE_FROM_ALL)
endif()
