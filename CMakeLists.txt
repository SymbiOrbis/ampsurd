cmake_minimum_required(VERSION 3.25)

# macOS: 10.15 Catalina or newer (std::filesystem needs 10.15; Apple Silicon code always needs 11).
# Universal app (Apple Silicon + Intel): -DCMAKE_OSX_ARCHITECTURES="arm64;x86_64" (the CI does this).
set(CMAKE_OSX_DEPLOYMENT_TARGET "10.15" CACHE STRING "Minimum macOS version")

project(AMPSURD VERSION 0.9.41 LANGUAGES C CXX) # the version of releases (tag v0.9.36 = this number)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
set(CMAKE_POSITION_INDEPENDENT_CODE ON)

if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "Build type" FORCE)
endif()

# Use the static MSVC runtime so the .vst3 does not depend on a separately
# installed Visual C++ redistributable on the user's machine.
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

option(AMPSURD_BUILD_PLUGIN "Build the JUCE VST3 plugin" ON)
option(AMPSURD_BUILD_TOOLS  "Build command-line test tools" ON)
# ROOT (experimental low-end module, docs/ROOT_MODULE.md). OFF builds AMPSURD without it.
option(AMPSURD_ROOT_MODULE  "Build the experimental ROOT module" ON)
# DOUBLER (experimental double tracking, docs/DOUBLER.md). OFF builds AMPSURD without it.
option(AMPSURD_DOUBLER_MODULE "Build the experimental DOUBLER module" ON)

include(cmake/Dependencies.cmake)

add_subdirectory(core)

if(AMPSURD_BUILD_TOOLS)
  add_subdirectory(tools)
endif()

if(AMPSURD_BUILD_PLUGIN)
  add_subdirectory(plugin)
endif()

# Developer-only: end-to-end test that hosts the built VST3 (not needed for normal builds).
option(AMPSURD_BUILD_HOST_TEST "Build the VST3 hosting end-to-end test" OFF)
if(AMPSURD_BUILD_HOST_TEST AND AMPSURD_BUILD_PLUGIN)
  juce_add_console_app(plugin_host_test PRODUCT_NAME "plugin_host_test")
  target_sources(plugin_host_test PRIVATE tests/plugin_host_test.cpp)
  target_compile_definitions(plugin_host_test PRIVATE JUCE_PLUGINHOST_VST3=1 JUCE_MODAL_LOOPS_PERMITTED=1 JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
  target_link_libraries(plugin_host_test PRIVATE juce::juce_audio_processors juce::juce_audio_formats
                        juce::juce_gui_basics juce::juce_recommended_config_flags)
  add_dependencies(plugin_host_test Ampsurd_VST3)
endif()

# Developer-only: builds an .ampsurdamp from a folder of recordings (no GUI, same code as the plugin's builder).
option(AMPSURD_BUILD_AMP_CLI "Build the command-line AMPSURD amp builder" OFF)
if(AMPSURD_BUILD_AMP_CLI AND AMPSURD_BUILD_PLUGIN)
  add_executable(ampsurd_amp_build tools/amp_build_cli.cpp plugin/AmpProfileFile.cpp plugin/SafeFile.cpp)
  target_include_directories(ampsurd_amp_build PRIVATE plugin)
  target_compile_definitions(ampsurd_amp_build PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1)
  target_link_libraries(ampsurd_amp_build PRIVATE ampsurd_core juce::juce_audio_formats juce::juce_recommended_config_flags)
  add_executable(ampsurd_amp_check tools/amp_check_cli.cpp plugin/AmpProfileFile.cpp plugin/SafeFile.cpp)
  target_include_directories(ampsurd_amp_check PRIVATE plugin)
  target_compile_definitions(ampsurd_amp_check PRIVATE JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_STANDALONE_APPLICATION=1)
  target_link_libraries(ampsurd_amp_check PRIVATE ampsurd_core juce::juce_audio_formats juce::juce_recommended_config_flags)
endif()

# Developer-only: renders the editor to PNG and exercises loading / linked faders / presets.
option(AMPSURD_BUILD_UI_SNAPSHOT "Build the UI snapshot test" OFF)
if(AMPSURD_BUILD_UI_SNAPSHOT AND AMPSURD_BUILD_PLUGIN)
  add_executable(ui_snapshot tests/ui_snapshot.cpp)
  target_link_libraries(ui_snapshot PRIVATE Ampsurd)
  # compile exactly like the plugin's own sources
  target_include_directories(ui_snapshot PRIVATE $<TARGET_PROPERTY:Ampsurd,INCLUDE_DIRECTORIES>)
  target_compile_definitions(ui_snapshot PRIVATE $<TARGET_PROPERTY:Ampsurd,COMPILE_DEFINITIONS>)
  target_compile_definitions(ui_snapshot PRIVATE AMPSURD_SOURCE_DIR="${CMAKE_CURRENT_SOURCE_DIR}")
  target_compile_options(ui_snapshot PRIVATE $<TARGET_PROPERTY:Ampsurd,COMPILE_OPTIONS>)

  # standalone player / recorder through the real processor (no audio device needed)
  add_executable(recorder_test tests/recorder_test.cpp)
  target_link_libraries(recorder_test PRIVATE Ampsurd)
  target_include_directories(recorder_test PRIVATE $<TARGET_PROPERTY:Ampsurd,INCLUDE_DIRECTORIES>)
  target_compile_definitions(recorder_test PRIVATE $<TARGET_PROPERTY:Ampsurd,COMPILE_DEFINITIONS>)
  target_compile_options(recorder_test PRIVATE $<TARGET_PROPERTY:Ampsurd,COMPILE_OPTIONS>)
  # long-run CPU stability of the real processor
  add_executable(soak_test tests/soak_test.cpp)
  target_link_libraries(soak_test PRIVATE Ampsurd)
  target_include_directories(soak_test PRIVATE $<TARGET_PROPERTY:Ampsurd,INCLUDE_DIRECTORIES>)
  target_compile_definitions(soak_test PRIVATE $<TARGET_PROPERTY:Ampsurd,COMPILE_DEFINITIONS>)
  target_compile_options(soak_test PRIVATE $<TARGET_PROPERTY:Ampsurd,COMPILE_OPTIONS>)
  add_executable(tone_test tests/tone_test.cpp)
  target_link_libraries(tone_test PRIVATE Ampsurd)
  target_include_directories(tone_test PRIVATE $<TARGET_PROPERTY:Ampsurd,INCLUDE_DIRECTORIES>)
  target_compile_definitions(tone_test PRIVATE $<TARGET_PROPERTY:Ampsurd,COMPILE_DEFINITIONS>)
  target_compile_options(tone_test PRIVATE $<TARGET_PROPERTY:Ampsurd,COMPILE_OPTIONS>)
endif()
