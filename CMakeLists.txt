cmake_minimum_required(VERSION 3.20)
project(spark VERSION 0.3.0 LANGUAGES C CXX)

# SPARK_PLATFORM:
#   desktop - SDL window on your PC, uses system SDL2 + SDL2_ttf (for development)
#   mister  - static armv7 binary that draws to /dev/fb0 on a MiSTer
set(SPARK_PLATFORM "desktop" CACHE STRING "desktop or mister")
set_property(CACHE SPARK_PLATFORM PROPERTY STRINGS desktop mister)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
if(NOT CMAKE_BUILD_TYPE)
  set(CMAKE_BUILD_TYPE Release)
endif()

# ---------------------------------------------------------------------------
# Fonts are compiled into the binary so Spark runs from any folder.
# ---------------------------------------------------------------------------
set(SPARK_FONTS
  ${CMAKE_SOURCE_DIR}/assets/fonts/Inter-Regular.ttf
  ${CMAKE_SOURCE_DIR}/assets/fonts/Inter-SemiBold.ttf
  ${CMAKE_SOURCE_DIR}/assets/fonts/Inter-ExtraBold.ttf
  ${CMAKE_SOURCE_DIR}/assets/fonts/Silkscreen-Regular.ttf)
set(EMBED_CPP ${CMAKE_BINARY_DIR}/embedded_fonts.cpp)
string(REPLACE ";" "," SPARK_FONTS_ARG "${SPARK_FONTS}")
add_custom_command(
  OUTPUT ${EMBED_CPP}
  COMMAND ${CMAKE_COMMAND} -DOUT=${EMBED_CPP} "-DFILES=${SPARK_FONTS_ARG}"
          -P ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
  DEPENDS ${SPARK_FONTS} ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
  COMMENT "Embedding fonts"
  VERBATIM)

# Console pictures for the Systems screen, compiled in the same way.
set(EMBED_WEB_CPP ${CMAKE_BINARY_DIR}/embedded_web.cpp)
add_custom_command(
  OUTPUT ${EMBED_WEB_CPP}
  COMMAND ${CMAKE_COMMAND} -DOUT=${EMBED_WEB_CPP} -DFILES=${CMAKE_SOURCE_DIR}/assets/web/index.html -DPREFIX=web_
          -P ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
  DEPENDS ${CMAKE_SOURCE_DIR}/assets/web/index.html ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
  VERBATIM)

file(GLOB SPARK_IMAGES ${CMAKE_SOURCE_DIR}/assets/consoles/*.png)
list(SORT SPARK_IMAGES)
set(EMBED_IMG_CPP ${CMAKE_BINARY_DIR}/embedded_images.cpp)
string(REPLACE ";" "," SPARK_IMAGES_ARG "${SPARK_IMAGES}")
add_custom_command(
  OUTPUT ${EMBED_IMG_CPP}
  COMMAND ${CMAKE_COMMAND} -DOUT=${EMBED_IMG_CPP} "-DFILES=${SPARK_IMAGES_ARG}" -DPREFIX=console_
          -P ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
  DEPENDS ${SPARK_IMAGES} ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
  COMMENT "Embedding console pictures"
  VERBATIM)

file(GLOB SPARK_LINES ${CMAKE_SOURCE_DIR}/assets/console-lines/*.png)
list(SORT SPARK_LINES)
set(EMBED_LINES_CPP ${CMAKE_BINARY_DIR}/embedded_lines.cpp)
string(REPLACE ";" "," SPARK_LINES_ARG "${SPARK_LINES}")
add_custom_command(
  OUTPUT ${EMBED_LINES_CPP}
  COMMAND ${CMAKE_COMMAND} -DOUT=${EMBED_LINES_CPP} "-DFILES=${SPARK_LINES_ARG}" -DPREFIX=line_ -DTABLE=console_lines
          -P ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
  DEPENDS ${SPARK_LINES} ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
  COMMENT "Embedding console line art"
  VERBATIM)

file(GLOB SPARK_PICTURES ${CMAKE_SOURCE_DIR}/assets/pictures/*.png)
list(SORT SPARK_PICTURES)
set(EMBED_PIC_CPP ${CMAKE_BINARY_DIR}/embedded_pictures.cpp)
string(REPLACE ";" "," SPARK_PICTURES_ARG "${SPARK_PICTURES}")
add_custom_command(
  OUTPUT ${EMBED_PIC_CPP}
  COMMAND ${CMAKE_COMMAND} -DOUT=${EMBED_PIC_CPP} "-DFILES=${SPARK_PICTURES_ARG}" -DPREFIX=pic_
          -P ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
  DEPENDS ${SPARK_PICTURES} ${CMAKE_SOURCE_DIR}/cmake/embed.cmake
  COMMENT "Embedding theme and wallpaper pictures"
  VERBATIM)

set(SPARK_SOURCES
  src/main.cpp
  src/app.cpp
  src/screens/activity.cpp
  src/screens/apps.cpp
  src/screens/cloud.cpp
  src/screens/looks.cpp
  src/screens/controllers.cpp
  src/screens/details.cpp
  src/screens/home.cpp
  src/screens/lists.cpp
  src/screens/saver.cpp
  src/screens/settings.cpp
  src/screens/systems.cpp
  src/screens/web.cpp
  src/gfx.cpp
  src/library.cpp
  src/zip.cpp
  src/net.cpp
  src/launchlog.cpp
  src/settings.cpp
  src/boxart.cpp src/artmatch.cpp src/artcompose.cpp src/metadata.cpp src/wiki.cpp src/tgdb.cpp src/radio.cpp src/screenscraper.cpp src/web.cpp src/updates.cpp src/activity.cpp src/log.cpp
    src/hotkeys.cpp
  src/consoles.cpp
  src/screenlook.cpp
  src/platform_headless.cpp
  ${EMBED_CPP}
  ${EMBED_IMG_CPP}
  ${EMBED_PIC_CPP}
  ${EMBED_LINES_CPP}
  src/pictures.cpp
  src/saves.cpp
  src/oneretro.cpp
  third_party/qrcodegen/qrcodegen.cpp
  ${EMBED_WEB_CPP})

# ---------------------------------------------------------------------------
# Dependencies
# ---------------------------------------------------------------------------
if(SPARK_PLATFORM STREQUAL "mister")
  # Build SDL2 and SDL2_ttf from source as static libraries with nothing
  # optional turned on: no windowing system, no audio, no dynamic loading
  # of system libraries. Spark only uses SDL's software renderer and
  # SDL_ttf's text rendering, then copies the pixels to /dev/fb0 itself.
  include(FetchContent)
  set(BUILD_SHARED_LIBS OFF CACHE BOOL "" FORCE)
  foreach(opt SDL_SHARED SDL_TEST SDL_AUDIO SDL_JOYSTICK SDL_HAPTIC SDL_SENSOR
              SDL_HIDAPI SDL_POWER SDL_LOCALE SDL_MISC SDL_X11 SDL_WAYLAND
              SDL_KMSDRM SDL_OPENGL SDL_OPENGLES SDL_VULKAN SDL_DIRECTFB
              SDL_RPI SDL_VIVANTE SDL_LIBUDEV SDL_DBUS SDL_IBUS SDL_ALSA
              SDL_PULSEAUDIO SDL_PIPEWIRE SDL_JACK SDL_SNDIO SDL_OSS
              SDL_ESD SDL_NAS SDL_ARTS SDL_FUSIONSOUND SDL_LIBSAMPLERATE
              SDL_OFFSCREEN SDL_DUMMYVIDEO SDL_DISKAUDIO SDL_DUMMYAUDIO
              SDL_LOADSO SDL_RENDER_D3D SDL_METAL SDL_RENDER_METAL)
    set(${opt} OFF CACHE BOOL "" FORCE)
  endforeach()
  set(SDL_STATIC ON CACHE BOOL "" FORCE)
  set(SDL_VIDEO ON CACHE BOOL "" FORCE)
  set(SDL_RENDER ON CACHE BOOL "" FORCE)
  FetchContent_Declare(SDL2
    URL https://github.com/libsdl-org/SDL/releases/download/release-2.30.10/SDL2-2.30.10.tar.gz
    URL_HASH SHA256=f59adf36a0fcf4c94198e7d3d776c1b3824211ab7aeebeb31fe19836661196aa
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(SDL2)

  set(SDL2TTF_VENDORED ON CACHE BOOL "" FORCE)
  set(SDL2TTF_HARFBUZZ OFF CACHE BOOL "" FORCE)
  set(SDL2TTF_SAMPLES OFF CACHE BOOL "" FORCE)
  set(SDL2TTF_INSTALL OFF CACHE BOOL "" FORCE)
  set(FT_DISABLE_ZLIB ON CACHE BOOL "" FORCE)
  set(FT_DISABLE_PNG ON CACHE BOOL "" FORCE)
  set(FT_DISABLE_BZIP2 ON CACHE BOOL "" FORCE)
  set(FT_DISABLE_BROTLI ON CACHE BOOL "" FORCE)
  set(FT_DISABLE_HARFBUZZ ON CACHE BOOL "" FORCE)
  FetchContent_Declare(SDL2_ttf
    URL https://github.com/libsdl-org/SDL_ttf/releases/download/release-2.22.0/SDL2_ttf-2.22.0.tar.gz
    URL_HASH SHA256=d48cbd1ce475b9e178206bf3b72d56b66d84d44f64ac05803328396234d67723
    DOWNLOAD_EXTRACT_TIMESTAMP TRUE)
  FetchContent_MakeAvailable(SDL2_ttf)

  list(APPEND SPARK_SOURCES src/platform_mister.cpp)
  add_executable(spark ${SPARK_SOURCES})
  target_compile_definitions(spark PRIVATE SPARK_MISTER=1)
  target_link_libraries(spark PRIVATE SDL2::SDL2-static SDL2_ttf::SDL2_ttf-static)
  # Fully static: the MiSTer's Linux image ships an old glibc, and a static
  # binary does not care which one is there.
  target_link_options(spark PRIVATE -static -s)
  target_compile_options(spark PRIVATE -mcpu=cortex-a9 -mfpu=neon -mfloat-abi=hard)
else()
  find_package(SDL2 REQUIRED)
  find_package(PkgConfig REQUIRED)
  pkg_check_modules(SDL2TTF REQUIRED IMPORTED_TARGET SDL2_ttf)
  list(APPEND SPARK_SOURCES src/platform_desktop.cpp)
  add_executable(spark ${SPARK_SOURCES})
  target_compile_definitions(spark PRIVATE SPARK_DESKTOP=1)
  target_link_libraries(spark PRIVATE SDL2::SDL2 PkgConfig::SDL2TTF)
endif()

target_include_directories(spark PRIVATE src)
target_include_directories(spark SYSTEM PRIVATE third_party/stb)
# Test builds (every push to a branch, built by CI) add "-test.N".
set(SPARK_VERSION_SUFFIX "" CACHE STRING "Added to the version, e.g. -test.14")
target_compile_definitions(spark PRIVATE SPARK_VERSION="${PROJECT_VERSION}${SPARK_VERSION_SUFFIX}")
# ScreenScraper developer key for Spark (box art). Leave empty in public
# source; CI passes it from repository secrets.
set(SPARK_SS_DEVID "" CACHE STRING "ScreenScraper developer id")
set(SPARK_SS_DEVPASSWORD "" CACHE STRING "ScreenScraper developer password")
if(SPARK_SS_DEVID)
  target_compile_definitions(spark PRIVATE SPARK_SS_DEVID="${SPARK_SS_DEVID}" SPARK_SS_DEVPASSWORD="${SPARK_SS_DEVPASSWORD}")
endif()
# TheGamesDB API key (game details). Also from repository secrets in CI.
set(SPARK_TGDB_APIKEY "" CACHE STRING "TheGamesDB API key")
if(SPARK_TGDB_APIKEY)
  target_compile_definitions(spark PRIVATE SPARK_TGDB_APIKEY="${SPARK_TGDB_APIKEY}")
endif()
target_compile_options(spark PRIVATE -Wall -Wextra)
find_package(Threads REQUIRED)
target_link_libraries(spark PRIVATE Threads::Threads)
