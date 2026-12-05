include_guard(GLOBAL)
include(GNUInstallDirs)
include("${CMAKE_CURRENT_LIST_DIR}/CherylRuntimeDependencies.cmake")

function(cheryl_game_owned_libraries directory result)
    get_property(targets DIRECTORY "${directory}" PROPERTY BUILDSYSTEM_TARGETS)
    set(libraries)
    foreach(target IN LISTS targets)
        get_target_property(kind "${target}" TYPE)
        if(kind MATCHES "^(SHARED|MODULE)_LIBRARY$")
            list(APPEND libraries "$<TARGET_FILE:${target}>")
        endif()
    endforeach()
    get_property(children DIRECTORY "${directory}" PROPERTY SUBDIRECTORIES)
    foreach(child IN LISTS children)
        cheryl_game_owned_libraries("${child}" child_libraries)
        list(APPEND libraries ${child_libraries})
    endforeach()
    set(${result} "${libraries}" PARENT_SCOPE)
endfunction()

function(cheryl_finalize_game_ownership)
    cheryl_game_owned_libraries("${CMAKE_SOURCE_DIR}" libraries)
    get_property(directories GLOBAL PROPERTY CHERYL_GAME_GENERATED_DIRECTORIES)
    foreach(directory IN LISTS directories)
        file(GENERATE OUTPUT "${directory}/$<CONFIG>/owned.cmake"
            CONTENT "set(CHERYL_RUNTIME_OWNED_LIBRARIES [==[${libraries}]==])\n")
    endforeach()
endfunction()

function(cheryl_install_source_notices repository component)
    install(FILES "${repository}/LICENSE" DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/cheryl"
        COMPONENT "${component}")
    install(FILES "${repository}/assets/fonts/DejaVuSansLicense.txt"
        DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/DejaVuSans" COMPONENT "${component}")
    foreach(dependency IN ITEMS ctti spdlog backward-cpp glm cli11 glfw gainput glad tgui rmlui miniaudio stb json)
        file(GLOB notices "${repository}/extern/${dependency}/LICENSE*"
            "${repository}/extern/${dependency}/license.txt" "${repository}/extern/${dependency}/copying.txt")
        foreach(notice IN LISTS notices)
            if(NOT IS_DIRECTORY "${notice}")
                install(FILES "${notice}" DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/${dependency}"
                    COMPONENT "${component}")
            endif()
        endforeach()
    endforeach()
endfunction()

function(cheryl_install_game)
    cmake_parse_arguments(PARSE_ARGV 0 game "" "TARGET;COMPONENT;NATIVE_PREFIX" "ASSETS;RUNTIME_TARGETS")
    if(game_UNPARSED_ARGUMENTS OR game_KEYWORDS_MISSING_VALUES OR NOT game_TARGET)
        message(FATAL_ERROR "cheryl_install_game requires TARGET and values for every supplied keyword")
    endif()
    if(NOT TARGET "${game_TARGET}")
        message(FATAL_ERROR "cheryl_install_game TARGET does not exist: ${game_TARGET}")
    endif()
    get_target_property(kind "${game_TARGET}" TYPE)
    get_target_property(imported "${game_TARGET}" IMPORTED)
    get_target_property(alias "${game_TARGET}" ALIASED_TARGET)
    if(NOT kind STREQUAL "EXECUTABLE" OR imported OR alias)
        message(FATAL_ERROR "cheryl_install_game TARGET must be an owned executable: ${game_TARGET}")
    endif()
    get_target_property(registered "${game_TARGET}" CHERYL_GAME_INSTALL_REGISTERED)
    if(registered)
        message(FATAL_ERROR "cheryl_install_game already registered ${game_TARGET}")
    endif()
    if(NOT WIN32 AND NOT CMAKE_SYSTEM_NAME STREQUAL "Linux")
        message(FATAL_ERROR "cheryl_install_game supports Linux and Windows")
    endif()
    foreach(directory IN ITEMS CMAKE_INSTALL_BINDIR CMAKE_INSTALL_LIBDIR CMAKE_INSTALL_DATADIR)
        if(IS_ABSOLUTE "${${directory}}" OR "${${directory}}" MATCHES "(^|/)\\.\\.(/|$)")
            message(FATAL_ERROR "cheryl_install_game requires relative install directories: ${directory}")
        endif()
    endforeach()
    if(NOT game_COMPONENT)
        set(game_COMPONENT Game)
    endif()
    if(NOT game_NATIVE_PREFIX)
        if(CHERYL_GAME_NATIVE_PREFIX)
            set(game_NATIVE_PREFIX "${CHERYL_GAME_NATIVE_PREFIX}")
        elseif(CHERYL_SDK_NATIVE_PREFIX)
            set(game_NATIVE_PREFIX "${CHERYL_SDK_NATIVE_PREFIX}")
        elseif(VCPKG_INSTALLED_DIR AND VCPKG_TARGET_TRIPLET)
            set(game_NATIVE_PREFIX "${VCPKG_INSTALLED_DIR}/${VCPKG_TARGET_TRIPLET}")
        endif()
    endif()
    if(game_NATIVE_PREFIX)
        get_filename_component(game_NATIVE_PREFIX "${game_NATIVE_PREFIX}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
    endif()
    set(game_libraries)
    set(game_directories ${Cheryl_RUNTIME_DIRECTORIES} "$<TARGET_RUNTIME_DLL_DIRS:${game_TARGET}>")
    foreach(target IN LISTS game_RUNTIME_TARGETS)
        if(NOT TARGET "${target}")
            message(FATAL_ERROR "cheryl_install_game runtime target does not exist: ${target}")
        endif()
        get_target_property(kind "${target}" TYPE)
        if(NOT kind MATCHES "^(SHARED|MODULE)_LIBRARY$")
            message(FATAL_ERROR "cheryl_install_game runtime target must be a shared library or plugin: ${target}")
        endif()
        list(APPEND game_libraries "$<TARGET_FILE:${target}>")
        list(APPEND game_directories "$<TARGET_FILE_DIR:${target}>")
        get_target_property(imported "${target}" IMPORTED)
        if(NOT imported)
            add_dependencies("${game_TARGET}" "${target}")
        endif()
    endforeach()

    set(game_asset_directory "${game_TARGET}-assets")
    set(game_generated_directory "${CMAKE_CURRENT_BINARY_DIR}/cheryl-game/${game_TARGET}")
    file(MAKE_DIRECTORY "${game_generated_directory}")
    configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/CherylGameAssets.h.in"
        "${game_generated_directory}/cheryl-game-assets.h" @ONLY)
    target_include_directories("${game_TARGET}" PRIVATE "${game_generated_directory}")
    set(game_asset_sources)
    foreach(directory IN LISTS game_ASSETS)
        get_filename_component(directory "${directory}" ABSOLUTE BASE_DIR "${CMAKE_CURRENT_SOURCE_DIR}")
        if(NOT IS_DIRECTORY "${directory}")
            message(FATAL_ERROR "cheryl_install_game ASSETS must name a directory: ${directory}")
        endif()
        list(APPEND game_asset_sources "${directory}")
        install(DIRECTORY "${directory}/" DESTINATION "${CMAKE_INSTALL_BINDIR}/${game_asset_directory}"
            COMPONENT "${game_COMPONENT}")
    endforeach()
    string(CONCAT asset_script
        "set(destination [==[$<TARGET_FILE_DIR:${game_TARGET}>/${game_asset_directory}]==])\n"
        "set(sources [==[${game_asset_sources}]==])\n"
        "set(destination_ancestor \"\${destination}\")\n"
        "set(destination_tail)\n"
        "while(NOT EXISTS \"\${destination_ancestor}\")\n"
        "  if(IS_SYMLINK \"\${destination_ancestor}\")\n"
        "    message(FATAL_ERROR \"Game asset staging destination contains a broken link: \${destination_ancestor}\")\n"
        "  endif()\n"
        "  get_filename_component(destination_parent \"\${destination_ancestor}\" DIRECTORY)\n"
        "  get_filename_component(destination_name \"\${destination_ancestor}\" NAME)\n"
        "  if(destination_parent STREQUAL destination_ancestor)\n"
        "    message(FATAL_ERROR \"Cannot resolve game asset staging destination: \${destination}\")\n"
        "  endif()\n"
        "  list(PREPEND destination_tail \"\${destination_name}\")\n"
        "  set(destination_ancestor \"\${destination_parent}\")\n"
        "endwhile()\n"
        "if(NOT IS_DIRECTORY \"\${destination_ancestor}\")\n"
        "  message(FATAL_ERROR \"Game asset staging destination is not a directory: \${destination_ancestor}\")\n"
        "endif()\n"
        "file(REAL_PATH \"\${destination_ancestor}\" destination_path)\n"
        "foreach(part IN LISTS destination_tail)\n"
        "  cmake_path(APPEND destination_path \"\${part}\")\n"
        "endforeach()\n"
        "foreach(source IN LISTS sources)\n"
        "  if(NOT IS_DIRECTORY \"\${source}\")\n"
        "    message(FATAL_ERROR \"Game asset source is not a directory: \${source}\")\n"
        "  endif()\n"
        "  file(REAL_PATH \"\${source}\" source_path)\n"
        "  if(WIN32)\n"
        "    string(TOLOWER \"\${source_path}\" source_path)\n"
        "    string(TOLOWER \"\${destination_path}\" destination_path)\n"
        "  endif()\n"
        "  cmake_path(IS_PREFIX source_path \"\${destination_path}\" NORMALIZE source_contains_destination)\n"
        "  cmake_path(IS_PREFIX destination_path \"\${source_path}\" NORMALIZE destination_contains_source)\n"
        "  if(source_contains_destination OR destination_contains_source)\n"
        "    message(FATAL_ERROR \"Game asset source overlaps its staging destination: \${source}\")\n"
        "  endif()\n"
        "endforeach()\n"
        "file(REMOVE_RECURSE \"\${destination}\")\n"
        "file(MAKE_DIRECTORY \"\${destination}\")\n"
        "foreach(source IN LISTS sources)\n"
        "  file(COPY \"\${source}/\" DESTINATION \"\${destination}\")\n"
        "endforeach()\n")
    file(GENERATE OUTPUT "${game_generated_directory}/$<CONFIG>/assets.cmake" CONTENT "${asset_script}")
    add_custom_target("${game_TARGET}-assets"
        COMMAND "${CMAKE_COMMAND}" -P "${game_generated_directory}/$<CONFIG>/assets.cmake" VERBATIM)
    add_dependencies("${game_TARGET}" "${game_TARGET}-assets")

    if(WIN32)
        set(game_runtime_directory "${CMAKE_INSTALL_BINDIR}")
    else()
        set(game_runtime_directory "${CMAKE_INSTALL_LIBDIR}/${game_TARGET}")
        file(RELATIVE_PATH game_runtime_relative "/${CMAKE_INSTALL_BINDIR}" "/${game_runtime_directory}")
        set_target_properties("${game_TARGET}" PROPERTIES
            INSTALL_RPATH "$ORIGIN/${game_runtime_relative}" INSTALL_RPATH_USE_LINK_PATH FALSE)
    endif()
    install(TARGETS "${game_TARGET}" RUNTIME DESTINATION "${CMAKE_INSTALL_BINDIR}" COMPONENT "${game_COMPONENT}")

    # The SDK carries source notices; the game carries those notices alongside
    # the selected native runtime closure, without the SDK's development files.
    get_property(game_license_directory GLOBAL PROPERTY CHERYL_GAME_LICENSE_DIRECTORY)
    if(game_license_directory)
        install(DIRECTORY "${game_license_directory}/" DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses"
            COMPONENT "${game_COMPONENT}")
    elseif(EXISTS "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/../LICENSE")
        get_filename_component(repository "${CMAKE_CURRENT_FUNCTION_LIST_DIR}/.." ABSOLUTE)
        cheryl_install_source_notices("${repository}" "${game_COMPONENT}")
    else()
        message(FATAL_ERROR "Cheryl game redistribution notices are missing from this SDK")
    endif()
    if(game_NATIVE_PREFIX AND IS_DIRECTORY "${game_NATIVE_PREFIX}/share")
        install(DIRECTORY "${game_NATIVE_PREFIX}/share/" DESTINATION "${CMAKE_INSTALL_DATADIR}/licenses/native"
            COMPONENT "${game_COMPONENT}" FILES_MATCHING PATTERN "copyright" PATTERN "LICENSE*" PATTERN "COPYING*")
    endif()
    set(game_executable "$<TARGET_FILE:${game_TARGET}>")
    configure_file("${CMAKE_CURRENT_FUNCTION_LIST_DIR}/CherylGameInstall.cmake.in"
        "${game_generated_directory}/install.in.cmake" @ONLY)
    file(GENERATE OUTPUT "${game_generated_directory}/$<CONFIG>/install.cmake"
        INPUT "${game_generated_directory}/install.in.cmake")
    install(SCRIPT "${game_generated_directory}/$<CONFIG>/install.cmake" COMPONENT "${game_COMPONENT}")
    get_property(scheduled GLOBAL PROPERTY CHERYL_GAME_OWNERSHIP_SCHEDULED)
    if(NOT scheduled)
        set_property(GLOBAL PROPERTY CHERYL_GAME_OWNERSHIP_SCHEDULED TRUE)
        cmake_language(DEFER DIRECTORY "${CMAKE_SOURCE_DIR}" CALL cheryl_finalize_game_ownership)
    endif()
    set_property(GLOBAL APPEND PROPERTY CHERYL_GAME_GENERATED_DIRECTORIES "${game_generated_directory}")
    set_property(TARGET "${game_TARGET}" PROPERTY CHERYL_GAME_INSTALL_REGISTERED TRUE)
endfunction()
