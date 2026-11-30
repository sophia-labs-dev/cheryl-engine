if(NOT TARGET Cheryl::Engine)
    message(FATAL_ERROR "Cheryl::Generation requires Cheryl::Engine")
endif()
if(NOT TARGET Threads::Threads)
    find_package(Threads REQUIRED)
endif()

add_library(${TARGET_LIB_MODULE_GENERATION} ${CHERYL_LIBRARY_TYPE}
    src/maze.cpp src/random.cpp src/traversal.cpp src/metrics.cpp src/configuration.cpp
    src/cave.cpp src/clearance.cpp src/tunnels.cpp src/dungeon.cpp src/elevation.cpp src/tectonics.cpp
    src/drainage.cpp src/spill.cpp src/channels.cpp src/climate.cpp src/moisture.cpp
    src/moisture-kernel.cpp src/weather.cpp src/weather-kernel.cpp src/weather-forcing.cpp src/regional.cpp
    src/background-weather.cpp src/partitioned-weather.cpp src/settlement-sites.cpp src/geography.cpp src/biomes.cpp src/hex-region.cpp
    src/terrain-recipe.cpp)
add_library(Cheryl::Generation ALIAS ${TARGET_LIB_MODULE_GENERATION})
cheryl_register_public_component(${TARGET_LIB_MODULE_GENERATION} FEATURE CHERYL_HAS_GENERATION)
target_compile_features(${TARGET_LIB_MODULE_GENERATION} PUBLIC cxx_std_23)
target_compile_definitions(${TARGET_LIB_MODULE_GENERATION}
    PUBLIC CHERYL_HAS_WORLD_GEOGRAPHY=1 CHERYL_HAS_CLIMATOLOGY=1 CHERYL_HAS_HEX_REGION=1
           CHERYL_HAS_TERRAIN_RECIPE=1 CHERYL_HAS_PARTITIONED_WEATHER=1
    PRIVATE CE_GENERATION_LOGGING)
target_include_directories(${TARGET_LIB_MODULE_GENERATION}
    PUBLIC "$<BUILD_INTERFACE:${CMAKE_CURRENT_SOURCE_DIR}/include>"
    PRIVATE "${CMAKE_CURRENT_SOURCE_DIR}/include/cheryl/generation")
target_link_libraries(${TARGET_LIB_MODULE_GENERATION} PUBLIC Cheryl::Engine PRIVATE Threads::Threads)
set_target_properties(${TARGET_LIB_MODULE_GENERATION} PROPERTIES
    VERSION "${VERSION_PROJECT_MODULE_GENERATION}"
    OUTPUT_NAME "${OUTPUT_LIB_MODULE_GENERATION}"
    ARCHIVE_OUTPUT_DIRECTORY "${CHERYL_BUILD_ROOT}")
cheryl_configure_library(${TARGET_LIB_MODULE_GENERATION} GENERATION)

if(CHERYL_BUILD_TESTS)
    add_executable(cheryl-partitioned-weather-tests
        "${CHERYL_REPOSITORY_ROOT}/projects/tests/procedural-generation/partitioned-weather-tests.cpp")
    target_link_libraries(cheryl-partitioned-weather-tests PRIVATE Cheryl::Generation)
    add_test(NAME generation.partitioned_weather COMMAND cheryl-partitioned-weather-tests)
    add_executable(cheryl-world-geography-tests
        "${CHERYL_REPOSITORY_ROOT}/projects/tests/procedural-generation/world-geography-tests.cpp")
    target_link_libraries(cheryl-world-geography-tests PRIVATE Cheryl::Generation)
    add_test(NAME generation.world_geography COMMAND cheryl-world-geography-tests)
    add_executable(cheryl-hex-region-tests
        "${CHERYL_REPOSITORY_ROOT}/projects/tests/procedural-generation/hex-region-tests.cpp")
    target_link_libraries(cheryl-hex-region-tests PRIVATE Cheryl::Generation)
    add_test(NAME generation.hex_region COMMAND cheryl-hex-region-tests)
    add_executable(cheryl-terrain-recipe-tests
        "${CHERYL_REPOSITORY_ROOT}/projects/tests/procedural-generation/terrain-recipe-tests.cpp")
    target_link_libraries(cheryl-terrain-recipe-tests PRIVATE Cheryl::Generation)
    add_test(NAME generation.terrain_recipe COMMAND cheryl-terrain-recipe-tests)
endif()
