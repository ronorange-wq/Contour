cmake_minimum_required(VERSION 3.24)
# Must precede project(); ignored on other systems.
set(CMAKE_OSX_DEPLOYMENT_TARGET "12.0" CACHE STRING "")
set(CMAKE_OSX_ARCHITECTURES "arm64" CACHE STRING "")
project(Contour VERSION 1.1.0 LANGUAGES C CXX)
if(APPLE)
  enable_language(OBJC OBJCXX)
endif()
set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_CXX_EXTENSIONS OFF)
if(NOT CMAKE_BUILD_TYPE AND NOT CMAKE_CONFIGURATION_TYPES)
  set(CMAKE_BUILD_TYPE Release CACHE STRING "" FORCE)
endif()
option(CONTOUR_BUILD_PLUGIN "Build the JUCE plug-in" ON)
option(CONTOUR_BUILD_TESTS "Build tests" ON)

add_library(contour_dsp STATIC dsp/contour/Engine.cpp)
target_include_directories(contour_dsp PUBLIC dsp)
target_compile_features(contour_dsp PUBLIC cxx_std_20)
set_target_properties(contour_dsp PROPERTIES POSITION_INDEPENDENT_CODE ON CXX_VISIBILITY_PRESET hidden)
target_compile_options(contour_dsp PRIVATE $<$<CONFIG:Release>:-O3> -Wall -Wextra)

enable_testing()
if(CONTOUR_BUILD_TESTS)
  add_executable(contour_dsp_tests tests/DspTests.cpp)
  target_link_libraries(contour_dsp_tests PRIVATE contour_dsp)
  add_test(NAME dsp COMMAND contour_dsp_tests)
endif()

if(CONTOUR_BUILD_PLUGIN)
  include(FetchContent)
  FetchContent_Declare(juce
    GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
    GIT_TAG ae9ad0d7bc5f7a96d11c69b23c1560132aadb99a) # 9.0.7
  FetchContent_MakeAvailable(juce)
  include(cmake/PatchJuceVst3.cmake)

  set(formats VST3)
  if(APPLE)
    list(APPEND formats AU)
  endif()
  juce_add_plugin(ContourDrumGate
    PRODUCT_NAME "Contour Drum Gate"
    COMPANY_NAME "Contour Audio"
    BUNDLE_ID com.contouraudio.drumgate
    PLUGIN_MANUFACTURER_CODE Cntr
    PLUGIN_CODE Cdg1
    FORMATS ${formats}
    VST3_CATEGORIES Fx Dynamics
    AU_MAIN_TYPE kAudioUnitType_Effect
    IS_SYNTH FALSE NEEDS_MIDI_INPUT FALSE NEEDS_MIDI_OUTPUT FALSE
    EDITOR_WANTS_KEYBOARD_FOCUS TRUE
    COPY_PLUGIN_AFTER_BUILD FALSE)
  juce_add_binary_data(ContourAssets HEADER_NAME ContourAssets.h NAMESPACE Assets SOURCES
    resources/fonts/Inter-Regular.otf resources/fonts/Inter-Medium.otf)
  set(plugin_sources plugin/Processor.cpp plugin/Editor.cpp plugin/ScopeView.cpp plugin/EqView.cpp plugin/Analysis.cpp plugin/Widgets.cpp)
  set(juce_modules juce::juce_audio_utils juce::juce_dsp)
  set(juce_defs JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0 JUCE_STRICT_REFCOUNTEDPOINTER=1)
  target_sources(ContourDrumGate PRIVATE ${plugin_sources})
  target_compile_definitions(ContourDrumGate PUBLIC ${juce_defs})
  target_link_libraries(ContourDrumGate PRIVATE contour_dsp ContourAssets ${juce_modules}
    PUBLIC juce::juce_recommended_config_flags)

  if(CONTOUR_BUILD_TESTS)
    juce_add_console_app(contour_plugin_tests PRODUCT_NAME "contour_plugin_tests")
    target_sources(contour_plugin_tests PRIVATE tests/PluginTests.cpp ${plugin_sources})
    target_compile_definitions(contour_plugin_tests PRIVATE ${juce_defs} JUCE_MODAL_LOOPS_PERMITTED=1)
    target_include_directories(contour_plugin_tests PRIVATE plugin)
    target_link_libraries(contour_plugin_tests PRIVATE contour_dsp ContourAssets ${juce_modules} juce::juce_recommended_config_flags)
    add_test(NAME plugin COMMAND contour_plugin_tests)
    if(UNIX) # drives the built bundle through the raw VST3 API
      add_executable(contour_vst3_tests tests/Vst3BinaryTest.cpp)
      target_include_directories(contour_vst3_tests PRIVATE ${juce_SOURCE_DIR}/modules/juce_audio_processors_headless/format_types/VST3_SDK)
      target_compile_definitions(contour_vst3_tests PRIVATE $<IF:$<CONFIG:Debug>,DEVELOPMENT=1,RELEASE=1>)
      target_link_libraries(contour_vst3_tests PRIVATE ${CMAKE_DL_LIBS})
      if(APPLE)
        target_link_libraries(contour_vst3_tests PRIVATE "-framework CoreFoundation")
      endif()
      add_dependencies(contour_vst3_tests ContourDrumGate_VST3)
      add_test(NAME vst3_binary COMMAND contour_vst3_tests $<TARGET_FILE:ContourDrumGate_VST3>)
    endif()
  endif()
endif()
