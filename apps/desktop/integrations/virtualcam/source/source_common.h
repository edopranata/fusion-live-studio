#pragma once

// Windows headers of the virtual camera's media source (Media Foundation, kernel
// streaming), and helpers shared by its classes.

#ifndef WIN32_LEAN_AND_MEAN
#define WIN32_LEAN_AND_MEAN
#endif
#ifndef NOMINMAX
#define NOMINMAX
#endif
#include <windows.h>

#include <mfapi.h>
#include <mferror.h>
#include <mfidl.h>
#include <wrl/client.h>
#include <wrl/implements.h>
// After the COM headers: ks.h defines GUID_NULL as a macro, which cguid.h cannot take.
#include <ks.h>
#include <ksmedia.h>

#include <atomic>

// IKsControl, which the camera service asks media sources and streams for. ks.h declares it
// for drivers only and ksproxy.h needs DirectShow; this is the user-mode declaration.
#ifndef _IKsControl_
#define _IKsControl_
MIDL_INTERFACE("28F54685-06FD-11D2-B27A-00A0C9223196")
IKsControl : public IUnknown {
public:
    STDMETHOD(KsProperty)(PKSPROPERTY property, ULONG propertyLength, LPVOID data, ULONG dataLength,
                          ULONG* bytesReturned) = 0;
    STDMETHOD(KsMethod)(PKSMETHOD method, ULONG methodLength, LPVOID data, ULONG dataLength,
                        ULONG* bytesReturned) = 0;
    STDMETHOD(KsEvent)(PKSEVENT event, ULONG eventLength, LPVOID data, ULONG dataLength,
                       ULONG* bytesReturned) = 0;
};
#endif

namespace fusion::vcam {

// Objects of this module alive, for DllCanUnloadNow.
inline std::atomic<long> g_objects{0};

struct ObjectCount {
    ObjectCount() { ++g_objects; }
    ~ObjectCount() { --g_objects; }
    ObjectCount(const ObjectCount&) = delete;
    ObjectCount& operator=(const ObjectCount&) = delete;
};

// Kernel streaming properties: the camera has none (no exposure, zoom, ...).
inline constexpr HRESULT kNoKsProperty = HRESULT_FROM_WIN32(ERROR_SET_NOT_FOUND);

} // namespace fusion::vcam
