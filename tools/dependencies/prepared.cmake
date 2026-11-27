# Use with CMAKE_PROJECT_INCLUDE after preparing the shared dependency prefix.
# Existing application-provided targets take precedence over this convenience integration.
if(NOT PROJECT_NAME STREQUAL "cheryl" AND NOT PROJECT_NAME STREQUAL "cheryl_workers_module")
    return()
endif()
include("${CMAKE_CURRENT_LIST_DIR}/../../cmake/CherylNativePackages.cmake")
set(cheryl_prepared_prefix "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}")
if(NOT IS_DIRECTORY "${cheryl_prepared_prefix}/lib")
    message(FATAL_ERROR "The prepared dependency helper requires VCPKG_INSTALLED_DIR and VCPKG_TARGET_TRIPLET")
endif()

if(PROJECT_NAME STREQUAL "cheryl" AND WIN32 AND
        NOT TARGET harfbuzz::harfbuzz AND NOT TARGET harfbuzz)
    cheryl_import_native_package(HarfBuzz cheryl_prepared_harfbuzz imported
        PREFIX "${cheryl_prepared_prefix}")
    if(NOT imported)
        message(FATAL_ERROR "The prepared dependency prefix lacks HarfBuzz headers, import library or runtime")
    endif()
    add_library(harfbuzz::harfbuzz ALIAS cheryl_prepared_harfbuzz)
endif()

if((NOT DEFINED CHERYL_BUILD_WORKERS OR CHERYL_BUILD_WORKERS) AND
        (NOT DEFINED CHERYL_BUILD_WORKER_TOPOLOGY_HWLOC OR CHERYL_BUILD_WORKER_TOPOLOGY_HWLOC) AND
        NOT CHERYL_HWLOC_TARGET AND NOT TARGET cheryl_prepared_hwloc)
    set(cheryl_prepared_existing_hwloc OFF)
    foreach(candidate IN ITEMS hwloc::hwloc HWLOC::hwloc unofficial::hwloc::hwloc hwloc)
        if(TARGET "${candidate}")
            set(cheryl_prepared_existing_hwloc ON)
        endif()
    endforeach()
    if(NOT cheryl_prepared_existing_hwloc)
        cheryl_import_native_package(Hwloc cheryl_prepared_hwloc imported
            PREFIX "${cheryl_prepared_prefix}")
        if(NOT imported)
            message(FATAL_ERROR "The prepared dependency prefix lacks hwloc headers, library or runtime")
        endif()
        set(CHERYL_HWLOC_TARGET cheryl_prepared_hwloc)
    endif()
endif()

if(PROJECT_NAME STREQUAL "cheryl" AND WIN32 AND (NOT DEFINED CHERYL_BUILD_NATIVE_GLFW OR CHERYL_BUILD_NATIVE_GLFW) AND
        (NOT DEFINED CHERYL_NATIVE_INPUT OR CHERYL_NATIVE_INPUT) AND NOT TARGET hidapi::hidapi)
    # Gainput forces native HID on for Windows. Its later FetchContent request
    # reuses this declaration and the prepared package rather than downloading.
    include(FetchContent)
    FetchContent_Declare(hidapi FIND_PACKAGE_ARGS CONFIG REQUIRED)
    FetchContent_MakeAvailable(hidapi)
endif()
