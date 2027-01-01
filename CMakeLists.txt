cmake_minimum_required(VERSION 3.16)
project(gamebird_shell LANGUAGES C CXX)

include(CTest)

set(CMAKE_C_STANDARD 11)
set(CMAKE_C_STANDARD_REQUIRED ON)
set(CMAKE_C_EXTENSIONS OFF)
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)

option(GBSHELL_BUILD_SERVICES "Build gblibd and gblaunch" ON)
option(GBSHELL_SPLASH_ONLY "Build only the early boot renderer and its tests" OFF)

# The initramfs renderer needs only libc. Keep it independent of the launcher,
# PNG decoding, SDL, the catalog, and networking, including at configure time.
add_library(gbsplash_pixels STATIC services/gbsplash/splash.c)
target_include_directories(gbsplash_pixels PUBLIC services/gbsplash)
target_compile_options(gbsplash_pixels PRIVATE -Wall -Wextra -Wpedantic)
add_executable(gbsplash services/gbsplash/main.c)
target_link_libraries(gbsplash PRIVATE gbsplash_pixels)
target_compile_options(gbsplash PRIVATE -Wall -Wextra -Wpedantic)

if(BUILD_TESTING)
  add_executable(splash_renderer_test tests/splash_renderer_test.c)
  target_link_libraries(splash_renderer_test PRIVATE gbsplash_pixels)
  target_compile_options(splash_renderer_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME splash_renderer_test COMMAND splash_renderer_test)
  add_test(NAME splash_image_validation
    COMMAND gbsplash --check-image ${CMAKE_CURRENT_SOURCE_DIR}/assets/boot/splash.rgb565)
  find_package(Python3 COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    add_test(NAME splash_cli_test
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/splash_cli_test.py $<TARGET_FILE:gbsplash>)
    add_test(NAME shell_display_test
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/shell_display_test.py)
    add_test(NAME tv_mode_display_test
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/tv_mode_display_test.py)
    add_test(NAME boot_splash_install_test
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/boot_splash_install_test.py)
    # Pillow is a developer-only dependency for changing artwork. It is not
    # required on a device installing the committed, preconverted boot image.
    execute_process(COMMAND ${Python3_EXECUTABLE} -c "import PIL"
      RESULT_VARIABLE GBSPLASH_PIL_STATUS OUTPUT_QUIET ERROR_QUIET)
    if(GBSPLASH_PIL_STATUS EQUAL 0)
      add_test(NAME boot_splash_asset_test
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/boot_splash_asset_test.py)
      set_tests_properties(boot_splash_asset_test PROPERTIES SKIP_RETURN_CODE 77)
    endif()
  endif()
endif()

if(GBSHELL_SPLASH_ONLY)
  return()
endif()

# Kit updates remove the optional theme before compiling. Keep the original
# Tweetrix PNG in the executable, including on cross builds without host tools.
set(TWEETRIX_PNG "${CMAKE_CURRENT_SOURCE_DIR}/assets/ui/Tweetrix.png")
set_property(DIRECTORY APPEND PROPERTY CMAKE_CONFIGURE_DEPENDS "${TWEETRIX_PNG}")
file(READ "${TWEETRIX_PNG}" TWEETRIX_HEX HEX)
string(REGEX REPLACE "(..)" "0x\\1," TWEETRIX_BYTES "${TWEETRIX_HEX}")
file(GENERATE OUTPUT "${CMAKE_CURRENT_BINARY_DIR}/tweetrix.png.inc" CONTENT "${TWEETRIX_BYTES}\n")
set_property(SOURCE src/ui/widgets/chrome.cpp APPEND PROPERTY INCLUDE_DIRECTORIES "${CMAKE_CURRENT_BINARY_DIR}")

set(GBSHELL_BUILD_COMMIT "" CACHE STRING "Commit used for this shell build")
if(NOT GBSHELL_BUILD_COMMIT)
  execute_process(COMMAND git rev-parse HEAD WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}"
    OUTPUT_VARIABLE GBSHELL_SOURCE_COMMIT OUTPUT_STRIP_TRAILING_WHITESPACE ERROR_QUIET)
else()
  set(GBSHELL_SOURCE_COMMIT "${GBSHELL_BUILD_COMMIT}")
endif()
if(NOT GBSHELL_SOURCE_COMMIT MATCHES "^[0-9a-f]+$")
  set(GBSHELL_SOURCE_COMMIT "unknown")
endif()
add_compile_definitions(GBSHELL_BUILD_COMMIT="${GBSHELL_SOURCE_COMMIT}")

find_package(PkgConfig REQUIRED)
pkg_check_modules(SDL2 REQUIRED IMPORTED_TARGET sdl2)
pkg_check_modules(CURL REQUIRED IMPORTED_TARGET libcurl)
find_package(PNG REQUIRED)
find_package(JPEG REQUIRED)
find_package(OpenSSL REQUIRED COMPONENTS Crypto)
find_package(Threads REQUIRED)
find_library(LIBARCHIVE_LIBRARY NAMES archive)
if(NOT LIBARCHIVE_LIBRARY)
  find_file(LIBARCHIVE_LIBRARY NAMES libarchive.so.13
    PATHS /lib/${CMAKE_LIBRARY_ARCHITECTURE} /usr/lib/${CMAKE_LIBRARY_ARCHITECTURE})
endif()
if(NOT LIBARCHIVE_LIBRARY)
  message(FATAL_ERROR "libarchive is required for native Nest game packages")
endif()

add_library(gbshell_package STATIC src/nest/package.cpp)
target_include_directories(gbshell_package PUBLIC src)
target_compile_options(gbshell_package PRIVATE -Wall -Wextra -Wpedantic)

add_library(gbshell_nest STATIC src/nest/service.cpp)
target_include_directories(gbshell_nest PUBLIC src)
target_link_libraries(gbshell_nest PUBLIC gbshell_package PkgConfig::CURL OpenSSL::Crypto ${LIBARCHIVE_LIBRARY})
target_compile_options(gbshell_nest PRIVATE -Wall -Wextra -Wpedantic)

find_library(SQLITE3_LIBRARY NAMES sqlite3)
if(NOT SQLITE3_LIBRARY)
  find_file(SQLITE3_LIBRARY NAMES libsqlite3.so.0
    PATHS /lib/x86_64-linux-gnu /usr/lib/x86_64-linux-gnu /lib/arm-linux-gnueabihf /usr/lib/arm-linux-gnueabihf
  )
endif()

if(BUILD_TESTING)
  add_executable(readable_text_test
    tests/readable_text_test.cpp
    src/ui/widgets/text.cpp
    src/render/surface_240.cpp
  )
  target_include_directories(readable_text_test PRIVATE src)
  target_compile_options(readable_text_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME readable_text_test COMMAND readable_text_test)

  add_executable(launch_config_test
    tests/launch_config_test.cpp
    src/core/launch_config.cpp
    src/core/logging.cpp
    src/core/time.cpp
    src/db/db.cpp
  )
  target_include_directories(launch_config_test PRIVATE src)
  target_link_libraries(launch_config_test PRIVATE ${SQLITE3_LIBRARY} gbshell_package)
  target_compile_options(launch_config_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME launch_config_test COMMAND launch_config_test)

  add_executable(retroarch_input_test
    tests/retroarch_input_test.cpp
    src/core/retroarch_input.cpp
  )
  target_include_directories(retroarch_input_test PRIVATE src)
  target_compile_options(retroarch_input_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME retroarch_input_test COMMAND retroarch_input_test)

  add_executable(library_scan_test
    tests/library_scan_test.cpp
    src/core/logging.cpp
    src/core/time.cpp
    src/db/db.cpp
    src/db/queries.cpp
  )
  target_include_directories(library_scan_test PRIVATE src)
  target_link_libraries(library_scan_test PRIVATE ${SQLITE3_LIBRARY})
  target_compile_options(library_scan_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME library_scan_test COMMAND library_scan_test)

  add_executable(library_views_test
    tests/library_views_test.cpp
    src/core/logging.cpp
    src/core/time.cpp
    src/db/db.cpp
  )
  target_include_directories(library_views_test PRIVATE src)
  target_link_libraries(library_views_test PRIVATE ${SQLITE3_LIBRARY})
  target_compile_options(library_views_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME library_views_test COMMAND library_views_test)

  add_executable(image_cache_test
    tests/image_cache_test.cpp
    src/render/image_cache.cpp
    src/render/surface_240.cpp
  )
  target_include_directories(image_cache_test PRIVATE src)
  target_link_libraries(image_cache_test PRIVATE PNG::PNG JPEG::JPEG)
  target_compile_options(image_cache_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME image_cache_test COMMAND image_cache_test)

  add_executable(browser_screens_test
    tests/browser_screens_test.cpp
    src/ui/screens/systems.cpp
    src/ui/screens/game_list.cpp
    src/ui/widgets/list.cpp
    src/ui/widgets/chrome.cpp
    src/ui/widgets/text.cpp
    src/render/image_cache.cpp
    src/render/surface_240.cpp
    src/render/theme.cpp
  )
  target_include_directories(browser_screens_test PRIVATE src)
  target_link_libraries(browser_screens_test PRIVATE PNG::PNG JPEG::JPEG)
  target_compile_options(browser_screens_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME browser_screens_test COMMAND browser_screens_test)
  set_tests_properties(browser_screens_test PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")

  add_executable(artwork_index_test
    tests/artwork_index_test.cpp
    src/core/logging.cpp
    src/core/time.cpp
    src/db/db.cpp
    src/db/queries.cpp
    src/scrape/jobs.cpp
    src/scrape/providers/provider_none.cpp
    src/scrape/providers/provider_local_dat.cpp
    src/scrape/providers/provider_libretro.cpp
    src/platform/proc.cpp
  )
  target_include_directories(artwork_index_test PRIVATE src)
  target_link_libraries(artwork_index_test PRIVATE ${SQLITE3_LIBRARY})
  target_compile_options(artwork_index_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME artwork_index_test COMMAND artwork_index_test)

  add_executable(libretro_scraper_test
    tests/libretro_scraper_test.cpp
    src/scrape/providers/provider_libretro.cpp
    src/platform/proc.cpp
  )
  target_include_directories(libretro_scraper_test PRIVATE src)
  target_compile_options(libretro_scraper_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME libretro_scraper_test COMMAND libretro_scraper_test)

  add_executable(battery_status_test
    tests/battery_status_test.cpp
    src/core/battery_status.cpp
  )
  target_include_directories(battery_status_test PRIVATE src)
  target_compile_options(battery_status_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME battery_status_test COMMAND battery_status_test)

  add_executable(ui_state_test
    tests/ui_state_test.cpp
    src/ui/ui_state.cpp
  )
  target_include_directories(ui_state_test PRIVATE src)
  target_compile_options(ui_state_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME ui_state_test COMMAND ui_state_test)

  add_executable(evdev_input_test tests/evdev_input_test.cpp src/core/logging.cpp src/core/time.cpp)
  target_include_directories(evdev_input_test PRIVATE src)
  target_compile_options(evdev_input_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME evdev_input_test COMMAND evdev_input_test)

  # Device-only integration probe. It is intentionally not registered with
  # CTest because creating a temporary uinput device requires root on Linux.
  add_executable(evdev_hotplug_integration
    tests/evdev_hotplug_integration.cpp
    src/platform/input_evdev.cpp
    src/core/logging.cpp
    src/core/time.cpp
  )
  target_include_directories(evdev_hotplug_integration PRIVATE src)
  target_compile_options(evdev_hotplug_integration PRIVATE -Wall -Wextra -Wpedantic)
endif()
if(NOT SQLITE3_LIBRARY)
  message(FATAL_ERROR "SQLite runtime library not found (expected libsqlite3)")
endif()

set(GBSHELL_DB_SOURCES
  src/db/db.cpp
  src/db/queries.cpp
)

add_library(gbshell_runtime OBJECT
  src/platform/console.cpp
  src/ui/idle.cpp
  src/core/time.cpp
  src/core/logging.cpp
  src/core/battery_status.cpp
  src/core/launch_config.cpp
  src/core/play_session.cpp
  src/core/retroarch_input.cpp
  src/core/settings.cpp
  src/ui/ui_state.cpp
  src/ui/menu_motion.cpp
  src/ui/screens/home.cpp
  src/ui/screens/systems.cpp
  src/ui/screens/game_list.cpp
  src/ui/screens/details.cpp
  src/ui/screens/settings.cpp
  src/ui/screens/scrape.cpp
  src/ui/screens/tools.cpp
  src/ui/screens/wifi.cpp
  src/ui/screens/update.cpp
  src/ui/screens/nest.cpp
  src/ui/screens/setup.cpp
  src/ui/screens/network_access.cpp
  src/ui/widgets/list.cpp
  src/ui/widgets/chrome.cpp
  src/ui/widgets/grid.cpp
  src/ui/widgets/text.cpp
  src/ui/widgets/image.cpp
  src/render/surface_240.cpp
  src/render/glyph_cache.cpp
  src/render/image_cache.cpp
  src/render/theme.cpp
  src/platform/platform_sdl.cpp
  src/platform/platform_fbdev.cpp
  src/platform/input_sdl.cpp
  src/platform/input_evdev.cpp
  src/platform/audio_sdl.cpp
  src/platform/volume.cpp
  src/platform/battery_ina219.cpp
  src/platform/proc.cpp
  ${GBSHELL_DB_SOURCES}
  src/scrape/jobs.cpp
  src/scrape/providers/provider_none.cpp
  src/scrape/providers/provider_screenscraper.cpp
  src/scrape/providers/provider_libretro.cpp
  src/scrape/providers/provider_local_dat.cpp
)

# The Libretro catalog provider is only used while metadata is refreshed. On
# memory-constrained Pi Zero 2 W builds, compiling this large translation unit
# with optimisation can exceed available RAM. Keep the runtime shell optimised
# while compiling this background-only provider without optimisation.
set_source_files_properties(
  src/main.cpp
  src/scrape/providers/provider_libretro.cpp
  PROPERTIES COMPILE_OPTIONS "-O0")

target_include_directories(gbshell_runtime PUBLIC src)
target_link_libraries(gbshell_runtime PUBLIC PkgConfig::SDL2 ${SQLITE3_LIBRARY} PNG::PNG JPEG::JPEG ZLIB::ZLIB gbshell_nest Threads::Threads)
target_compile_options(gbshell_runtime PRIVATE -Wall -Wextra -Wpedantic)

add_executable(gbshell src/main.cpp)
target_link_libraries(gbshell PRIVATE gbshell_runtime)
target_compile_options(gbshell PRIVATE -Wall -Wextra -Wpedantic)

option(GBSHELL_TEST_SAMBA_VM "Build the opt-in disposable VM share check" OFF)
if(GBSHELL_TEST_SAMBA_VM)
  add_executable(network_access_vm EXCLUDE_FROM_ALL tests/network_access_test.cpp)
  target_compile_definitions(network_access_vm PRIVATE GBSHELL_TEST_SAMBA_VM)
  target_link_libraries(network_access_vm PRIVATE gbshell_runtime)
  target_compile_options(network_access_vm PRIVATE -Wall -Wextra -Wpedantic)
endif()

add_executable(pack_wallpaper EXCLUDE_FROM_ALL tools/handheld/pack_wallpaper.cpp
  src/render/image_cache.cpp src/render/surface_240.cpp)
target_include_directories(pack_wallpaper PRIVATE src)
target_link_libraries(pack_wallpaper PRIVATE PNG::PNG JPEG::JPEG ZLIB::ZLIB)
if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
  add_executable(menu_replay EXCLUDE_FROM_ALL tools/handheld/menu_replay.cpp)
  target_link_libraries(menu_replay PRIVATE gbshell_runtime ZLIB::ZLIB)
endif()

if(GBSHELL_BUILD_SERVICES)
  add_executable(gbhud
    services/gbhud/main.cpp
    src/core/logging.cpp
    src/core/time.cpp
    src/platform/input_evdev.cpp
    src/platform/proc.cpp
    src/platform/volume.cpp
  )
  target_include_directories(gbhud PRIVATE src)
  target_compile_options(gbhud PRIVATE -Wall -Wextra -Wpedantic)

  add_executable(gblibd
    services/gblibd/main.cpp
    src/core/time.cpp
    src/core/logging.cpp
    ${GBSHELL_DB_SOURCES}
    src/scrape/jobs.cpp
    src/scrape/providers/provider_none.cpp
    src/scrape/providers/provider_local_dat.cpp
    src/scrape/providers/provider_libretro.cpp
    src/platform/proc.cpp
  )
  target_include_directories(gblibd PRIVATE src)
  target_link_libraries(gblibd PRIVATE ${SQLITE3_LIBRARY})

  add_executable(gblaunch
    services/gblaunch/main.cpp
    src/core/launch_config.cpp
    src/core/play_session.cpp
    src/core/logging.cpp
    src/core/time.cpp
    src/platform/proc.cpp
    src/db/db.cpp
  )
  target_include_directories(gblaunch PRIVATE src)
  target_link_libraries(gblaunch PRIVATE ${SQLITE3_LIBRARY} gbshell_package)

  target_compile_options(gblibd PRIVATE -Wall -Wextra -Wpedantic)
  target_compile_options(gblaunch PRIVATE -Wall -Wextra -Wpedantic)
endif()

if(BUILD_TESTING)
  if(CMAKE_SYSTEM_NAME STREQUAL "Linux")
    add_executable(handheld_test tests/handheld_test.cpp)
    target_include_directories(handheld_test PRIVATE services)
    target_link_libraries(handheld_test PRIVATE gbshell_runtime ZLIB::ZLIB)
    target_compile_options(handheld_test PRIVATE -Wall -Wextra -Wpedantic -UNDEBUG)
    add_test(NAME handheld_test COMMAND handheld_test)
    set_tests_properties(handheld_test PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
    pkg_check_modules(N64_SPI QUIET IMPORTED_TARGET libdrm gbm)
    if(N64_SPI_FOUND)
      add_executable(n64_spi_test tests/n64_spi_test.c)
      target_link_libraries(n64_spi_test PRIVATE PkgConfig::N64_SPI Threads::Threads ${CMAKE_DL_LIBS})
      target_compile_options(n64_spi_test PRIVATE -Wall -Wextra -UNDEBUG)
      add_test(NAME n64_spi_test COMMAND n64_spi_test)
    endif()
  endif()
  add_executable(ui_preview tools/ui_preview.cpp)
  target_link_libraries(ui_preview PRIVATE gbshell_runtime)

  add_executable(menu_feedback_test tests/menu_feedback_test.cpp)
  target_link_libraries(menu_feedback_test PRIVATE gbshell_runtime)
  target_compile_options(menu_feedback_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME menu_feedback_test COMMAND menu_feedback_test)

  add_executable(nest_service_test tests/nest_service_test.cpp)
  target_link_libraries(nest_service_test PRIVATE gbshell_nest)
  target_compile_options(nest_service_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME nest_service_test COMMAND nest_service_test)

  add_executable(nest_package_test tests/nest_package_test.cpp
    src/platform/proc.cpp ${GBSHELL_DB_SOURCES} src/core/logging.cpp src/core/time.cpp)
  target_link_libraries(nest_package_test PRIVATE gbshell_nest ${SQLITE3_LIBRARY})
  target_compile_options(nest_package_test PRIVATE -Wall -Wextra -Wpedantic)
  if(GBSHELL_BUILD_SERVICES)
    add_test(NAME nest_package_test COMMAND nest_package_test $<TARGET_FILE:gblaunch>)
    add_dependencies(nest_package_test gblaunch)
  else()
    add_test(NAME nest_package_test COMMAND nest_package_test)
  endif()

  add_executable(nest_ui_test tests/nest_ui_test.cpp
    src/ui/widgets/list.cpp src/ui/widgets/text.cpp
    src/ui/widgets/chrome.cpp
    src/render/image_cache.cpp src/render/surface_240.cpp src/render/theme.cpp)
  target_link_libraries(nest_ui_test PRIVATE gbshell_nest PNG::PNG JPEG::JPEG Threads::Threads)
  target_compile_options(nest_ui_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME nest_ui_test COMMAND nest_ui_test)

  add_executable(play_session_test tests/play_session_test.cpp
    src/core/play_session.cpp src/core/launch_config.cpp src/db/db.cpp
    src/core/logging.cpp src/core/time.cpp)
  target_include_directories(play_session_test PRIVATE src)
  target_link_libraries(play_session_test PRIVATE ${SQLITE3_LIBRARY} gbshell_package)
  target_compile_options(play_session_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME play_session_test COMMAND play_session_test)

  foreach(screen IN ITEMS setup network_access)
    add_executable(${screen}_test tests/${screen}_test.cpp)
    target_link_libraries(${screen}_test PRIVATE gbshell_runtime)
    target_compile_options(${screen}_test PRIVATE -Wall -Wextra -Wpedantic)
    add_test(NAME ${screen}_test COMMAND ${screen}_test)
  endforeach()

  add_executable(idle_test tests/idle_test.cpp)
  target_link_libraries(idle_test PRIVATE gbshell_runtime)
  add_test(NAME idle_test COMMAND idle_test)
  add_executable(console_test tests/console_test.cpp src/platform/console.cpp)
  target_include_directories(console_test PRIVATE src)
  target_link_libraries(console_test PRIVATE util)
  add_test(NAME console_test COMMAND console_test)
  add_executable(shell_flow_test tests/shell_flow_test.cpp)
  set_source_files_properties(tests/shell_flow_test.cpp PROPERTIES COMPILE_OPTIONS "-O0")
  target_include_directories(shell_flow_test PRIVATE src)
  target_link_libraries(shell_flow_test PRIVATE gbshell_runtime)
  target_compile_options(shell_flow_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME shell_flow_test COMMAND shell_flow_test)
  set_tests_properties(shell_flow_test PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
  add_executable(console_art_test tests/console_art_test.cpp)
  set_source_files_properties(tests/console_art_test.cpp PROPERTIES COMPILE_OPTIONS "-O0")
  target_include_directories(console_art_test PRIVATE src)
  target_link_libraries(console_art_test PRIVATE gbshell_runtime)
  target_compile_options(console_art_test PRIVATE -Wall -Wextra -Wpedantic)
  add_test(NAME console_art_test COMMAND console_art_test)
  set_tests_properties(console_art_test PROPERTIES WORKING_DIRECTORY "${CMAKE_CURRENT_SOURCE_DIR}")
endif()

if(BUILD_TESTING)
  find_package(Python3 COMPONENTS Interpreter)
  if(Python3_Interpreter_FOUND)
    foreach(feature IN ITEMS identity access install_setup check_kit_image grow_data kit_initramfs kit_assembly)
      add_test(NAME ${feature}_test
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/${feature}_test.py)
    endforeach()
    add_test(NAME kit_upgrade_test
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/kit_upgrade_test.py)
    add_test(NAME updater_test
      COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/updater_test.py ${CMAKE_CURRENT_SOURCE_DIR}/scripts/gamebird-updater.sh)
    if(GBSHELL_BUILD_SERVICES)
      add_test(NAME n64_test
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/n64_test.py $<TARGET_FILE:gblaunch>)
      add_test(NAME gblaunch_session_test
        COMMAND ${Python3_EXECUTABLE} ${CMAKE_CURRENT_SOURCE_DIR}/tests/gblaunch_session_test.py $<TARGET_FILE:gblaunch>)
    endif()
  endif()
endif()
