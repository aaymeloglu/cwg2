cmake_minimum_required(VERSION 3.24)
project(cwg2 C CXX OBJCXX)

# An unset build type compiles with no -O flag, which runs the game 5 to 10 times slower (AI-half
# ticks of 40-400 ms, a 93 ms unit select; Stage 45 scale measurements). Default to an optimized
# build with symbols, also for a build directory configured before this default existed (FORCE over
# the empty cache entry). Pass -DCMAKE_BUILD_TYPE=Debug for an unoptimized one.
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE RelWithDebInfo CACHE STRING "Build type" FORCE)
endif()

# No fused multiply-adds (#166). The original's x87 code at 53-bit precision (_controlfp(0x10000,
# 0x30000), 4dee20 -> 4e2440) rounds each multiply and add separately. On arm64 clang contracts
# a*b-c into one fnmsub (one rounding) by default, and the attack numbers (00464f70, 00465100) are
# compared against strict thresholds, so one ulp can flip a gate.
add_compile_options(-ffp-contract=off)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_EXPORT_COMPILE_COMMANDS ON)

find_package(SDL2 REQUIRED CONFIG)

# --- Third-party: libsmacker (Smacker video decoder, LGPL-2.1) ---
include(FetchContent)
FetchContent_Declare(
  libsmacker
  GIT_REPOSITORY https://github.com/greg-kennedy/libsmacker.git
  GIT_TAG        76094fb9c8e98bd5fac982c504e8d9aeff3ece01
)
FetchContent_MakeAvailable(libsmacker)
add_library(smacker STATIC ${libsmacker_SOURCE_DIR}/smacker.c)
# SYSTEM: third-party header, exempt from our warning flags.
target_include_directories(smacker SYSTEM PUBLIC ${libsmacker_SOURCE_DIR})

# Our own code builds warning-clean; the game logic parsing untrusted 1997
# data files in later stages is exactly where -Wall -Wextra earns its keep.
add_library(cwg2_platform src/platform/framebuffer.cpp)
target_include_directories(cwg2_platform PUBLIC src)
target_compile_options(cwg2_platform PRIVATE -Wall -Wextra)

add_library(cwg2_assets src/assets/file_bytes.cpp src/assets/wav.cpp src/assets/lbm.cpp src/assets/smk_video.cpp src/assets/table.cpp src/assets/ini.cpp src/assets/pcx.cpp src/assets/parse_util.cpp)
target_include_directories(cwg2_assets PUBLIC src)
target_compile_options(cwg2_assets PRIVATE -Wall -Wextra)
target_link_libraries(cwg2_assets PUBLIC cwg2_platform PRIVATE smacker)

add_library(cwg2_gamedata src/gamedata/scenario.cpp src/gamedata/map.cpp src/gamedata/roster.cpp src/gamedata/campaign.cpp src/gamedata/spread.cpp src/gamedata/game_set.cpp src/gamedata/tileinfo.cpp src/gamedata/terrfx.cpp src/gamedata/turn_schedule.cpp src/gamedata/ftd.cpp src/gamedata/resolve_sibling.cpp src/gamedata/soundfx.cpp src/gamedata/videotable.cpp src/gamedata/aiprefs.cpp src/gamedata/branch_rank.cpp src/gamedata/vp_rules.cpp)
target_include_directories(cwg2_gamedata PUBLIC src)
target_compile_options(cwg2_gamedata PRIVATE -Wall -Wextra)
target_link_libraries(cwg2_gamedata PUBLIC cwg2_assets)

add_library(cwg2_rules src/rules/battle_state.cpp src/rules/turn.cpp src/rules/movement.cpp src/rules/movement_cost.cpp src/rules/movement_flow.cpp src/rules/orders.cpp src/rules/morale_history.cpp src/rules/attack_plan.cpp src/rules/combat.cpp src/rules/stat_roller.cpp src/rules/leader_replacement.cpp src/rules/org_chart.cpp src/rules/retreat.cpp src/rules/rout_flight.cpp src/rules/combat_eligibility.cpp src/rules/attack_steps.cpp src/rules/melee_resolution.cpp src/rules/fire_estimate.cpp src/rules/fire_terms.cpp src/rules/defenses_this_turn.cpp src/rules/presentation.cpp src/rules/ai_planner.cpp src/rules/los.cpp src/rules/indirect_fire.cpp src/rules/abatis_strip.cpp src/rules/overlay_retile.cpp src/rules/river_works.cpp src/rules/vp_accrual.cpp src/rules/board_exit.cpp src/rules/campaign_run.cpp src/rules/campaign_army.cpp src/rules/campaign_interlude.cpp src/rules/campaign_writeback.cpp src/rules/campaign_growth.cpp src/rules/armory.cpp)
target_sources(cwg2_rules PRIVATE src/rules/spotting.cpp)
target_include_directories(cwg2_rules PUBLIC src)
target_compile_options(cwg2_rules PRIVATE -Wall -Wextra)
# Pure game logic, no render/SDL/ui dependency (spec §Architecture) -- gamedata
# is the only thing it copies from.
target_link_libraries(cwg2_rules PUBLIC cwg2_gamedata)

add_library(cwg2_render src/render/blit.cpp src/render/palette.cpp)
target_include_directories(cwg2_render PUBLIC src)
target_compile_options(cwg2_render PRIVATE -Wall -Wextra)
target_link_libraries(cwg2_render PUBLIC cwg2_platform cwg2_assets)

add_library(cwg2_ui src/ui/font_atlas.cpp src/ui/widget.cpp src/ui/dialog_units.cpp src/ui/win95_style.cpp src/ui/wood_style.cpp src/ui/label.cpp src/ui/button.cpp src/ui/scrollbar.cpp src/ui/listbox.cpp src/ui/editbox.cpp src/ui/combobox.cpp src/ui/radiogroup.cpp src/ui/checkbox.cpp src/ui/menu_bar.cpp src/ui/cursor.cpp)
target_include_directories(cwg2_ui PUBLIC src)
target_compile_options(cwg2_ui PRIVATE -Wall -Wextra)
target_link_libraries(cwg2_ui PUBLIC cwg2_render)

add_library(cwg2_battle src/battle/battle_names.cpp src/battle/hex_geometry.cpp src/battle/camera.cpp src/battle/tile_set.cpp src/battle/modifier_cells.cpp src/battle/map_renderer.cpp src/battle/unit_sprites.cpp src/battle/map_bits.cpp)
target_sources(cwg2_battle PRIVATE src/battle/map_report_paint.cpp)
target_include_directories(cwg2_battle PUBLIC src)
target_compile_options(cwg2_battle PRIVATE -Wall -Wextra)
target_link_libraries(cwg2_battle PUBLIC cwg2_render cwg2_gamedata cwg2_ui cwg2_rules)

# The HD replacement videos (engine/data/video_hd, Git LFS) decode through AVFoundation; ARC owns the
# Objective-C objects. No SDL here, so tests can use it without a renderer.
add_library(cwg2_video src/platform/hd_video_reader.mm)
target_include_directories(cwg2_video PUBLIC src)
target_compile_options(cwg2_video PRIVATE -Wall -Wextra -fobjc-arc)
target_link_libraries(cwg2_video PUBLIC "-framework AVFoundation" "-framework CoreMedia" "-framework CoreVideo" "-framework Foundation")

add_library(cwg2_sdl src/platform/audio_output.cpp)
target_include_directories(cwg2_sdl PUBLIC src)
target_compile_options(cwg2_sdl PRIVATE -Wall -Wextra)
target_link_libraries(cwg2_sdl PUBLIC SDL2::SDL2)

add_library(cwg2_shell src/shell/screen_manager.cpp src/shell/music_player.cpp src/shell/sfx_player.cpp src/shell/notice.cpp src/shell/confirm_modal.cpp src/shell/name_change_modal.cpp src/shell/resupply_modal.cpp src/shell/prefs.cpp src/shell/save_file.cpp src/shell/battle_restore.cpp src/shell/smk_player.cpp src/shell/input_util.cpp src/shell/combat_log.cpp src/shell/attack_grind.cpp src/shell/screens/intro_screen.cpp src/shell/screens/credits_screen.cpp src/shell/screens/main_menu_screen.cpp src/shell/screens/select_common.cpp src/shell/screens/list_skins.cpp src/shell/screens/scenario_select_screen.cpp src/shell/screens/campaign_select_screen.cpp src/shell/screens/options_screen.cpp src/shell/screens/load_save_screen.cpp src/shell/screens/battle_screen.cpp src/shell/screens/battle_screen_input.cpp src/shell/screens/battle_screen_attack.cpp src/shell/screens/unit_cycle.cpp src/shell/screens/battle_hud.cpp src/shell/screens/briefing_screen.cpp src/shell/screens/battle_handoff.cpp src/shell/screens/report_screen.cpp src/shell/screens/command_tent_screen.cpp src/shell/screens/ai_turn_driver.cpp src/shell/campaign_flow.cpp src/shell/headless_battle.cpp src/shell/screens/campaign_end_screen.cpp src/shell/screens/hospital_report_screen.cpp src/shell/screens/armory_screen.cpp src/shell/screens/armory_paint.cpp src/shell/ui_widget_list.cpp)
target_sources(cwg2_shell PRIVATE src/shell/screens/reinforcements_report.cpp src/shell/dialog_style.cpp)
target_include_directories(cwg2_shell PUBLIC src)
target_compile_options(cwg2_shell PRIVATE -Wall -Wextra)
target_link_libraries(cwg2_shell PUBLIC cwg2_ui cwg2_gamedata cwg2_sdl cwg2_video cwg2_battle cwg2_rules)

add_executable(cwg2 src/main.cpp)
# aiprefs.txt beside the binary, as the original reads it beside Cwg2.exe (resolveExecDir's fallback;
# engine/data/aiprefs.txt is the shipped gamefiles/WIN95/aiprefs.txt with LF line endings).
# configure_file re-runs whenever the source changes; cwg2 is built in this binary dir.
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/data/aiprefs.txt ${CMAKE_CURRENT_BINARY_DIR}/aiprefs.txt COPYONLY)
# Civilwar.ini beside it too: 0045ab90 reads the [main] VP constants from the cwd's civilwar.ini
# (gamedata/vp_rules.h). engine/data/Civilwar.ini is gamefiles/WIN95/Civilwar.ini with LF line endings.
configure_file(${CMAKE_CURRENT_SOURCE_DIR}/data/Civilwar.ini ${CMAKE_CURRENT_BINARY_DIR}/Civilwar.ini COPYONLY)
# Link only the runtime data. Movies live in video_hd and saves in the user's Application Support.
file(MAKE_DIRECTORY "${CMAKE_CURRENT_BINARY_DIR}/CWG2DATA")
foreach(dir SCENARIO CAMPAIGN SPREAD SOUND PICS MUSIC)
  file(CREATE_LINK "${CMAKE_CURRENT_SOURCE_DIR}/data/CWG2DATA/${dir}"
                   "${CMAKE_CURRENT_BINARY_DIR}/CWG2DATA/${dir}" SYMBOLIC)
endforeach()
# The HD videos beside the binary too (GameDataPaths::hdVideoDir), linked rather than copied: they are 1.1 GB.
file(CREATE_LINK ${CMAKE_CURRENT_SOURCE_DIR}/data/video_hd ${CMAKE_CURRENT_BINARY_DIR}/video_hd SYMBOLIC)
target_compile_options(cwg2 PRIVATE -Wall -Wextra)
# Crash-handler backtraces (src/main.cpp crashHandler): keep debug symbols and,
# on non-Apple, export the dynamic symbol table so backtrace_symbols_fd() can
# name frames. macOS backtrace_symbols_fd names frames from the standard symbol
# table without -rdynamic (which clang/ld64 warn on), so gate it to non-Apple.
target_compile_options(cwg2 PRIVATE -g)
target_link_options(cwg2 PRIVATE -g)
if(NOT APPLE)
  target_link_options(cwg2 PRIVATE -rdynamic)
endif()
# cwg2_shell PUBLIC-links cwg2_ui, cwg2_gamedata, and cwg2_sdl (and SDL2 through
# the last), so naming it alone brings everything main.cpp needs without ld
# duplicate-archive warnings.
target_link_libraries(cwg2 PRIVATE cwg2_shell)

add_executable(cwg2tool ${CMAKE_CURRENT_SOURCE_DIR}/../tools/cwg2tool.cpp)
target_compile_options(cwg2tool PRIVATE -Wall -Wextra)
# cwg2_shell owns the lifted videoFrameDeadline (shell/smk_player) that
# cwg2tool's runVideo now calls; it PUBLIC-links cwg2_gamedata and cwg2_sdl
# (and cwg2_ui), so naming it alone brings everything the tool needs without
# ld duplicate-archive warnings.
target_link_libraries(cwg2tool PRIVATE cwg2_shell)

# --- Tests ---
include(FetchContent)
FetchContent_Declare(
  Catch2
  GIT_REPOSITORY https://github.com/catchorg/Catch2.git
  GIT_TAG        v3.7.1
)
FetchContent_MakeAvailable(Catch2)

enable_testing()
add_executable(cwg2_tests tests/sanity_test.cpp tests/framebuffer_test.cpp tests/wav_test.cpp tests/lbm_test.cpp tests/corpus_test.cpp tests/table_test.cpp tests/ini_test.cpp tests/pcx_test.cpp tests/gamedata_test.cpp tests/corpus_gamedata_test.cpp tests/game_set_test.cpp tests/roster_resolve_test.cpp tests/blit_test.cpp tests/palette_test.cpp tests/font_atlas_test.cpp tests/dialog_units_test.cpp tests/widget_test.cpp tests/win95_style_test.cpp tests/wood_style_test.cpp tests/button_test.cpp tests/scrollbar_test.cpp tests/listbox_test.cpp tests/list_skins_test.cpp tests/editbox_test.cpp tests/combobox_test.cpp tests/radio_checkbox_test.cpp tests/cursor_test.cpp tests/screen_manager_test.cpp tests/music_player_test.cpp tests/sfx_player_test.cpp tests/smk_player_test.cpp tests/smk_video_test.cpp tests/input_util_test.cpp tests/credits_test.cpp tests/main_menu_test.cpp tests/scenario_select_test.cpp tests/campaign_select_test.cpp tests/prefs_test.cpp tests/save_file_test.cpp tests/options_screen_test.cpp tests/load_save_screen_test.cpp tests/notice_test.cpp tests/tileinfo_test.cpp tests/terrfx_test.cpp tests/soundfx_test.cpp tests/corpus_battle_test.cpp tests/parse_util_test.cpp tests/hex_geometry_test.cpp tests/camera_test.cpp tests/tile_set_test.cpp tests/map_renderer_test.cpp tests/unit_sprites_test.cpp tests/map_bits_test.cpp tests/battle_screen_test.cpp tests/battle_hud_test.cpp tests/briefing_screen_test.cpp tests/battle_state_test.cpp tests/turn_test.cpp tests/movement_test.cpp tests/movement_zoc_test.cpp tests/attack_plan_test.cpp tests/stage13_corpus_test.cpp tests/orders_test.cpp tests/resupply_modal_test.cpp tests/combat_firepower_test.cpp tests/combat_firepower_context_test.cpp tests/combat_severity_test.cpp tests/leader_replacement_test.cpp tests/org_chart_test.cpp tests/combat_morale_test.cpp tests/combat_ratio_test.cpp tests/combat_dispatch_test.cpp tests/combat_harness_test.cpp tests/fire_estimate_test.cpp tests/videotable_test.cpp tests/presentation_test.cpp tests/report_screen_test.cpp tests/command_tent_test.cpp tests/menu_bar_test.cpp tests/confirm_modal_test.cpp tests/name_change_modal_test.cpp tests/aiprefs_test.cpp tests/ai_planner_test.cpp tests/ai_turn_test.cpp tests/ai_battle_e2e_test.cpp tests/menu_flow_e2e_test.cpp tests/attack_grind_test.cpp tests/melee_log_test.cpp tests/melee_oracle_test.cpp tests/melee_extraction_test.cpp tests/melee_dispatch_test.cpp tests/order_notice_screen_test.cpp tests/melee_volley_test.cpp tests/counter_battery_test.cpp tests/stat_roller_test.cpp tests/attrition_test.cpp tests/charge_test.cpp tests/charge_screen_test.cpp tests/retreat_admission_test.cpp tests/retreat_search_test.cpp tests/rout_flight_test.cpp tests/terrain_u2_test.cpp tests/los_test.cpp tests/line_of_fire_test.cpp tests/indirect_fire_screen_test.cpp tests/leader_question_screen_test.cpp tests/indirect_fire_test.cpp tests/attack_ladder_test.cpp tests/melee_ladder_screen_test.cpp tests/branch_rank_test.cpp tests/attached_org_test.cpp tests/defenses_this_turn_test.cpp tests/abatis_strip_test.cpp tests/overlay_retile_test.cpp tests/overlay_retile_corpus_test.cpp tests/river_works_corpus_test.cpp tests/river_works_test.cpp tests/river_screen_test.cpp tests/night_reload_test.cpp tests/vp_rules_test.cpp tests/melee_vp_test.cpp tests/vp_accrual_test.cpp tests/board_exit_test.cpp tests/board_exit_screen_test.cpp tests/unit_cycle_test.cpp tests/campaign_run_test.cpp tests/campaign_corpus_test.cpp tests/campaign_flow_test.cpp tests/campaign_end_screen_test.cpp tests/headless_battle_test.cpp tests/campaign_army_test.cpp tests/campaign_interlude_test.cpp tests/campaign_writeback_test.cpp tests/hospital_report_screen_test.cpp tests/campaign_growth_test.cpp tests/armory_test.cpp tests/armory_money_test.cpp tests/armory_screen_test.cpp tests/armory_paint_test.cpp tests/perf_scale_test.cpp)
# Stage 44 lane A's flee movement tests, on their own line beside the shared list.
target_sources(cwg2_tests PRIVATE tests/flee_movement_test.cpp)
target_sources(cwg2_tests PRIVATE tests/commander_test.cpp)
target_sources(cwg2_tests PRIVATE tests/spotting_test.cpp)
# Stage 49: the occupant insert 0045d430 (#234).
target_sources(cwg2_tests PRIVATE tests/occupant_order_test.cpp)
target_sources(cwg2_tests PRIVATE tests/map_reports_test.cpp)
target_sources(cwg2_tests PRIVATE tests/battle_options_test.cpp)
target_sources(cwg2_tests PRIVATE tests/battle_display_test.cpp)
target_sources(cwg2_tests PRIVATE tests/map_zoom_test.cpp)
target_sources(cwg2_tests PRIVATE tests/reinforcements_report_test.cpp)
# Stage 45: the campaign soak through the real shell (hidden, [.soak]; see the file head).
target_sources(cwg2_tests PRIVATE tests/campaign_soak_test.cpp)
# The HD replacement videos: the reader against a committed fixture, and the 141 videos against their SMKs.
target_sources(cwg2_tests PRIVATE tests/hd_video_test.cpp)
# cwg2_shell is the top-level lib the shell tests need; it PUBLIC-links cwg2_ui
# (which pulls cwg2_render) and cwg2_gamedata, both over cwg2_assets/cwg2_platform,
# plus cwg2_sdl. Naming it alone (with Catch2) keeps ld from warning about
# duplicate archives. music_player.h forward-declares AudioOutput so no test TU
# pulls <SDL.h> — SDL2 is linked but its main() shim is never triggered.
target_link_libraries(cwg2_tests PRIVATE cwg2_shell cwg2_battle Catch2::Catch2WithMain)
target_compile_definitions(cwg2_tests PRIVATE CWG2_REPO_ROOT="${CMAKE_CURRENT_SOURCE_DIR}/.."
                                              CWG2_BIN_DIR="${CMAKE_CURRENT_BINARY_DIR}")

list(APPEND CMAKE_MODULE_PATH ${catch2_SOURCE_DIR}/extras)
include(CTest)
include(Catch)
catch_discover_tests(cwg2_tests)

# Guard: catch_discover_tests's hand-rolled string escaping (in Catch2's
# CatchAddTests.cmake) can silently weld multiple test names into one bogus
# CTest entry if a TEST_CASE/SECTION name ever goes bracket-unbalanced. Fail
# the build immediately if ctest's discovered count ever stops matching the
# binary's own count, instead of letting CI quietly run fewer tests than exist.
# See cmake/CheckTestDiscoveryCount.cmake for the full mechanism.
add_custom_command(TARGET cwg2_tests POST_BUILD
  COMMAND ${CMAKE_COMMAND}
          -DTEST_EXECUTABLE=$<TARGET_FILE:cwg2_tests>
          -DBUILD_DIR=${CMAKE_BINARY_DIR}
          -P ${CMAKE_CURRENT_SOURCE_DIR}/cmake/CheckTestDiscoveryCount.cmake
  COMMENT "Verifying ctest's discovered test count matches cwg2_tests' own count"
  VERBATIM
)
