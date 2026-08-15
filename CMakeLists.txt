cmake_minimum_required(VERSION 3.24)
project(LowLatencyCaptureViewer VERSION 1.1.0 LANGUAGES CXX)

set(CMAKE_CXX_STANDARD 20)
set(CMAKE_CXX_STANDARD_REQUIRED ON)
set(CMAKE_WIN32_EXECUTABLE ON)
set(CMAKE_MSVC_RUNTIME_LIBRARY "MultiThreaded$<$<CONFIG:Debug>:Debug>")

add_executable(LowLatencyCaptureViewer
    src/main.cpp
    src/app.rc
    src/config/AppPaths.cpp
    src/config/SettingsStore.cpp
    src/diagnostics/Logger.cpp
    src/capture/DirectShowHelpers.cpp
    src/capture/DeviceEnumerator.cpp
    src/audio/PcmRingBuffer.cpp
    src/audio/DriftResampler.cpp
    src/audio/AudioMixer.cpp
    src/audio/CaptureAudioFormat.cpp
    src/audio/AudioLatencyStats.cpp
    src/audio/AudioEndpointEnumerator.cpp
    src/audio/DefaultEndpointWatcher.cpp
    src/audio/WasapiRenderer.cpp
    src/capture/AudioCaptureCallback.cpp
    src/capture/VideoCaptureCallback.cpp
    src/capture/CaptureGraph.cpp
    src/capture/CaptureGraphRuntime.cpp
    src/capture/AudioOnlyCaptureGraph.cpp
    src/capture/PcmAudioBranch.cpp
    src/capture/CaptureModePolicy.cpp
    src/video/LatestVideoFrame.cpp
    src/video/CompressedDecoder.cpp
    src/video/D3D11Renderer.cpp
    src/video/VideoFormats.cpp
    src/video/OutputLayout.cpp
    src/ui/WindowSizing.cpp
    src/ui/AudioMixerUiPolicy.cpp
    src/ui/AudioOnlyHelp.cpp
    src/ui/CaptureAudioFormatHelp.cpp
    src/ui/AudioMixerWindow.cpp
    src/ui/SettingsDialog.cpp
    src/ui/ViewerWindow.cpp
    src/app/Application.cpp
    src/app/ApplicationPolicy.cpp
    src/app/LaunchOptions.cpp
)

target_include_directories(LowLatencyCaptureViewer PRIVATE src)

include(CTest)

# The spectrum path was intentionally removed from the minimum-latency audio
# topology. Fail configuration if its source, runtime type, or callback hook is
# accidentally reintroduced anywhere in production code.
set(AUDIO_SPECTRUM_REMOVED_FILES
    "${CMAKE_CURRENT_SOURCE_DIR}/src/audio/SpectrumAnalyzer.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/audio/SpectrumAnalyzer.cpp")
foreach(removed_file IN LISTS AUDIO_SPECTRUM_REMOVED_FILES)
    if(EXISTS "${removed_file}")
        message(FATAL_ERROR "Removed audio spectrum source returned: ${removed_file}")
    endif()
endforeach()
file(GLOB_RECURSE AUDIO_SPECTRUM_BOUNDARY_SOURCES CONFIGURE_DEPENDS
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.h"
    "${CMAKE_CURRENT_SOURCE_DIR}/src/*.cpp")
string(CONCAT AUDIO_SPECTRUM_TYPE_TOKEN "Spectrum" "SampleTap")
string(CONCAT AUDIO_SPECTRUM_CALLBACK_TOKEN "Observe" "Stereo")
foreach(source_file IN LISTS AUDIO_SPECTRUM_BOUNDARY_SOURCES)
    file(READ "${source_file}" source_text)
    if(source_text MATCHES "${AUDIO_SPECTRUM_TYPE_TOKEN}" OR
       source_text MATCHES "${AUDIO_SPECTRUM_CALLBACK_TOKEN}")
        message(FATAL_ERROR
            "Removed audio spectrum runtime path returned: ${source_file}")
    endif()
endforeach()

if (BUILD_TESTING)
    add_executable(ApplicationPolicyTests tests/ApplicationPolicyTests.cpp src/app/ApplicationPolicy.cpp)
    target_include_directories(ApplicationPolicyTests PRIVATE src)
    set_target_properties(ApplicationPolicyTests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_compile_definitions(ApplicationPolicyTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    if (MSVC)
        target_compile_options(ApplicationPolicyTests PRIVATE /W4 /EHsc /permissive- /utf-8)
    endif()
    add_test(NAME ApplicationPolicyTests COMMAND ApplicationPolicyTests)

    add_executable(SettingsRoundTripTests
        tests/SettingsRoundTrip.cpp
        src/config/AppPaths.cpp
        src/config/SettingsStore.cpp
    )
    set_target_properties(SettingsRoundTripTests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_include_directories(SettingsRoundTripTests PRIVATE src)
    target_compile_definitions(SettingsRoundTripTests PRIVATE
        UNICODE
        _UNICODE
        WINVER=0x0A00
        _WIN32_WINNT=0x0A00
        NOMINMAX
        WIN32_LEAN_AND_MEAN
    )
    target_link_libraries(SettingsRoundTripTests PRIVATE shell32)
    if (MSVC)
        target_compile_options(SettingsRoundTripTests PRIVATE /W4 /EHsc /permissive- /utf-8)
    endif()
    add_test(NAME SettingsRoundTripTests COMMAND SettingsRoundTripTests)

    add_executable(LoggerTests
        tests/LoggerTests.cpp
        src/config/AppPaths.cpp
        src/diagnostics/Logger.cpp
    )
    target_include_directories(LoggerTests PRIVATE src)
    set_target_properties(LoggerTests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_compile_definitions(LoggerTests PRIVATE
        UNICODE
        _UNICODE
        WINVER=0x0A00
        _WIN32_WINNT=0x0A00
        NOMINMAX
        WIN32_LEAN_AND_MEAN
    )
    target_link_libraries(LoggerTests PRIVATE shell32)
    if (MSVC)
        target_compile_options(LoggerTests PRIVATE /W4 /EHsc /permissive- /utf-8)
    endif()
    add_test(NAME LoggerTests COMMAND LoggerTests)

    add_executable(DeviceEnumeratorTests
        tests/DeviceEnumeratorTests.cpp
        src/config/AppPaths.cpp
        src/diagnostics/Logger.cpp
        src/capture/DeviceEnumerator.cpp
    )
    target_include_directories(DeviceEnumeratorTests PRIVATE src)
    set_target_properties(DeviceEnumeratorTests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_compile_definitions(DeviceEnumeratorTests PRIVATE
        UNICODE
        _UNICODE
        WINVER=0x0A00
        _WIN32_WINNT=0x0A00
        NOMINMAX
        WIN32_LEAN_AND_MEAN
    )
    target_link_libraries(DeviceEnumeratorTests PRIVATE ole32 oleaut32 strmiids uuid)
    if (MSVC)
        target_compile_options(DeviceEnumeratorTests PRIVATE /W4 /EHsc /permissive- /utf-8)
    endif()
    add_test(NAME DeviceEnumeratorTests COMMAND DeviceEnumeratorTests)

    add_executable(AudioBufferTests
        tests/AudioBufferTests.cpp
        src/audio/PcmRingBuffer.cpp
        src/audio/CaptureAudioFormat.cpp
        src/audio/DriftResampler.cpp
        src/audio/AudioEndpointEnumerator.cpp
    )
    target_include_directories(AudioBufferTests PRIVATE src)
    set_target_properties(AudioBufferTests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_compile_definitions(AudioBufferTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(AudioBufferTests PRIVATE ole32 oleaut32 strmiids uuid)
    if (MSVC)
        target_compile_options(AudioBufferTests PRIVATE /W4 /EHsc /permissive- /utf-8)
    endif()
    add_test(NAME AudioBufferTests COMMAND AudioBufferTests)

    add_executable(AudioMixerTests tests/AudioMixerTests.cpp src/audio/AudioMixer.cpp)
    target_include_directories(AudioMixerTests PRIVATE src)
    set_target_properties(AudioMixerTests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_compile_definitions(AudioMixerTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    if (MSVC)
        target_compile_options(AudioMixerTests PRIVATE /W4 /EHsc /permissive- /utf-8)
    endif()
    add_test(NAME AudioMixerTests COMMAND AudioMixerTests)

    add_executable(CaptureAudioFormatTests
        tests/CaptureAudioFormatTests.cpp
        src/audio/CaptureAudioFormat.cpp)
    target_include_directories(CaptureAudioFormatTests PRIVATE src)
    set_target_properties(CaptureAudioFormatTests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_compile_definitions(CaptureAudioFormatTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(CaptureAudioFormatTests PRIVATE strmiids uuid)
    if (MSVC)
        target_compile_options(CaptureAudioFormatTests PRIVATE /W4 /EHsc /permissive- /utf-8)
    endif()
    add_test(NAME CaptureAudioFormatTests COMMAND CaptureAudioFormatTests)

    add_executable(AudioMixerUiPolicyTests
        tests/AudioMixerUiPolicyTests.cpp
        src/ui/AudioMixerUiPolicy.cpp)
    target_include_directories(AudioMixerUiPolicyTests PRIVATE src)
    set_target_properties(AudioMixerUiPolicyTests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_compile_definitions(AudioMixerUiPolicyTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    if (MSVC)
        target_compile_options(AudioMixerUiPolicyTests PRIVATE /W4 /EHsc /permissive- /utf-8)
    endif()
    add_test(NAME AudioMixerUiPolicyTests COMMAND AudioMixerUiPolicyTests)

    add_executable(AudioLatencyStatsTests tests/AudioLatencyStatsTests.cpp src/audio/AudioLatencyStats.cpp)
    target_include_directories(AudioLatencyStatsTests PRIVATE src)
    set_target_properties(AudioLatencyStatsTests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_compile_definitions(AudioLatencyStatsTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    if (MSVC)
        target_compile_options(AudioLatencyStatsTests PRIVATE /W4 /EHsc /permissive- /utf-8)
    endif()
    add_test(NAME AudioLatencyStatsTests COMMAND AudioLatencyStatsTests)

    add_executable(CaptureModePolicyTests tests/CaptureModePolicyTests.cpp src/capture/CaptureModePolicy.cpp)
    target_include_directories(CaptureModePolicyTests PRIVATE src)
    set_target_properties(CaptureModePolicyTests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_compile_definitions(CaptureModePolicyTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    if (MSVC)
        target_compile_options(CaptureModePolicyTests PRIVATE /W4 /EHsc /permissive- /utf-8)
    endif()
    add_test(NAME CaptureModePolicyTests COMMAND CaptureModePolicyTests)

    set(AUDIO_ONLY_CAPTURE_LINK_SOURCES
        src/capture/AudioOnlyCaptureGraph.cpp
        src/capture/PcmAudioBranch.cpp
        src/capture/CaptureGraph.cpp
        src/capture/CaptureModePolicy.cpp
        src/capture/AudioCaptureCallback.cpp
        src/capture/DirectShowHelpers.cpp
        src/capture/DeviceEnumerator.cpp
        src/audio/PcmRingBuffer.cpp
        src/audio/CaptureAudioFormat.cpp
        src/diagnostics/Logger.cpp
        src/config/AppPaths.cpp)
    foreach(forbidden_source IN ITEMS
            src/capture/VideoCaptureCallback.cpp
            src/video/CompressedDecoder.cpp
            src/video/D3D11Renderer.cpp)
        if(forbidden_source IN_LIST AUDIO_ONLY_CAPTURE_LINK_SOURCES)
            message(FATAL_ERROR "Audio-only boundary contains forbidden source: ${forbidden_source}")
        endif()
    endforeach()
    add_executable(AudioOnlyCaptureLinkTests
        tests/AudioOnlyCaptureLinkTests.cpp
        ${AUDIO_ONLY_CAPTURE_LINK_SOURCES})
    target_include_directories(AudioOnlyCaptureLinkTests PRIVATE src)
    set_target_properties(AudioOnlyCaptureLinkTests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_compile_definitions(AudioOnlyCaptureLinkTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN WINVER=0x0A00 _WIN32_WINNT=0x0A00)
    target_link_libraries(AudioOnlyCaptureLinkTests PRIVATE ole32 oleaut32 strmiids uuid shell32)
    if (MSVC)
        target_compile_options(AudioOnlyCaptureLinkTests PRIVATE /W4 /EHsc /permissive- /utf-8)
    endif()
    add_test(NAME AudioOnlyCaptureLinkTests COMMAND AudioOnlyCaptureLinkTests)

    add_executable(PcmAudioBranchTests
        tests/PcmAudioBranchTests.cpp
        src/capture/CaptureGraph.cpp
        src/capture/PcmAudioBranch.cpp
        src/capture/AudioCaptureCallback.cpp
        src/capture/DirectShowHelpers.cpp
        src/audio/PcmRingBuffer.cpp
        src/audio/CaptureAudioFormat.cpp
        src/diagnostics/Logger.cpp
        src/config/AppPaths.cpp)
    target_include_directories(PcmAudioBranchTests PRIVATE src)
    set_target_properties(PcmAudioBranchTests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_compile_definitions(PcmAudioBranchTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN WINVER=0x0A00 _WIN32_WINNT=0x0A00)
    target_link_libraries(PcmAudioBranchTests PRIVATE ole32 oleaut32 strmiids uuid shell32)
    if (MSVC)
        target_compile_options(PcmAudioBranchTests PRIVATE /W4 /EHsc /permissive- /utf-8)
    endif()
    add_test(NAME PcmAudioBranchTests COMMAND PcmAudioBranchTests)

    add_executable(LatestVideoFrameTests
        tests/LatestVideoFrameTests.cpp
        src/video/LatestVideoFrame.cpp
        src/capture/VideoCaptureCallback.cpp)
    target_include_directories(LatestVideoFrameTests PRIVATE src)
    set_target_properties(LatestVideoFrameTests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_compile_definitions(LatestVideoFrameTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    target_link_libraries(LatestVideoFrameTests PRIVATE strmiids uuid)
    if (MSVC)
        target_compile_options(LatestVideoFrameTests PRIVATE /W4 /EHsc /permissive- /utf-8)
    endif()
    add_test(NAME LatestVideoFrameTests COMMAND LatestVideoFrameTests)

    add_executable(WindowSizingTests
        tests/WindowSizingTests.cpp
        src/ui/WindowSizing.cpp)
    target_include_directories(WindowSizingTests PRIVATE src)
    set_target_properties(WindowSizingTests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_compile_definitions(WindowSizingTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    if (MSVC)
        target_compile_options(WindowSizingTests PRIVATE /W4 /EHsc /permissive- /utf-8)
    endif()
    add_test(NAME WindowSizingTests COMMAND WindowSizingTests)

    add_executable(OutputLayoutTests tests/OutputLayoutTests.cpp src/video/OutputLayout.cpp)
    target_include_directories(OutputLayoutTests PRIVATE src)
    set_target_properties(OutputLayoutTests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_compile_definitions(OutputLayoutTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    if (MSVC)
        target_compile_options(OutputLayoutTests PRIVATE /W4 /EHsc /permissive- /utf-8)
    endif()
    add_test(NAME OutputLayoutTests COMMAND OutputLayoutTests)

    add_executable(ApplicationTests tests/ApplicationTests.cpp src/app/LaunchOptions.cpp src/app/ApplicationPolicy.cpp)
    target_include_directories(ApplicationTests PRIVATE src)
    set_target_properties(ApplicationTests PROPERTIES WIN32_EXECUTABLE FALSE)
    target_compile_definitions(ApplicationTests PRIVATE UNICODE _UNICODE NOMINMAX WIN32_LEAN_AND_MEAN)
    if (MSVC)
        target_compile_options(ApplicationTests PRIVATE /W4 /EHsc /permissive- /utf-8)
    endif()
    add_test(NAME ApplicationTests COMMAND ApplicationTests)
endif()

target_compile_definitions(LowLatencyCaptureViewer PRIVATE
    UNICODE
    _UNICODE
    WINVER=0x0A00
    _WIN32_WINNT=0x0A00
    NOMINMAX
    WIN32_LEAN_AND_MEAN
)

target_link_libraries(LowLatencyCaptureViewer PRIVATE
    ole32
    oleaut32
    strmiids
    uuid
    avrt
    d3d11
    dxgi
    d2d1
    dwrite
    d3dcompiler
    shcore
    comctl32
    shell32
    mfplat
    mfuuid
    uxtheme
    dwmapi
)

if (MSVC)
    target_compile_options(LowLatencyCaptureViewer PRIVATE /W4 /EHsc /permissive- /utf-8)
endif()

install(TARGETS LowLatencyCaptureViewer RUNTIME DESTINATION .)
install(FILES LICENSE README.md README.ko.md DESIGN.txt BUILD_INFO.txt DEPENDENCIES.txt
        "실행안내.txt" GITHUB_PREP.md DESTINATION .)
install(DIRECTORY docs DESTINATION .)
