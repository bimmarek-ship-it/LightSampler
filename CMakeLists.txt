cmake_minimum_required(VERSION 3.22)
project(LightSampler VERSION 0.1.0)

set(CMAKE_CXX_STANDARD 17)
set(CMAKE_CXX_STANDARD_REQUIRED ON)

# Se você já tem o JUCE em disco: cmake -B build -DJUCE_PATH=C:/caminho/JUCE
set(JUCE_PATH "" CACHE PATH "Pasta do JUCE (opcional; se vazio, baixa o JUCE 8.0.4)")

if(JUCE_PATH)
    add_subdirectory(${JUCE_PATH} JUCE)
else()
    include(FetchContent)
    FetchContent_Declare(juce
        GIT_REPOSITORY https://github.com/juce-framework/JUCE.git
        GIT_TAG 8.0.4
        GIT_SHALLOW ON)
    FetchContent_MakeAvailable(juce)
endif()

juce_add_plugin(LightSampler
    COMPANY_NAME "ArtAudio"
    PRODUCT_NAME "Light Sampler"
    IS_SYNTH TRUE
    NEEDS_MIDI_INPUT TRUE
    NEEDS_MIDI_OUTPUT FALSE
    PLUGIN_MANUFACTURER_CODE Artl
    PLUGIN_CODE Lsmp
    FORMATS VST3 Standalone
    VST3_CATEGORIES Instrument Synth
    COPY_PLUGIN_AFTER_BUILD FALSE)

target_sources(LightSampler PRIVATE
    Source/Sampler.h
    Source/TypingKeys.h
    Source/Sampler.cpp
    Source/Sf2.h
    Source/Sf2.cpp
    Source/Sfz.h
    Source/Sfz.cpp
    Source/MappingLogic.h
    Source/MappingLogic.cpp
    Source/MappingEditor.h
    Source/MappingEditor.cpp
    Source/PluginHost.h
    Source/PluginHost.cpp
    Source/FxChain.h
    Source/FxChain.cpp
    Source/FxUi.h
    Source/FxUi.cpp
    Source/PluginProcessor.h
    Source/PluginProcessor.cpp
    Source/PluginEditor.h
    Source/PluginEditor.cpp)

target_compile_definitions(LightSampler PUBLIC
    JUCE_WEB_BROWSER=0
    JUCE_USE_CURL=0
    JUCE_USE_MP3AUDIOFORMAT=1
    JUCE_PLUGINHOST_VST3=1
    JUCE_VST3_CAN_REPLACE_VST2=0)

# --- ASIO (ASIO4ALL) -------------------------------------------------------------
# O JUCE so oferece drivers ASIO se for compilado com o ASIO SDK da Steinberg (nao vem junto com o JUCE).
# Informe a pasta do SDK (a que contem "common/asio.h") com -DASIO_SDK_PATH=... ou coloque-a em ./ASIOSDK.
set(ASIO_SDK_PATH "" CACHE PATH "Pasta do ASIO SDK da Steinberg (opcional; habilita ASIO/ASIO4ALL no Standalone)")

if(NOT ASIO_SDK_PATH AND EXISTS "${CMAKE_SOURCE_DIR}/ASIOSDK/common/asio.h")
    set(ASIO_SDK_PATH "${CMAKE_SOURCE_DIR}/ASIOSDK")
endif()

if(WIN32 AND ASIO_SDK_PATH)
    message(STATUS "ASIO habilitado: ${ASIO_SDK_PATH}")
    target_compile_definitions(LightSampler PUBLIC JUCE_ASIO=1)
    target_include_directories(LightSampler PUBLIC "${ASIO_SDK_PATH}/common")
else()
    message(STATUS "ASIO desabilitado (sem ASIO SDK): o Standalone usara WASAPI/DirectSound")
endif()

# Standalone proprio: escolhe o ASIO4ALL na primeira execucao
target_sources(LightSampler_Standalone PRIVATE Source/StandaloneApp.cpp)
target_compile_definitions(LightSampler_Standalone PRIVATE JUCE_USE_CUSTOM_PLUGIN_STANDALONE_APP=1)

target_link_libraries(LightSampler
    PRIVATE
        juce::juce_audio_utils
        juce::juce_audio_formats
    PUBLIC
        juce::juce_recommended_config_flags
        juce::juce_recommended_lto_flags
        juce::juce_recommended_warning_flags)
