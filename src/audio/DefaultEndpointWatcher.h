#pragma once

#include <mmdeviceapi.h>

#include <atomic>

class DefaultEndpointWatcher final : public IMMNotificationClient {
public:
    explicit DefaultEndpointWatcher(std::atomic<uint64_t>& generation);
    STDMETHODIMP QueryInterface(REFIID riid, void** object) override;
    STDMETHODIMP_(ULONG) AddRef() override;
    STDMETHODIMP_(ULONG) Release() override;
    STDMETHODIMP OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR id) override;
    STDMETHODIMP OnDeviceAdded(LPCWSTR id) override;
    STDMETHODIMP OnDeviceRemoved(LPCWSTR id) override;
    STDMETHODIMP OnDeviceStateChanged(LPCWSTR id, DWORD state) override;
    STDMETHODIMP OnPropertyValueChanged(LPCWSTR id, const PROPERTYKEY key) override;
private:
    std::atomic<ULONG> references_{1};
    std::atomic<uint64_t>& generation_;
};
