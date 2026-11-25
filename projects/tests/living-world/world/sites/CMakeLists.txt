if(NOT TARGET Cheryl::LivingWorld::Sites)
    message(FATAL_ERROR "Sites tests require Cheryl::LivingWorld::Sites")
endif()
# Reuse the production owner; no test-owned generation or adapter implementation.
get_target_property(living_world_sites_target Cheryl::LivingWorld::Sites ALIASED_TARGET)
add_library(living-world-sites-adapter ALIAS ${living_world_sites_target})
