if(NOT TARGET Cheryl::LivingWorld)
    message(FATAL_ERROR "Living-world tests require CHERYL_BUILD_LIVING_WORLD")
endif()
set(magic_source "${CHERYL_REPOSITORY_ROOT}/projects/magic")
include_directories("${CMAKE_CURRENT_SOURCE_DIR}")
add_compile_definitions(LIVING_WORLD_S1="${magic_source}/fixtures/S1.verse")

add_executable(cheryl-living-world-consumer consumer/main.cpp)
target_compile_features(cheryl-living-world-consumer PRIVATE cxx_std_23)
target_compile_definitions(cheryl-living-world-consumer PRIVATE LIVING_WORLD_S1="${magic_source}/fixtures/S1.verse")
target_link_libraries(cheryl-living-world-consumer PRIVATE Cheryl::LivingWorld::Host)

cheryl_add_test_aggregate(tests-living-world OWNER)
set(CHERYL_TEST_AGGREGATE tests-living-world)
cheryl_add_test_suite(tests-living-world-joins
    SOURCES tests/host/host.cpp tests/acquisition/observation.cpp
        tests/magic-contact/contact.cpp tests/story-scene/scene.cpp tests/integration/join.cpp
        tests/integration/recovery.cpp
    LIBRARIES Cheryl::LivingWorld::Host
    DEFINITIONS LIVING_WORLD_S1="${magic_source}/fixtures/S1.verse")

add_executable(tests-living-world-allocation tests/integration/allocation.cpp)
target_compile_features(tests-living-world-allocation PRIVATE cxx_std_23)
target_compile_definitions(tests-living-world-allocation PRIVATE LIVING_WORLD_S1="${magic_source}/fixtures/S1.verse")
target_link_libraries(tests-living-world-allocation PRIVATE Cheryl::LivingWorld::Host)
add_test(NAME living_world_allocation COMMAND tests-living-world-allocation)

add_test(NAME living_world_consumer COMMAND cheryl-living-world-consumer)
add_test(NAME living_world_joins COMMAND tests-living-world-joins
    "--gtest_filter=HostFixture.*:RecoveryFixture.*:living_join.*:living_contact.*:living_scene.*:living_observation.*:living_integration.*")
set_tests_properties(living_world_allocation living_world_consumer living_world_joins
    PROPERTIES TIMEOUT 30 LABELS "living-world;joins")

add_dependencies(tests-living-world tests-living-world-joins tests-living-world-allocation
    cheryl-living-world-consumer)

add_subdirectory(tests/magic-authoring)
add_dependencies(tests-living-world tests-living-magic-authoring
    living-magic-authoring-consumer tests-living-magic-authoring-allocation)

if(CHERYL_BUILD_CONSOLE)
    add_subdirectory(tests/console)
    add_subdirectory(tools/scenarios)
    add_subdirectory(tests/scenarios)
endif()

add_subdirectory(language)

if(TARGET Cheryl::LivingWorld::Sites AND CHERYL_BUILD_SHARED_LIBS)
    add_subdirectory(tests/world-sites)
    add_dependencies(tests-living-world tests-world-sites living-world-sites-consumer)
endif()
add_dependencies(tests-living-world cheryl_language_practice cheryl_language_tests)
