cmake_minimum_required(VERSION 3.16)
project(chaos_android C CXX)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CORE ${CMAKE_CURRENT_SOURCE_DIR}/../upstream/decomp)
file(GLOB_RECURSE CORE_SOURCES CONFIGURE_DEPENDS ${CORE}/src/*.cpp)
set(VITA ${CORE}/platform/vita)
set(PORT ${CMAKE_CURRENT_SOURCE_DIR}/../upstream/src)
set(GAME_SOURCES ${CORE_SOURCES} ${VITA}/d3d8_shim.cpp ${VITA}/cl_trainer_ui.cpp
  ${PORT}/renderer/d3d8_vita.cpp ${PORT}/audio/dsound_vita.cpp game/game.cpp game/playlog.cpp game/compat.cpp)
# The hands-free test player. Builds for players leave it out completely (-DTESTING=OFF).
option(TESTING "with the test player" ON)
if(TESTING)
  list(APPEND GAME_SOURCES game/autopilot.cpp game/watch.cpp game/testing_jni.cpp)
endif()
# The game is built with its console settings; compat/ stands in for the Vita system.
# One file must not be: 64-bit task callbacks need the portable path.
set(PORTABLE_SOURCES ${CORE}/src/task/cl_task_sys.cpp)
list(REMOVE_ITEM GAME_SOURCES ${PORTABLE_SOURCES})
set_source_files_properties(${GAME_SOURCES} PROPERTIES COMPILE_DEFINITIONS CL_VITA)
# Android's own former MPEG-2 decoder (Apache 2.0), for the disc's videos.
enable_language(ASM)
set(MPEG2 ${CMAKE_CURRENT_SOURCE_DIR}/../upstream/libmpeg2)
file(GLOB MPEG2_SOURCES ${MPEG2}/common/*.c ${MPEG2}/decoder/*.c ${MPEG2}/common/armv8/*.s)
add_library(mpeg2dec STATIC ${MPEG2_SOURCES} ${MPEG2}/common/arm/ideint_function_selector.c ${MPEG2}/common/arm/ideint_function_selector_av8.c
  ${MPEG2}/decoder/arm/impeg2d_function_selector.c ${MPEG2}/decoder/arm/impeg2d_function_selector_av8.c)
target_include_directories(mpeg2dec PUBLIC ${MPEG2}/common ${MPEG2}/decoder PRIVATE ${MPEG2}/common/armv8 ${MPEG2}/common/arm)
target_compile_definitions(mpeg2dec PRIVATE ARMV8 DEFAULT_ARCH=D_ARCH_ARMV8_GENERIC ENABLE_NEON MULTICORE)
target_compile_options(mpeg2dec PRIVATE -O2 -w)
add_library(chaoslegion SHARED ${GAME_SOURCES} ${PORTABLE_SOURCES} ${CORE}/thirdparty/stb_vorbis.c
  android_platform.cpp jni_main.cpp game/window.cpp video/mpeg2.cpp video/movie_player.cpp
  ps2/mesh.cpp ps2/picture.cpp ps2/effects.cpp ps2/sound.cpp ps2/disc.cpp render/tim2.cpp render/stage_view.cpp)
target_include_directories(chaoslegion PRIVATE ${CORE}/include ${CORE}/thirdparty ${VITA} ${PORT}
  ${CMAKE_CURRENT_SOURCE_DIR} compat)
target_compile_options(chaoslegion PRIVATE -O2 -fsigned-char -fno-strict-aliasing -w)
if(TESTING)
  target_compile_definitions(chaoslegion PRIVATE LEGION_TESTING)
endif()
target_link_options(chaoslegion PRIVATE -Wl,--no-undefined)
target_link_libraries(chaoslegion PRIVATE log android EGL GLESv3 OpenSLES mpeg2dec)
