cmake_minimum_required(VERSION 3.22)
project(AtmosVox VERSION 1.0.0)
set(CMAKE_CXX_STANDARD 17)
set(CMAKE_OSX_ARCHITECTURES "arm64;x86_64" CACHE STRING "")
include(FetchContent)
FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git GIT_TAG 8.0.4)
FetchContent_MakeAvailable(JUCE)
juce_add_plugin(AtmosVox
  PRODUCT_NAME "RD MAXX" COMPANY_NAME "MiEstudio"
  PLUGIN_MANUFACTURER_CODE Mies PLUGIN_CODE Atvx
  FORMATS VST3 AU Standalone)
juce_generate_juce_header(AtmosVox)
target_sources(AtmosVox PRIVATE Plugin.cpp)
target_compile_definitions(AtmosVox PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0)
target_link_libraries(AtmosVox PRIVATE juce::juce_audio_utils juce::juce_dsp
  PUBLIC juce::juce_recommended_config_flags)
