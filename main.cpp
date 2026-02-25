// DesktopNameDisplay - Windows 11 Virtual Desktop Name System Tray App
// Pure C++ Win32 - No external dependencies
// Uses undocumented COM interfaces for virtual desktop info

#ifndef UNICODE
#define UNICODE
#endif
#ifndef _UNICODE
#define _UNICODE
#endif

#include <windows.h>
#include <shellapi.h>
#include <objbase.h>
#include <gdiplus.h>
using Gdiplus::GraphicsPath; // forward for CreateTextIcon
#include <wchar.h>
#include <stdio.h>

#pragma comment(lib, "gdiplus.lib")

// ============================================================================
// Debug Logging
// ============================================================================

static FILE* g_logFile = nullptr;

static void LogInit() {
    wchar_t path[MAX_PATH];
    GetModuleFileNameW(nullptr, path, MAX_PATH);
    // Replace .exe with .log
    wchar_t* dot = wcsrchr(path, L'.');
    if (dot) wcscpy_s(dot, 5, L".log");
    g_logFile = _wfopen(path, L"w");
}

static void Log(const char* fmt, ...) {
    if (!g_logFile) return;
    va_list args;
    va_start(args, fmt);
    vfprintf(g_logFile, fmt, args);
    va_end(args);
    fprintf(g_logFile, "\n");
    fflush(g_logFile);
}

// ============================================================================
// Constants
// ============================================================================

static const wchar_t* APP_NAME        = L"DesktopNameDisplay";
static const wchar_t* WND_CLASS       = L"DesktopNameDisplayClass";
static const wchar_t* OVERLAY_WND_CLASS = L"DesktopNameOverlayClass";
static const wchar_t* MUTEX_NAME      = L"Global\\DesktopNameDisplayMutex";

static const UINT WM_TRAYICON         = WM_APP + 1;
static const UINT WM_DESKTOP_CHANGED  = WM_APP + 2;

static const UINT_PTR TIMER_POLL      = 1;
static const UINT POLL_INTERVAL_MS    = 300;

static const int TRAY_ICON_ID         = 1;
static const int IDM_EXIT             = 1001;

// ============================================================================
// GUIDs - Undocumented COM interfaces for Windows 11 Virtual Desktops
// ============================================================================

// CLSID for ImmersiveShell
static const CLSID CLSID_ImmersiveShell = {
    0xC2F03A33, 0x21F5, 0x47FA,
    { 0xB4, 0xBB, 0x15, 0x63, 0x62, 0xA2, 0xF2, 0x39 }
};

// IVirtualDesktop (Windows 11 22H2+)
// {3F07F4BE-B107-441A-AF0F-39D82529072C}
static const IID IID_IVirtualDesktop = {
    0x3F07F4BE, 0xB107, 0x441A,
    { 0xAF, 0x0F, 0x39, 0xD8, 0x25, 0x29, 0x07, 0x2C }
};

// IVirtualDesktopManagerInternal (Windows 11 24H2)
// {53F5CA0B-158F-4124-900C-057158060B27}
static const IID IID_IVirtualDesktopManagerInternal = {
    0x53F5CA0B, 0x158F, 0x4124,
    { 0x90, 0x0C, 0x05, 0x71, 0x58, 0x06, 0x0B, 0x27 }
};

// IVirtualDesktopNotification
// {B9E5E94D-233E-49AB-AF5C-2B4541C3AADE}
static const IID IID_IVirtualDesktopNotification = {
    0xB9E5E94D, 0x233E, 0x49AB,
    { 0xAF, 0x5C, 0x2B, 0x45, 0x41, 0xC3, 0xAA, 0xDE }
};

// IVirtualDesktopNotificationService
// {0CD45E71-D927-4F15-8B0A-8FEF525337BF}
static const IID IID_IVirtualDesktopNotificationService = {
    0x0CD45E71, 0xD927, 0x4F15,
    { 0x8B, 0x0A, 0x8F, 0xEF, 0x52, 0x53, 0x37, 0xBF }
};

// IServiceProvider (standard COM)
static const IID IID_IServiceProvider_VS = {
    0x6D5140C1, 0x7436, 0x11CE,
    { 0x80, 0x34, 0x00, 0xAA, 0x00, 0x60, 0x09, 0xFA }
};

// GUID for VirtualDesktop service
static const CLSID CLSID_VirtualDesktopManagerInternal = {
    0xC5E0CDCA, 0x7B6E, 0x41B2,
    { 0x9F, 0xC4, 0xD9, 0x39, 0x75, 0xCC, 0x46, 0x7B }
};

// GUID for VirtualDesktopNotificationService
static const CLSID CLSID_VirtualDesktopNotificationService = {
    0xA501FDEC, 0x4A09, 0x464C,
    { 0xAE, 0x4E, 0x1B, 0x9C, 0x21, 0xB8, 0x49, 0x18 }
};

// ============================================================================
// HSTRING dynamic loading (avoid WinRT headers)
// ============================================================================

typedef void* HSTRING;

typedef HRESULT (WINAPI *PFN_WindowsGetStringRawBuffer)(HSTRING string, UINT32* length);
typedef HRESULT (WINAPI *PFN_WindowsDeleteString)(HSTRING string);

static PFN_WindowsGetStringRawBuffer pWindowsGetStringRawBuffer = nullptr;
static PFN_WindowsDeleteString pWindowsDeleteString = nullptr;

static bool LoadHStringFunctions() {
    HMODULE hCombase = LoadLibraryW(L"combase.dll");
    if (!hCombase) return false;

    pWindowsGetStringRawBuffer = (PFN_WindowsGetStringRawBuffer)
        GetProcAddress(hCombase, "WindowsGetStringRawBuffer");
    pWindowsDeleteString = (PFN_WindowsDeleteString)
        GetProcAddress(hCombase, "WindowsDeleteString");

    return pWindowsGetStringRawBuffer != nullptr;
}

static const wchar_t* HStringToWChar(HSTRING hs, UINT32* outLen = nullptr) {
    if (!pWindowsGetStringRawBuffer || !hs) {
        if (outLen) *outLen = 0;
        return L"";
    }
    UINT32 len = 0;
    // WindowsGetStringRawBuffer actually returns const wchar_t* directly
    const wchar_t* buf = nullptr;
    // The function signature: PCWSTR WindowsGetStringRawBuffer(HSTRING, UINT32*)
    // But we declared it as HRESULT return. Let's fix with proper typedef.
    // Actually, WindowsGetStringRawBuffer returns PCWSTR, not HRESULT. Redeclare:
    typedef const wchar_t* (WINAPI *PFN_RawBuffer)(HSTRING, UINT32*);
    PFN_RawBuffer fn = (PFN_RawBuffer)(void*)pWindowsGetStringRawBuffer;
    buf = fn(hs, &len);
    if (outLen) *outLen = len;
    return buf ? buf : L"";
}

// ============================================================================
// IObjectArray - standard COM interface
// ============================================================================

MIDL_INTERFACE("92CA9DCD-5622-4BBA-A805-5E9F541BD8C9")
IObjectArray : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE GetCount(UINT * pcObjects) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetAt(UINT uiIndex, REFIID riid, void** ppv) = 0;
};

// ============================================================================
// IServiceProvider
// ============================================================================

MIDL_INTERFACE("6D5140C1-7436-11CE-8034-00AA006009FA")
IServiceProvider_VS : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE QueryService(REFGUID guidService, REFIID riid, void** ppvObject) = 0;
};

// ============================================================================
// IVirtualDesktop
// ============================================================================

MIDL_INTERFACE("3F07F4BE-B107-441A-AF0F-39D82529072C")
IVirtualDesktop : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE IsViewVisible(IUnknown* pView, BOOL* pfVisible) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetID(GUID* pGuid) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetName(HSTRING* pName) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetWallpaperPath(HSTRING* pPath) = 0;
    virtual HRESULT STDMETHODCALLTYPE IsRemote(BOOL* pfRemote) = 0;
};

// ============================================================================
// IVirtualDesktopManagerInternal
// ============================================================================

MIDL_INTERFACE("53F5CA0B-158F-4124-900C-057158060B27")
IVirtualDesktopManagerInternal : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE GetCount(UINT* pCount) = 0;
    virtual HRESULT STDMETHODCALLTYPE MoveViewToDesktop(IUnknown* pView, IVirtualDesktop* pDesktop) = 0;
    virtual HRESULT STDMETHODCALLTYPE CanViewMoveDesktops(IUnknown* pView, BOOL* pfCan) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetCurrentDesktop(IVirtualDesktop** ppDesktop) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDesktops(IObjectArray** ppDesktops) = 0;
    // Additional methods we don't use but need for vtable alignment
    virtual HRESULT STDMETHODCALLTYPE GetAdjacentDesktop(IVirtualDesktop* pFrom, int direction, IVirtualDesktop** ppDesktop) = 0;
    virtual HRESULT STDMETHODCALLTYPE SwitchDesktop(IVirtualDesktop* pDesktop) = 0;
    virtual HRESULT STDMETHODCALLTYPE SwitchDesktopAndMoveForegroundView(IVirtualDesktop* pDesktop) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateDesktop(IVirtualDesktop** ppDesktop) = 0;
    virtual HRESULT STDMETHODCALLTYPE MoveDesktop(IVirtualDesktop* pDesktop, int nIndex) = 0;
    virtual HRESULT STDMETHODCALLTYPE RemoveDesktop(IVirtualDesktop* pRemove, IVirtualDesktop* pFallback) = 0;
    virtual HRESULT STDMETHODCALLTYPE FindDesktop(REFGUID desktopId, IVirtualDesktop** ppDesktop) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetDesktopSwitchIncludeExcludeViews(IVirtualDesktop* pDesktop, IObjectArray** ppViews1, IObjectArray** ppViews2) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDesktopName(IVirtualDesktop* pDesktop, HSTRING name) = 0;
    virtual HRESULT STDMETHODCALLTYPE SetDesktopWallpaper(IVirtualDesktop* pDesktop, HSTRING path) = 0;
    virtual HRESULT STDMETHODCALLTYPE UpdateWallpaperPathForAllDesktops(HSTRING path) = 0;
    virtual HRESULT STDMETHODCALLTYPE CopyDesktopState(IUnknown* pView0, IUnknown* pView1) = 0;
    virtual HRESULT STDMETHODCALLTYPE CreateRemoteDesktop(HSTRING path, IVirtualDesktop** ppDesktop) = 0;
    virtual HRESULT STDMETHODCALLTYPE SwitchRemoteDesktop(IVirtualDesktop* pDesktop, void* switchtype) = 0;
    virtual HRESULT STDMETHODCALLTYPE SwitchDesktopWithAnimation(IVirtualDesktop* pDesktop) = 0;
    virtual HRESULT STDMETHODCALLTYPE GetLastActiveDesktop(IVirtualDesktop** ppDesktop) = 0;
    virtual HRESULT STDMETHODCALLTYPE WaitForAnimationToComplete() = 0;
};

// ============================================================================
// IVirtualDesktopNotification - we implement this as a sink
// ============================================================================

MIDL_INTERFACE("B9E5E94D-233E-49AB-AF5C-2B4541C3AADE")
IVirtualDesktopNotification : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE VirtualDesktopCreated(IObjectArray* pMonitors, IVirtualDesktop* pDesktop) = 0;
    virtual HRESULT STDMETHODCALLTYPE VirtualDesktopDestroyBegin(IObjectArray* pMonitors, IVirtualDesktop* pDesktopDestroyed, IVirtualDesktop* pDesktopFallback) = 0;
    virtual HRESULT STDMETHODCALLTYPE VirtualDesktopDestroyFailed(IObjectArray* pMonitors, IVirtualDesktop* pDesktopDestroyed, IVirtualDesktop* pDesktopFallback) = 0;
    virtual HRESULT STDMETHODCALLTYPE VirtualDesktopDestroyed(IObjectArray* pMonitors, IVirtualDesktop* pDesktopDestroyed, IVirtualDesktop* pDesktopFallback) = 0;
    virtual HRESULT STDMETHODCALLTYPE VirtualDesktopIsPerMonitorChanged(BOOL fIsPerMonitor) = 0;
    virtual HRESULT STDMETHODCALLTYPE VirtualDesktopMoved(IObjectArray* pMonitors, IVirtualDesktop* pDesktop, int nFromIndex, int nToIndex) = 0;
    virtual HRESULT STDMETHODCALLTYPE VirtualDesktopNameChanged(IVirtualDesktop* pDesktop, HSTRING newName) = 0;
    virtual HRESULT STDMETHODCALLTYPE ViewVirtualDesktopChanged(IUnknown* pView) = 0;
    virtual HRESULT STDMETHODCALLTYPE CurrentVirtualDesktopChanged(IObjectArray* pMonitors, IVirtualDesktop* pDesktopOld, IVirtualDesktop* pDesktopNew) = 0;
    virtual HRESULT STDMETHODCALLTYPE VirtualDesktopWallpaperChanged(IVirtualDesktop* pDesktop, HSTRING newPath) = 0;
    // Padding for future vtable entries
    virtual HRESULT STDMETHODCALLTYPE Proc13() = 0;
    virtual HRESULT STDMETHODCALLTYPE Proc14() = 0;
};

// ============================================================================
// IVirtualDesktopNotificationService
// ============================================================================

MIDL_INTERFACE("0CD45E71-D927-4F15-8B0A-8FEF525337BF")
IVirtualDesktopNotificationService : public IUnknown {
public:
    virtual HRESULT STDMETHODCALLTYPE Register(IVirtualDesktopNotification* pNotification, DWORD* pdwCookie) = 0;
    virtual HRESULT STDMETHODCALLTYPE Unregister(DWORD dwCookie) = 0;
};

// ============================================================================
// Global state
// ============================================================================

static HWND g_hWnd = nullptr;
static HWND g_hOverlayWnd = nullptr;
static bool g_bOverlayMoved = false;
static ULONG_PTR g_gdiplusToken = 0;
static NOTIFYICONDATAW g_nid = {};
static HICON g_hCurrentIcon = nullptr;
static UINT g_msgTaskbarCreated = 0;
static HANDLE g_hMutex = nullptr;

static IVirtualDesktopManagerInternal* g_pDesktopManager = nullptr;
static IVirtualDesktopNotificationService* g_pNotificationService = nullptr;
static DWORD g_dwNotificationCookie = 0;
static bool g_bUsingPolling = false;

static wchar_t g_currentDesktopName[256] = {};
static int g_currentDesktopNumber = 0;
static DWORD g_lastReinitAttempt = 0;
static const DWORD REINIT_COOLDOWN_MS = 5000; // Don't retry COM re-init more than once per 5s

// ============================================================================
// Notification Sink Implementation
// ============================================================================

class VirtualDesktopNotificationSink : public IVirtualDesktopNotification {
    LONG m_refCount = 1;
public:
    // IUnknown
    HRESULT STDMETHODCALLTYPE QueryInterface(REFIID riid, void** ppv) override {
        if (!ppv) return E_POINTER;
        if (riid == IID_IUnknown || riid == IID_IVirtualDesktopNotification) {
            *ppv = static_cast<IVirtualDesktopNotification*>(this);
            AddRef();
            return S_OK;
        }
        *ppv = nullptr;
        return E_NOINTERFACE;
    }

    ULONG STDMETHODCALLTYPE AddRef() override {
        return InterlockedIncrement(&m_refCount);
    }

    ULONG STDMETHODCALLTYPE Release() override {
        LONG ref = InterlockedDecrement(&m_refCount);
        if (ref == 0) delete this;
        return ref;
    }

    // IVirtualDesktopNotification
    HRESULT STDMETHODCALLTYPE VirtualDesktopCreated(IObjectArray*, IVirtualDesktop*) override {
        PostMessageW(g_hWnd, WM_DESKTOP_CHANGED, 0, 0);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE VirtualDesktopDestroyBegin(IObjectArray*, IVirtualDesktop*, IVirtualDesktop*) override {
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE VirtualDesktopDestroyFailed(IObjectArray*, IVirtualDesktop*, IVirtualDesktop*) override {
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE VirtualDesktopDestroyed(IObjectArray*, IVirtualDesktop*, IVirtualDesktop*) override {
        PostMessageW(g_hWnd, WM_DESKTOP_CHANGED, 0, 0);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE VirtualDesktopIsPerMonitorChanged(BOOL) override {
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE VirtualDesktopMoved(IObjectArray*, IVirtualDesktop*, int, int) override {
        PostMessageW(g_hWnd, WM_DESKTOP_CHANGED, 0, 0);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE VirtualDesktopNameChanged(IVirtualDesktop*, HSTRING) override {
        PostMessageW(g_hWnd, WM_DESKTOP_CHANGED, 0, 0);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE ViewVirtualDesktopChanged(IUnknown*) override {
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE CurrentVirtualDesktopChanged(IObjectArray*, IVirtualDesktop*, IVirtualDesktop*) override {
        Log(">>> CurrentVirtualDesktopChanged callback fired");
        PostMessageW(g_hWnd, WM_DESKTOP_CHANGED, 0, 0);
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE VirtualDesktopWallpaperChanged(IVirtualDesktop*, HSTRING) override {
        return S_OK;
    }

    HRESULT STDMETHODCALLTYPE Proc13() override { return S_OK; }
    HRESULT STDMETHODCALLTYPE Proc14() override { return S_OK; }
};

static VirtualDesktopNotificationSink* g_pSink = nullptr;

// ============================================================================
// COM Bootstrap
// ============================================================================

static bool InitializeCOMInterfaces() {
    IServiceProvider_VS* pServiceProvider = nullptr;
    HRESULT hr = CoCreateInstance(
        CLSID_ImmersiveShell, nullptr, CLSCTX_LOCAL_SERVER,
        IID_IServiceProvider_VS, (void**)&pServiceProvider
    );
    if (FAILED(hr) || !pServiceProvider) {
        Log("CoCreateInstance ImmersiveShell failed: 0x%08X", (unsigned)hr);
        return false;
    }
    Log("ImmersiveShell OK");

    // Get IVirtualDesktopManagerInternal
    hr = pServiceProvider->QueryService(
        CLSID_VirtualDesktopManagerInternal,
        IID_IVirtualDesktopManagerInternal,
        (void**)&g_pDesktopManager
    );
    if (FAILED(hr) || !g_pDesktopManager) {
        Log("QueryService DesktopManagerInternal failed: 0x%08X", (unsigned)hr);
        pServiceProvider->Release();
        return false;
    }
    Log("DesktopManagerInternal OK");

    // Get IVirtualDesktopNotificationService
    hr = pServiceProvider->QueryService(
        CLSID_VirtualDesktopNotificationService,
        IID_IVirtualDesktopNotificationService,
        (void**)&g_pNotificationService
    );
    if (FAILED(hr) || !g_pNotificationService) {
        Log("QueryService NotificationService failed: 0x%08X (will poll)", (unsigned)hr);
        g_pNotificationService = nullptr;
    } else {
        Log("NotificationService OK");
    }

    pServiceProvider->Release();
    return true;
}

static void RegisterNotificationSink() {
    if (!g_pNotificationService) {
        Log("No notification service, using polling");
        g_bUsingPolling = true;
        return;
    }

    g_pSink = new VirtualDesktopNotificationSink();
    HRESULT hr = g_pNotificationService->Register(g_pSink, &g_dwNotificationCookie);
    if (FAILED(hr)) {
        Log("Register notification sink failed: 0x%08X, using polling", (unsigned)hr);
        g_pSink->Release();
        g_pSink = nullptr;
        g_dwNotificationCookie = 0;
        g_bUsingPolling = true;
    } else {
        Log("Notification sink registered, cookie=%u", g_dwNotificationCookie);
    }
}

static void UnregisterNotificationSink() {
    if (g_pNotificationService && g_dwNotificationCookie) {
        g_pNotificationService->Unregister(g_dwNotificationCookie);
        g_dwNotificationCookie = 0;
    }
    if (g_pSink) {
        g_pSink->Release();
        g_pSink = nullptr;
    }
}

static void CleanupCOM() {
    UnregisterNotificationSink();
    if (g_pNotificationService) {
        g_pNotificationService->Release();
        g_pNotificationService = nullptr;
    }
    if (g_pDesktopManager) {
        g_pDesktopManager->Release();
        g_pDesktopManager = nullptr;
    }
}

static bool ReinitializeCOM() {
    DWORD now = GetTickCount();
    if (now - g_lastReinitAttempt < REINIT_COOLDOWN_MS) return false;
    g_lastReinitAttempt = now;

    Log("ReinitializeCOM: COM interfaces stale, re-initializing...");

    // Release stale pointers directly — don't call Unregister on a dead proxy,
    // the notification sink registration dies with the COM server anyway.
    if (g_pSink) {
        g_pSink->Release();
        g_pSink = nullptr;
    }
    g_dwNotificationCookie = 0;

    if (g_pNotificationService) {
        g_pNotificationService->Release();
        g_pNotificationService = nullptr;
    }
    if (g_pDesktopManager) {
        g_pDesktopManager->Release();
        g_pDesktopManager = nullptr;
    }

    if (!InitializeCOMInterfaces()) {
        Log("ReinitializeCOM: failed to re-init COM interfaces");
        return false;
    }

    RegisterNotificationSink();
    Log("ReinitializeCOM: success");
    return true;
}

// ============================================================================
// Desktop Info Query
// ============================================================================

static bool GetCurrentDesktopInfo(wchar_t* nameOut, int nameBufSize, int* numberOut) {
    if (!g_pDesktopManager) { Log("GetCurrentDesktopInfo: no manager"); return false; }

    IVirtualDesktop* pCurrent = nullptr;
    HRESULT hr = g_pDesktopManager->GetCurrentDesktop(&pCurrent);
    if (FAILED(hr) || !pCurrent) { Log("GetCurrentDesktop failed: 0x%08X", (unsigned)hr); return false; }

    GUID currentId = {};
    hr = pCurrent->GetID(&currentId);
    Log("GetID hr=0x%08X guid={%08X-%04X-%04X-...}", (unsigned)hr,
        currentId.Data1, currentId.Data2, currentId.Data3);

    // Get the name
    HSTRING hName = nullptr;
    hr = pCurrent->GetName(&hName);
    Log("GetName hr=0x%08X hName=%p", (unsigned)hr, (void*)hName);
    if (SUCCEEDED(hr) && hName) {
        UINT32 len = 0;
        const wchar_t* raw = HStringToWChar(hName, &len);
        Log("  name len=%u raw='%ls'", len, raw ? raw : L"(null)");
        if (len > 0 && raw[0] != L'\0') {
            wcsncpy_s(nameOut, nameBufSize, raw, _TRUNCATE);
        } else {
            nameOut[0] = L'\0';
        }
        if (pWindowsDeleteString) pWindowsDeleteString(hName);
    } else {
        nameOut[0] = L'\0';
    }

    // Find index in desktop list
    *numberOut = 1;
    IObjectArray* pDesktops = nullptr;
    hr = g_pDesktopManager->GetDesktops(&pDesktops);
    Log("GetDesktops hr=0x%08X pDesktops=%p", (unsigned)hr, (void*)pDesktops);
    if (SUCCEEDED(hr) && pDesktops) {
        UINT count = 0;
        pDesktops->GetCount(&count);
        Log("Desktop count=%u", count);
        bool found = false;
        for (UINT i = 0; i < count; i++) {
            IVirtualDesktop* pDesk = nullptr;
            hr = pDesktops->GetAt(i, IID_IVirtualDesktop, (void**)&pDesk);
            if (SUCCEEDED(hr) && pDesk) {
                GUID id = {};
                pDesk->GetID(&id);
                Log("  desk[%u] guid={%08X-%04X-%04X-...} %s", i,
                    id.Data1, id.Data2, id.Data3,
                    IsEqualGUID(id, currentId) ? "<<MATCH>>" : "");
                if (IsEqualGUID(id, currentId)) {
                    *numberOut = (int)(i + 1);
                    found = true;
                    pDesk->Release();
                    break;
                }
                pDesk->Release();
            } else {
                Log("  desk[%u] GetAt failed: 0x%08X", i, (unsigned)hr);
            }
        }
        if (!found) Log("  WARNING: current desktop GUID not found in list!");
        pDesktops->Release();
    }

    Log("GetCurrentDesktopInfo: number=%d name='%ls'", *numberOut, nameOut);
    pCurrent->Release();
    return true;
}

// ============================================================================
// Icon Rendering
// ============================================================================

static HICON CreateTextIcon(const wchar_t* text) {
    using namespace Gdiplus;

    // Use larger icon size for better quality - 2x the small icon size
    int cxSmall = GetSystemMetrics(SM_CXSMICON);
    int cySmall = GetSystemMetrics(SM_CYSMICON);
    int cx = cxSmall * 2;
    int cy = cySmall * 2;
    if (cx < 32) cx = 32;
    if (cy < 32) cy = 32;

    // Create 32-bit ARGB bitmap
    Bitmap bitmap(cx, cy, PixelFormat32bppARGB);
    Graphics g(&bitmap);

    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.SetPixelOffsetMode(PixelOffsetModeHighQuality);

    // Clear to transparent
    g.Clear(Color(0, 0, 0, 0));

    // Draw rounded rectangle background
    int radius = cx / 5;
    GraphicsPath path;
    path.AddArc(0, 0, radius * 2, radius * 2, 180, 90);
    path.AddArc(cx - radius * 2, 0, radius * 2, radius * 2, 270, 90);
    path.AddArc(cx - radius * 2, cy - radius * 2, radius * 2, radius * 2, 0, 90);
    path.AddArc(0, cy - radius * 2, radius * 2, radius * 2, 90, 90);
    path.CloseFigure();

    SolidBrush bgBrush(Color(240, 45, 45, 45));
    g.FillPath(&bgBrush, &path);

    // Font size scaled to icon
    int textLen = (int)wcslen(text);
    REAL fontSize = (REAL)(cy * 0.55);
    if (textLen > 2) fontSize = (REAL)(cy * 0.42);

    FontFamily fontFamily(L"Segoe UI");
    Font font(&fontFamily, fontSize, FontStyleBold, UnitPixel);

    // Measure text for centering
    RectF layoutRect(0, 0, (REAL)cx, (REAL)cy);
    RectF boundingBox;
    StringFormat fmt;
    fmt.SetAlignment(StringAlignmentCenter);
    fmt.SetLineAlignment(StringAlignmentCenter);
    fmt.SetFormatFlags(StringFormatFlagsNoWrap);

    // Draw text with slight shadow for depth
    SolidBrush shadowBrush(Color(80, 0, 0, 0));
    RectF shadowRect(1, 1, (REAL)cx, (REAL)cy);
    g.DrawString(text, -1, &font, shadowRect, &fmt, &shadowBrush);

    // Draw white text
    SolidBrush textBrush(Color(255, 255, 255, 255));
    g.DrawString(text, -1, &font, layoutRect, &fmt, &textBrush);

    // Convert GDI+ Bitmap to HICON
    HICON hIcon = nullptr;
    bitmap.GetHICON(&hIcon);

    return hIcon;
}

// ============================================================================
// Tray Icon Management
// ============================================================================

static void AddTrayIcon(HWND hWnd) {
    g_nid = {};
    g_nid.cbSize = sizeof(NOTIFYICONDATAW);
    g_nid.hWnd = hWnd;
    g_nid.uID = TRAY_ICON_ID;
    g_nid.uFlags = NIF_ICON | NIF_TIP | NIF_MESSAGE;
    g_nid.uCallbackMessage = WM_TRAYICON;
    g_nid.hIcon = g_hCurrentIcon;
    wcscpy_s(g_nid.szTip, APP_NAME);

    Shell_NotifyIconW(NIM_ADD, &g_nid);

    // Set version for modern behavior
    g_nid.uVersion = NOTIFYICON_VERSION_4;
    Shell_NotifyIconW(NIM_SETVERSION, &g_nid);
}

static void UpdateTrayIcon() {
    if (!g_hWnd) return;

    // Determine display text
    wchar_t iconText[8] = {};
    wchar_t tooltip[128] = {};

    if (g_currentDesktopName[0] != L'\0') {
        // Has a user-set name - show first 2-3 chars
        int copyLen = 3;
        int nameLen = (int)wcslen(g_currentDesktopName);
        if (nameLen <= 3) copyLen = nameLen;
        wcsncpy_s(iconText, g_currentDesktopName, copyLen);

        _snwprintf_s(tooltip, _TRUNCATE, L"Desktop %d: %s", g_currentDesktopNumber, g_currentDesktopName);
    } else {
        // No name - show number
        _snwprintf_s(iconText, _TRUNCATE, L"%d", g_currentDesktopNumber);
        _snwprintf_s(tooltip, _TRUNCATE, L"Desktop %d", g_currentDesktopNumber);
    }

    // Destroy old icon
    if (g_hCurrentIcon) {
        DestroyIcon(g_hCurrentIcon);
        g_hCurrentIcon = nullptr;
    }

    g_hCurrentIcon = CreateTextIcon(iconText);

    g_nid.hIcon = g_hCurrentIcon;
    wcscpy_s(g_nid.szTip, tooltip);
    g_nid.uFlags = NIF_ICON | NIF_TIP;
    Shell_NotifyIconW(NIM_MODIFY, &g_nid);
}

static void RemoveTrayIcon() {
    Shell_NotifyIconW(NIM_DELETE, &g_nid);
    if (g_hCurrentIcon) {
        DestroyIcon(g_hCurrentIcon);
        g_hCurrentIcon = nullptr;
    }
}

// ============================================================================
// Overlay Window
// ============================================================================

static void UpdateOverlay() {
    if (!g_hOverlayWnd) return;

    using namespace Gdiplus;

    // Determine display text
    wchar_t overlayText[280] = {};
    if (g_currentDesktopName[0] != L'\0') {
        _snwprintf_s(overlayText, _TRUNCATE, L"  %s  ", g_currentDesktopName);
    } else {
        _snwprintf_s(overlayText, _TRUNCATE, L"  Desktop %d  ", g_currentDesktopNumber);
    }

    // Measure text to auto-size
    FontFamily fontFamily(L"Segoe UI");
    Font font(&fontFamily, 18.0f, FontStyleBold, UnitPixel);
    StringFormat fmt;
    fmt.SetAlignment(StringAlignmentCenter);
    fmt.SetLineAlignment(StringAlignmentCenter);
    fmt.SetFormatFlags(StringFormatFlagsNoWrap);

    // Temporary bitmap just for measuring
    Bitmap tmpBmp(1, 1, PixelFormat32bppARGB);
    Graphics tmpG(&tmpBmp);
    RectF bounds;
    tmpG.MeasureString(overlayText, -1, &font, PointF(0, 0), &fmt, &bounds);

    int bmpW = (int)(bounds.Width + 0.5f);
    int bmpH = (int)(bounds.Height + 12.0f); // vertical padding
    if (bmpW < 40) bmpW = 40;
    if (bmpH < 24) bmpH = 24;

    // Create 32-bit ARGB bitmap
    Bitmap bitmap(bmpW, bmpH, PixelFormat32bppARGB);
    Graphics g(&bitmap);
    g.SetSmoothingMode(SmoothingModeAntiAlias);
    g.SetTextRenderingHint(TextRenderingHintAntiAliasGridFit);
    g.Clear(Color(0, 0, 0, 0));

    // Draw rounded-rect background
    int radius = 8;
    GraphicsPath path;
    path.AddArc(0, 0, radius * 2, radius * 2, 180, 90);
    path.AddArc(bmpW - radius * 2, 0, radius * 2, radius * 2, 270, 90);
    path.AddArc(bmpW - radius * 2, bmpH - radius * 2, radius * 2, radius * 2, 0, 90);
    path.AddArc(0, bmpH - radius * 2, radius * 2, radius * 2, 90, 90);
    path.CloseFigure();

    SolidBrush bgBrush(Color(200, 30, 30, 30));
    g.FillPath(&bgBrush, &path);

    // Draw white text centered
    RectF layoutRect(0, 0, (REAL)bmpW, (REAL)bmpH);
    SolidBrush textBrush(Color(255, 255, 255, 255));
    g.DrawString(overlayText, -1, &font, layoutRect, &fmt, &textBrush);

    // Position: keep user-dragged position, or default to bottom-right
    int posX, posY;
    if (g_bOverlayMoved) {
        RECT rc;
        GetWindowRect(g_hOverlayWnd, &rc);
        posX = rc.left;
        posY = rc.top;
    } else {
        RECT workArea = {};
        SystemParametersInfoW(SPI_GETWORKAREA, 0, &workArea, 0);
        int margin = 12;
        posX = workArea.right - bmpW - margin;
        posY = workArea.bottom - bmpH - margin;
    }

    // Use UpdateLayeredWindow for per-pixel alpha
    HDC hdcScreen = GetDC(nullptr);
    HDC hdcMem = CreateCompatibleDC(hdcScreen);

    HBITMAP hBitmap = nullptr;
    bitmap.GetHBITMAP(Color(0, 0, 0, 0), &hBitmap);
    HGDIOBJ hOld = SelectObject(hdcMem, hBitmap);

    POINT ptPos = { posX, posY };
    SIZE sizeWnd = { bmpW, bmpH };
    POINT ptSrc = { 0, 0 };
    BLENDFUNCTION blend = {};
    blend.BlendOp = AC_SRC_OVER;
    blend.SourceConstantAlpha = 255;
    blend.AlphaFormat = AC_SRC_ALPHA;

    UpdateLayeredWindow(g_hOverlayWnd, hdcScreen, &ptPos, &sizeWnd,
                        hdcMem, &ptSrc, 0, &blend, ULW_ALPHA);

    SelectObject(hdcMem, hOld);
    DeleteObject(hBitmap);
    DeleteDC(hdcMem);
    ReleaseDC(nullptr, hdcScreen);

    ShowWindow(g_hOverlayWnd, SW_SHOWNOACTIVATE);
}

static LRESULT CALLBACK OverlayWndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    switch (msg) {
    case WM_NCHITTEST:
        return HTCAPTION; // allow dragging
    case WM_EXITSIZEMOVE:
        g_bOverlayMoved = true; // user dragged, preserve position
        return 0;
    case WM_DISPLAYCHANGE:
        g_bOverlayMoved = false; // reset on display change
        UpdateOverlay();
        return 0;
    default:
        return DefWindowProcW(hWnd, msg, wParam, lParam);
    }
}

// ============================================================================
// Refresh Logic
// ============================================================================

static void RefreshDesktopInfo() {
    wchar_t name[256] = {};
    int number = 0;

    if (GetCurrentDesktopInfo(name, 256, &number)) {
        if (wcscmp(name, g_currentDesktopName) != 0 || number != g_currentDesktopNumber) {
            Log("Desktop changed: %d '%ls' -> %d '%ls'", g_currentDesktopNumber, g_currentDesktopName, number, name);
            wcscpy_s(g_currentDesktopName, name);
            g_currentDesktopNumber = number;
            UpdateTrayIcon();
            UpdateOverlay();
        }
    } else {
        // COM interfaces may have gone stale (e.g. Explorer restart).
        // Attempt to re-initialize and retry once.
        if (ReinitializeCOM()) {
            if (GetCurrentDesktopInfo(name, 256, &number)) {
                if (wcscmp(name, g_currentDesktopName) != 0 || number != g_currentDesktopNumber) {
                    Log("Desktop changed (after reinit): %d '%ls' -> %d '%ls'",
                        g_currentDesktopNumber, g_currentDesktopName, number, name);
                    wcscpy_s(g_currentDesktopName, name);
                    g_currentDesktopNumber = number;
                    UpdateTrayIcon();
                    UpdateOverlay();
                }
            }
        }
    }
}

// ============================================================================
// Explorer Crash Recovery
// ============================================================================

static void RecoverTrayIcon() {
    // Re-add the icon after Explorer restart
    AddTrayIcon(g_hWnd);
    RefreshDesktopInfo();
}

// ============================================================================
// Context Menu
// ============================================================================

static void ShowContextMenu(HWND hWnd) {
    HMENU hMenu = CreatePopupMenu();
    if (!hMenu) return;

    AppendMenuW(hMenu, MF_STRING, IDM_EXIT, L"Exit");

    POINT pt;
    GetCursorPos(&pt);

    // Required for proper menu dismissal
    SetForegroundWindow(hWnd);
    TrackPopupMenu(hMenu, TPM_RIGHTBUTTON, pt.x, pt.y, 0, hWnd, nullptr);
    PostMessageW(hWnd, WM_NULL, 0, 0);

    DestroyMenu(hMenu);
}

// ============================================================================
// Window Procedure
// ============================================================================

static LRESULT CALLBACK WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam) {
    if (msg == g_msgTaskbarCreated && g_msgTaskbarCreated != 0) {
        RecoverTrayIcon();
        return 0;
    }

    switch (msg) {
    case WM_CREATE:
        return 0;

    case WM_DESKTOP_CHANGED:
        Log("WM_DESKTOP_CHANGED received");
        RefreshDesktopInfo();
        return 0;

    case WM_TIMER:
        if (wParam == TIMER_POLL) {
            RefreshDesktopInfo();
            // Re-assert overlay topmost/visible in case Task View or other
            // immersive UI knocked it behind other windows
            if (g_hOverlayWnd) {
                SetWindowPos(g_hOverlayWnd, HWND_TOPMOST, 0, 0, 0, 0,
                             SWP_NOMOVE | SWP_NOSIZE | SWP_NOACTIVATE | SWP_SHOWWINDOW);
            }
        }
        return 0;

    case WM_TRAYICON:
        switch (LOWORD(lParam)) {
        case WM_RBUTTONUP:
        case WM_CONTEXTMENU:
            ShowContextMenu(hWnd);
            break;
        case WM_LBUTTONDBLCLK:
            // Could open settings in the future
            break;
        }
        return 0;

    case WM_COMMAND:
        switch (LOWORD(wParam)) {
        case IDM_EXIT:
            DestroyWindow(hWnd);
            break;
        }
        return 0;

    case WM_DESTROY:
        if (g_bUsingPolling) {
            KillTimer(hWnd, TIMER_POLL);
        }
        if (g_hOverlayWnd) {
            DestroyWindow(g_hOverlayWnd);
            g_hOverlayWnd = nullptr;
        }
        RemoveTrayIcon();
        CleanupCOM();
        PostQuitMessage(0);
        return 0;

    default:
        return DefWindowProcW(hWnd, msg, wParam, lParam);
    }
}

// ============================================================================
// Entry Point
// ============================================================================

int WINAPI wWinMain(HINSTANCE hInstance, HINSTANCE, LPWSTR, int) {
    LogInit();
    Log("=== DesktopNameDisplay starting ===");

    // Single instance check
    g_hMutex = CreateMutexW(nullptr, TRUE, MUTEX_NAME);
    if (GetLastError() == ERROR_ALREADY_EXISTS) {
        Log("Another instance already running, exiting");
        if (g_hMutex) CloseHandle(g_hMutex);
        return 0;
    }

    // Initialize COM
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(hr)) {
        MessageBoxW(nullptr, L"Failed to initialize COM.", APP_NAME, MB_ICONERROR);
        return 1;
    }

    // Initialize GDI+
    Gdiplus::GdiplusStartupInput gdiplusStartupInput;
    Gdiplus::GdiplusStartup(&g_gdiplusToken, &gdiplusStartupInput, nullptr);

    // Load HSTRING functions
    if (!LoadHStringFunctions()) {
        MessageBoxW(nullptr, L"Failed to load HSTRING functions from combase.dll.", APP_NAME, MB_ICONERROR);
        CoUninitialize();
        return 1;
    }

    // Initialize virtual desktop COM interfaces
    if (!InitializeCOMInterfaces()) {
        MessageBoxW(nullptr,
            L"Failed to access virtual desktop interfaces.\n\n"
            L"This application requires Windows 11 (22H2 or later).\n"
            L"The undocumented COM interfaces may have changed.",
            APP_NAME, MB_ICONERROR);
        CoUninitialize();
        return 1;
    }

    // Register for TaskbarCreated message (Explorer crash recovery)
    g_msgTaskbarCreated = RegisterWindowMessageW(L"TaskbarCreated");

    // Register window class
    WNDCLASSEXW wc = {};
    wc.cbSize = sizeof(WNDCLASSEXW);
    wc.lpfnWndProc = WndProc;
    wc.hInstance = hInstance;
    wc.lpszClassName = WND_CLASS;
    if (!RegisterClassExW(&wc)) {
        CleanupCOM();
        CoUninitialize();
        return 1;
    }

    // Register overlay window class
    WNDCLASSEXW owc = {};
    owc.cbSize = sizeof(WNDCLASSEXW);
    owc.lpfnWndProc = OverlayWndProc;
    owc.hInstance = hInstance;
    owc.lpszClassName = OVERLAY_WND_CLASS;
    owc.hCursor = LoadCursor(nullptr, IDC_ARROW);
    RegisterClassExW(&owc);

    // Create hidden message-only window
    g_hWnd = CreateWindowExW(
        0, WND_CLASS, APP_NAME, 0,
        0, 0, 0, 0,
        HWND_MESSAGE, nullptr, hInstance, nullptr
    );
    if (!g_hWnd) {
        CleanupCOM();
        CoUninitialize();
        return 1;
    }

    // Get initial desktop info
    g_currentDesktopNumber = 1;
    GetCurrentDesktopInfo(g_currentDesktopName, 256, &g_currentDesktopNumber);

    // Create initial icon
    wchar_t initText[8] = {};
    if (g_currentDesktopName[0] != L'\0') {
        int copyLen = 3;
        int nameLen = (int)wcslen(g_currentDesktopName);
        if (nameLen <= 3) copyLen = nameLen;
        wcsncpy_s(initText, g_currentDesktopName, copyLen);
    } else {
        _snwprintf_s(initText, _TRUNCATE, L"%d", g_currentDesktopNumber);
    }
    g_hCurrentIcon = CreateTextIcon(initText);

    // Add tray icon
    AddTrayIcon(g_hWnd);
    UpdateTrayIcon();

    // Create overlay window
    g_hOverlayWnd = CreateWindowExW(
        WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE,
        OVERLAY_WND_CLASS, L"DesktopOverlay", WS_POPUP,
        0, 0, 1, 1,
        nullptr, nullptr, hInstance, nullptr
    );
    if (g_hOverlayWnd) {
        UpdateOverlay();
    } else {
        Log("Failed to create overlay window: %u", GetLastError());
    }

    // Register notification sink
    RegisterNotificationSink();

    // Always use polling - notification sink vtable may not match this Windows build
    Log("Using polling mode (every %dms)", POLL_INTERVAL_MS);
    SetTimer(g_hWnd, TIMER_POLL, POLL_INTERVAL_MS, nullptr);

    Log("Startup complete. Desktop=%d Name='%ls'", g_currentDesktopNumber, g_currentDesktopName);

    // Message loop
    MSG msg;
    while (GetMessageW(&msg, nullptr, 0, 0)) {
        TranslateMessage(&msg);
        DispatchMessageW(&msg);
    }

    // Cleanup
    if (g_gdiplusToken) Gdiplus::GdiplusShutdown(g_gdiplusToken);
    if (g_hMutex) {
        ReleaseMutex(g_hMutex);
        CloseHandle(g_hMutex);
    }
    CoUninitialize();

    return (int)msg.wParam;
}
