#pragma once

#include "app/AppTypes.h"
#include "config/AppSettings.h"

#include <atomic>
#include <cstdint>
#include <memory>
#include <string>

struct D3D11RendererRuntime {
    AppSettings& settings;
    std::atomic<bool>& osdVisible;
    std::atomic<uint64_t>& overlayGeneration;
    std::atomic<uint64_t>& overlayRenderedFrames;
    std::atomic<uint64_t>& volumeHudUntilMs;
    std::atomic<TransientHudContent>& transientHudContent;
    std::atomic<bool>& fullscreen;
    std::atomic<uint64_t>& outputConfigurationGeneration;
    std::atomic<int>& volumePercent;
    bool (*isEnglishUi)();
    std::wstring (*buildRuntimeOsdText)(int outputWidth, int outputHeight);
};

class D3D11Renderer {
public:
    static constexpr UINT kUploadSurfaceCount = 3;

    explicit D3D11Renderer(D3D11RendererRuntime runtime);
    ~D3D11Renderer();
    D3D11Renderer(const D3D11Renderer&) = delete;
    D3D11Renderer& operator=(const D3D11Renderer&) = delete;

    void reset();
    HRESULT deviceRemovedReason() const;
    HRESULT initialize(HWND hwnd, int width, int height, int fps,
                       VideoPixelFormat pixelFormat);
    void upload(const BYTE* pixels, UINT32 stride);
    HRESULT presentUploaded();
    bool allowTearing() const;
    bool discardUpdateAvailable() const;
    bool outputConfigurationChanged() const;

private:
    class Impl;
    std::unique_ptr<Impl> impl_;
};
