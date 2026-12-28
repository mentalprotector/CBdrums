cmake_minimum_required(VERSION 3.22)
if(CMAKE_HOST_APPLE)
    set(CMAKE_OSX_ARCHITECTURES arm64 CACHE STRING "Native Apple Silicon")
endif()
project(CBdrums VERSION 0.1.10 LANGUAGES CXX C)
include(FetchContent)
find_package(JUCE 8 CONFIG QUIET)
if(NOT JUCE_FOUND)
    FetchContent_Declare(JUCE GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
                         GIT_TAG 8.0.6 GIT_SHALLOW TRUE)
    FetchContent_MakeAvailable(JUCE)
endif()
find_program(CARGO cargo REQUIRED)
if(APPLE)
    set(rust_target --target aarch64-apple-darwin)
    set(rust_dir "aarch64-apple-darwin/")
endif()
set(ncw "${CMAKE_BINARY_DIR}/cargo/${rust_dir}release/${CMAKE_STATIC_LIBRARY_PREFIX}cbdrums_ncw${CMAKE_STATIC_LIBRARY_SUFFIX}")
add_custom_command(OUTPUT "${ncw}"
    COMMAND "${CARGO}" build --locked --release ${rust_target} --manifest-path "${CMAKE_CURRENT_SOURCE_DIR}/decoder/Cargo.toml"
            --target-dir "${CMAKE_BINARY_DIR}/cargo"
    DEPENDS decoder/Cargo.lock decoder/Cargo.toml decoder/src/lib.rs VERBATIM)
add_custom_target(decoder DEPENDS "${ncw}")
juce_add_plugin(CBdrums BUNDLE_ID com.localinstruments.CBdrums COMPANY_NAME "Local Instruments" PLUGIN_MANUFACTURER_CODE Lcin
    PLUGIN_CODE Cbdr FORMATS VST3 PRODUCT_NAME "CBdrums" IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE VST3_CATEGORIES Instrument Drum)
add_dependencies(CBdrums decoder)
target_sources(CBdrums PRIVATE src/Plugin.cpp)
target_compile_features(CBdrums PRIVATE cxx_std_20)
target_compile_definitions(CBdrums PUBLIC JUCE_WEB_BROWSER=0 JUCE_USE_CURL=0 JUCE_VST3_CAN_REPLACE_VST2=0)
target_link_libraries(CBdrums PRIVATE "${ncw}" juce::juce_audio_utils juce::juce_dsp)
if(WIN32)
    target_link_libraries(CBdrums PRIVATE ws2_32 userenv bcrypt ntdll advapi32 synchronization)
endif()
