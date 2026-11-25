include_guard(GLOBAL)
set(world_generation "${CHERYL_REPOSITORY_ROOT}/projects/modules/world/generation")
if(TARGET Cheryl::Generation)
    add_library(world-cave-private INTERFACE)
    target_link_libraries(world-cave-private INTERFACE Cheryl::Generation)
    target_include_directories(world-cave-private INTERFACE "${world_generation}/include/cheryl/generation")
else()
    # Explicit Generation-OFF test configurations keep their cave fixture producer.
    add_library(world-cave-private STATIC
        "${world_generation}/src/maze.cpp"
        "${world_generation}/src/random.cpp"
        "${world_generation}/src/cave.cpp")
    target_compile_features(world-cave-private PUBLIC cxx_std_23)
    target_compile_definitions(world-cave-private PUBLIC CE_GENERATION_STATIC)
    target_include_directories(world-cave-private PUBLIC
        "${world_generation}/include"
        "${world_generation}/include/cheryl/generation")
    target_link_libraries(world-cave-private PUBLIC Cheryl::Engine)
    set_target_properties(world-cave-private PROPERTIES CXX_EXTENSIONS OFF)
    if(CMAKE_CXX_COMPILER_ID MATCHES "GNU|Clang")
        target_compile_options(world-cave-private PRIVATE -Wall -Wextra -Wpedantic -Wconversion -Wsign-conversion -Werror)
    endif()
endif()
