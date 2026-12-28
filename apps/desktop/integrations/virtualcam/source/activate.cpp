#include "source/activate.h"

namespace fusion::vcam {

HRESULT Activate::RuntimeClassInitialize()
{
    return MFCreateAttributes(&m_attributes, 4);
}

IFACEMETHODIMP Activate::ActivateObject(REFIID riid, void** object)
{
    if (!object) {
        return E_POINTER;
    }
    *object = nullptr;
    std::lock_guard lock(m_mutex);
    if (!m_source) {
        if (const HRESULT hr = Microsoft::WRL::MakeAndInitialize<MediaSource>(&m_source); FAILED(hr)) {
            return hr;
        }
    }
    return m_source->QueryInterface(riid, object);
}

IFACEMETHODIMP Activate::ShutdownObject()
{
    Microsoft::WRL::ComPtr<MediaSource> source;
    {
        std::lock_guard lock(m_mutex);
        source = std::move(m_source);
    }
    if (source) {
        source->Shutdown();
    }
    return S_OK;
}

IFACEMETHODIMP Activate::DetachObject()
{
    std::lock_guard lock(m_mutex);
    m_source.Reset();
    return S_OK;
}

} // namespace fusion::vcam
