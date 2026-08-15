#include "audio/DefaultEndpointWatcher.h"

DefaultEndpointWatcher::DefaultEndpointWatcher(std::atomic<uint64_t>& generation)
    : generation_(generation) {}
STDMETHODIMP DefaultEndpointWatcher::QueryInterface(REFIID riid, void** object) {
    if (!object) return E_POINTER;
    if (riid == IID_IUnknown || riid == __uuidof(IMMNotificationClient)) {
        *object = static_cast<IMMNotificationClient*>(this); AddRef(); return S_OK;
    }
    *object = nullptr; return E_NOINTERFACE;
}
STDMETHODIMP_(ULONG) DefaultEndpointWatcher::AddRef() { return ++references_; }
STDMETHODIMP_(ULONG) DefaultEndpointWatcher::Release() { const ULONG count = --references_; if (!count) delete this; return count; }
STDMETHODIMP DefaultEndpointWatcher::OnDefaultDeviceChanged(EDataFlow flow, ERole role, LPCWSTR) {
    if (flow == eRender && role == eConsole) generation_.fetch_add(1, std::memory_order_acq_rel);
    return S_OK;
}
STDMETHODIMP DefaultEndpointWatcher::OnDeviceAdded(LPCWSTR) { return S_OK; }
STDMETHODIMP DefaultEndpointWatcher::OnDeviceRemoved(LPCWSTR) { return S_OK; }
STDMETHODIMP DefaultEndpointWatcher::OnDeviceStateChanged(LPCWSTR, DWORD) { return S_OK; }
STDMETHODIMP DefaultEndpointWatcher::OnPropertyValueChanged(LPCWSTR, const PROPERTYKEY) { return S_OK; }
