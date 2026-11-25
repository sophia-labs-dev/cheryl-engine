#pragma once

/** @file
 * @brief Public module APIs selected by linked Cheryl targets.
 * CHERYL_HAS_* flags come from linked module targets. False/absent flags omit the corresponding header; this umbrella does not build or select a backend.
 * @see [Selection and integration](cheryl-guide:modules/index)
 */

#if defined(CHERYL_HAS_STARTUP) && CHERYL_HAS_STARTUP
#include <cheryl/modules/startup.h>
#endif

#if defined(CHERYL_HAS_WORKERS) && CHERYL_HAS_WORKERS
#include <cheryl/modules/workers.h>
#endif

#if defined(CHERYL_HAS_DEBUG_TERMINAL_LINUX) && CHERYL_HAS_DEBUG_TERMINAL_LINUX
#include <cheryl/modules/debug-terminal-linux.h>
#endif

#if defined(CHERYL_HAS_NATIVE_GLFW) && CHERYL_HAS_NATIVE_GLFW
#include <cheryl/modules/native-glfw.h>
#endif

#if defined(CHERYL_HAS_OPENGL) && CHERYL_HAS_OPENGL
#include <cheryl/modules/opengl.h>
#endif

#if defined(CHERYL_HAS_UI_TGUI) && CHERYL_HAS_UI_TGUI
#include <cheryl/modules/tgui.h>
#endif

#if defined(CHERYL_HAS_UI_RMLUI) && CHERYL_HAS_UI_RMLUI
#include <cheryl/modules/rmlui.h>
#endif

#if defined(CHERYL_HAS_AUDIO_MINIAUDIO) && CHERYL_HAS_AUDIO_MINIAUDIO
#include <cheryl/modules/miniaudio.h>
#endif

#if defined(CHERYL_HAS_GENERATION) && CHERYL_HAS_GENERATION
#include <cheryl/generation.h>
#endif

#if defined(CHERYL_HAS_MAGIC) && CHERYL_HAS_MAGIC
#include <cheryl/magic.h>
#endif

#if defined(CHERYL_HAS_STORYTELLING) && CHERYL_HAS_STORYTELLING
#include <cheryl/storytelling.h>
#endif

#if defined(CHERYL_HAS_LIVING_WORLD) && CHERYL_HAS_LIVING_WORLD
#include <cheryl/living-world.h>
#endif

#if defined(CHERYL_HAS_LIVING_WORLD_SITES) && CHERYL_HAS_LIVING_WORLD_SITES
#include <cheryl/living-world/sites/sites.h>
#endif

#if defined(CHERYL_HAS_LIVING_WORLD_CONSOLE) && CHERYL_HAS_LIVING_WORLD_CONSOLE
#include <cheryl/living-world/console.h>
#endif
