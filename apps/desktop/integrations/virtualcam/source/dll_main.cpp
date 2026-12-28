// Entry points of fusion_vcam.dll, the media source of the virtual camera: a COM server in
// the process (regsvr32 or the installer registers it for the whole machine, since
// Windows' camera service reads the registration of the machine).

#include "source/activate.h"
#include "source/source_common.h"
#include "virtualcam/vcam_shared.h"

#include <string>

using Microsoft::WRL::ComPtr;

namespace {

HMODULE g_module = nullptr;
std::atomic<long> g_locks{0};

CLSID sourceClsid()
{
    CLSID clsid{};
    CLSIDFromString(fusion::vcam::kSourceClsid, &clsid);
    return clsid;
}

class ClassFactory final
    : public Microsoft::WRL::RuntimeClass<Microsoft::WRL::RuntimeClassFlags<Microsoft::WRL::ClassicCom>, IClassFactory> {
public:
    IFACEMETHODIMP CreateInstance(IUnknown* outer, REFIID riid, void** object) override
    {
        if (!object) {
            return E_POINTER;
        }
        *object = nullptr;
        if (outer) {
            return CLASS_E_NOAGGREGATION;
        }
        ComPtr<fusion::vcam::Activate> activate;
        if (const HRESULT hr = Microsoft::WRL::MakeAndInitialize<fusion::vcam::Activate>(&activate); FAILED(hr)) {
            return hr;
        }
        return activate->QueryInterface(riid, object);
    }
    IFACEMETHODIMP LockServer(BOOL lock) override
    {
        lock ? ++g_locks : --g_locks;
        return S_OK;
    }

private:
    fusion::vcam::ObjectCount m_count;
};

const std::wstring kClassKey = std::wstring(L"Software\\Classes\\CLSID\\") + fusion::vcam::kSourceClsid;

LSTATUS setValue(HKEY key, const wchar_t* name, const std::wstring& value)
{
    return RegSetValueExW(key, name, 0, REG_SZ, reinterpret_cast<const BYTE*>(value.c_str()),
                          static_cast<DWORD>((value.size() + 1) * sizeof(wchar_t)));
}

} // namespace

BOOL APIENTRY DllMain(HMODULE module, DWORD reason, LPVOID)
{
    if (reason == DLL_PROCESS_ATTACH) {
        g_module = module;
        DisableThreadLibraryCalls(module);
    }
    return TRUE;
}

STDAPI DllGetClassObject(REFCLSID clsid, REFIID riid, LPVOID* object)
{
    if (!object) {
        return E_POINTER;
    }
    *object = nullptr;
    if (clsid != sourceClsid()) {
        return CLASS_E_CLASSNOTAVAILABLE;
    }
    ComPtr<ClassFactory> factory = Microsoft::WRL::Make<ClassFactory>();
    if (!factory) {
        return E_OUTOFMEMORY;
    }
    return factory->QueryInterface(riid, object);
}

STDAPI DllCanUnloadNow()
{
    return fusion::vcam::g_objects == 0 && g_locks == 0 ? S_OK : S_FALSE;
}

STDAPI DllRegisterServer()
{
    wchar_t path[MAX_PATH] = {};
    if (!GetModuleFileNameW(g_module, path, MAX_PATH)) {
        return HRESULT_FROM_WIN32(GetLastError());
    }
    HKEY classKey = nullptr;
    LSTATUS status = RegCreateKeyExW(HKEY_LOCAL_MACHINE, kClassKey.c_str(), 0, nullptr, 0, KEY_WRITE, nullptr,
                                     &classKey, nullptr);
    if (status != ERROR_SUCCESS) {
        return HRESULT_FROM_WIN32(status);
    }
    status = setValue(classKey, nullptr, L"Fusion Live Studio Virtual Camera");
    HKEY serverKey = nullptr;
    if (status == ERROR_SUCCESS) {
        status = RegCreateKeyExW(classKey, L"InprocServer32", 0, nullptr, 0, KEY_WRITE, nullptr, &serverKey, nullptr);
    }
    if (status == ERROR_SUCCESS) {
        status = setValue(serverKey, nullptr, path);
    }
    if (status == ERROR_SUCCESS) {
        status = setValue(serverKey, L"ThreadingModel", L"Both");
    }
    if (serverKey) {
        RegCloseKey(serverKey);
    }
    RegCloseKey(classKey);
    return HRESULT_FROM_WIN32(status);
}

STDAPI DllUnregisterServer()
{
    const LSTATUS status = RegDeleteTreeW(HKEY_LOCAL_MACHINE, kClassKey.c_str());
    return status == ERROR_SUCCESS || status == ERROR_FILE_NOT_FOUND ? S_OK : HRESULT_FROM_WIN32(status);
}
