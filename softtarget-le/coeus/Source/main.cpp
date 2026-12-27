// main.cpp — Coeus / LegendaryMovement (Skyrim LE 1.9.32)
// Variant: Build 34 PERF2 + Build 33 camera ownership + native TK Dodge + external Lock On bridge
// Patched base: 5 marzo + camera gate + TogglePOV zoom gate + POV recovery
// Goal:
//   - Keep the March 5 fresh-TPS protection
//   - Keep real camera-state checks from March 11
//   - Keep TogglePOV hold-to-zoom gate
//   - DO NOT disable the ThirdPersonState manager hook while the POV gate is active
//   - Reacquire/restore free-rotation after POV hold so zoom does not leave decouple broken

#define _CRT_SECURE_NO_WARNINGS

#include <Windows.h>
#ifndef WM_MOUSEHWHEEL
#define WM_MOUSEHWHEEL 0x020E
#endif
extern "C" bool __cdecl DU_TargetOwnsRotation();
extern "C" bool __cdecl DU_CoeusAllowed();
#include <Psapi.h>
#include <cstdint>
#include <cstdarg>
#include <cmath>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <float.h>
#include <ctype.h>
#include <d3d9.h>

#include "third_party/imgui/imgui.h"
#include "third_party/imgui/backends/imgui_impl_win32.h"
#include "third_party/imgui/backends/imgui_impl_dx9.h"
#include "third_party/detours/detours.h"

// Dear ImGui intentionally does not expose this prototype from imgui_impl_win32.h
// unless the host application forward-declares it after including <Windows.h>.
extern IMGUI_IMPL_API LRESULT ImGui_ImplWin32_WndProcHandler(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam);

#pragma comment(lib, "Psapi.lib")
#pragma comment(lib, "d3d9.lib")
#pragma comment(lib, "imm32.lib")

#include "common/ITypes.h"
#include "skse/skse_version.h"
#include "skse/PluginAPI.h"
#include "skse/GameAPI.h"
#include "TheiaBridge.h"
#include "KhaosThemeAPI.h"


// ============================================================================
// KHA-OS native contact ABI v1
// ---------------------------------------------------------------------------
// Coeus keeps its own ImGui window. KHA-OS only acts as a remote-control hub:
// it discovers this DLL through KHAOS_Query(), disables the standalone hotkey
// with KHAOS_SetHosted(true), and opens/closes the existing Coeus window by
// calling KHAOS_ToggleMenu().
// ============================================================================
#ifndef KHAOS_API_VERSION
#define KHAOS_API_VERSION 1u
#endif

struct KHAOS_PluginInfo
{
    unsigned int apiVersion;
    unsigned int structSize;
    unsigned int flags;
    const char* pluginId;
    const char* displayName;
    const char* category;
    const char* dllName;
    const char* originalHotkey;
    const char* description;
};

#define KHAOS_ABI extern "C" __declspec(dllexport)

// ---- minimal SKSE global we provide via SKSEGlobals.cpp ----
class PlayerCharacter;
extern PlayerCharacter** g_thePlayer;

// ============================================================================
// Minimal input declarations (avoid legacy GameInput/GameTypes include issues)
// ============================================================================

enum
{
    kDeviceType_Keyboard = 0,
    kDeviceType_Mouse,
    kDeviceType_Gamepad
};

enum EventResult
{
    kEvent_Continue = 0,
    kEvent_Abort
};

struct BSFixedString
{
    const char* data;
};

struct NiPoint2
{
    float x;
    float y;
};

struct NiPoint3
{
    float x;
    float y;
    float z;
};

class InputEventDispatcher;
class TESObjectREFR;
class Actor;
class TESObjectCELL;

struct LockOnCrosshairRefHandleHolder
{
    UInt32 unk00;
    UInt32 crosshairRefHandle;
};

template <typename T>
class BSTEventSink
{
public:
    virtual ~BSTEventSink() {}
    virtual EventResult ReceiveEvent(T* evn, InputEventDispatcher* dispatcher) = 0;
};

class BSInputDevice
{
public:
    virtual UInt32 Unk_01(void);
    virtual void   Unk_02(float unk1);
    virtual void   Unk_03(void);
    virtual bool   IsEnabled(void);
    virtual        ~BSInputDevice();
    virtual void   Unk_06(void);
};

class InputEvent
{
public:
    enum
    {
        kEventType_Button = 0,
        kEventType_MouseMove,
        kEventType_Char,
        kEventType_Thumbstick,
        kEventType_DeviceConnect,
        kEventType_Kinect
    };

    virtual                 ~InputEvent();
    virtual bool            IsIDEvent();
    virtual BSFixedString* GetControlID();

    UInt32      deviceType; // 04
    UInt32      eventType;  // 08
    InputEvent* next;       // 0C
};

class IDEvent
{
public:
    BSFixedString controlID; // 00
};

class ButtonEvent : public IDEvent, public InputEvent
{
public:
    virtual                 ~ButtonEvent();
    virtual bool            IsIDEvent();
    virtual BSFixedString* GetControlID();

    UInt32  keyMask; // 14
    UInt32  flags;   // 18
    float   timer;   // 1C
};

class ThumbstickEvent : public IDEvent, public InputEvent
{
public:
    virtual                 ~ThumbstickEvent();
    virtual bool            IsIDEvent();
    virtual BSFixedString* GetControlID();

    UInt32  keyMask; // 14
    float   x;       // 18
    float   y;       // 1C
};

class InputEventDispatcher
{
public:
    UInt8          pad030[0x30];
    BSInputDevice* keyboard; // 30
    BSInputDevice* mouse;    // 34
    BSInputDevice* gamepad;  // 38

    MEMBER_FN_PREFIX(InputEventDispatcher);
    DEFINE_MEMBER_FN(AddEventSink_Internal, void, 0x006E3E30, BSTEventSink<InputEvent*>* sink);

    void AddEventSink(BSTEventSink<InputEvent*>* sink)
    {
        CALL_MEMBER_FN(this, AddEventSink_Internal)(sink);
    }
};

static InputEventDispatcher** g_inputEventDispatcher = (InputEventDispatcher**)0x01B2E724;

class InputStringHolder
{
public:
    void* unk00;                    // 000
    BSFixedString forward;          // 004
    BSFixedString back;             // 008
    BSFixedString strafeLeft;       // 00C
    BSFixedString strafeRight;      // 010
    BSFixedString move;             // 014
    BSFixedString look;             // 018
    BSFixedString activate;         // 01C
    BSFixedString leftAttack;       // 020
    BSFixedString rightAttack;      // 024
    BSFixedString dualAttack;       // 028
    BSFixedString forceRelease;     // 02C
    BSFixedString pause;            // 030
    BSFixedString readyWeapon;      // 034
    BSFixedString togglePOV;        // 038
    BSFixedString jump;             // 03C
    BSFixedString journal;          // 040
    BSFixedString sprint;           // 044
    BSFixedString sneak;            // 048

    static InputStringHolder* GetSingleton(void)
    {
        return *((InputStringHolder**)0x01B2E388);
    }
};

// ---------------------------- Logger ----------------------------
static const char* kLogPath = "Data\\SKSE\\Plugins\\Coeus.log";
static HANDLE gLogFile = INVALID_HANDLE_VALUE;
static bool gLoggingEnabled = false; // master switch: if false, Coeus creates/writes no log file at all.

static void Log(const char* fmt, ...)
{
    if (!gLoggingEnabled || gLogFile == INVALID_HANDLE_VALUE) return;

    char buf[1536];
    va_list ap;
    va_start(ap, fmt);
    int n = vsnprintf(buf, sizeof(buf), fmt, ap);
    va_end(ap);
    if (n <= 0) return;

    DWORD written = 0;
    WriteFile(gLogFile, buf, (DWORD)n, &written, nullptr);
    WriteFile(gLogFile, "\r\n", 2, &written, nullptr);
}

static void OpenLog()
{
    if (!gLoggingEnabled) return;
    CreateDirectoryA("Data\\SKSE\\Plugins", nullptr);
    gLogFile = CreateFileA(
        kLogPath,
        GENERIC_WRITE,
        FILE_SHARE_READ,
        nullptr,
        OPEN_ALWAYS,
        FILE_ATTRIBUTE_NORMAL,
        nullptr);

    if (gLogFile != INVALID_HANDLE_VALUE)
        SetFilePointer(gLogFile, 0, nullptr, FILE_END);
}

// ---------------------------- Utils ----------------------------
static bool GetExeBase(uintptr_t& outBase)
{
    // PERF1: TESV.exe never relocates after process startup. Cache the module base
    // instead of calling GetModuleHandleA(nullptr) from hot-path helper lookups.
    static uintptr_t sExeBase = 0;
    if (!sExeBase)
        sExeBase = (uintptr_t)GetModuleHandleA(nullptr);
    outBase = sExeBase;
    return outBase != 0;
}

static bool IsReadablePtr(const void* p, size_t sz)
{
    if (!p || sz == 0) return false;

    MEMORY_BASIC_INFORMATION mbi{};
    if (!VirtualQuery(p, &mbi, sizeof(mbi))) return false;
    if (mbi.State != MEM_COMMIT) return false;
    if (mbi.Protect & (PAGE_NOACCESS | PAGE_GUARD)) return false;

    uintptr_t start = (uintptr_t)p;
    uintptr_t end = start + sz;
    uintptr_t rEnd = (uintptr_t)mbi.BaseAddress + mbi.RegionSize;
    return end <= rEnd;
}

static bool PatchVFunc(void** vtbl, int index, void* hook, void** origOut)
{
    DWORD oldProt = 0;
    void** slot = &vtbl[index];
    if (!IsReadablePtr(slot, sizeof(void*))) return false;
    // Do not replace another plugin's vtable entry.
    HMODULE owner = nullptr, self = nullptr;
    GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        (LPCSTR)&PatchVFunc, &self);
    if (!GetModuleHandleExA(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
        (LPCSTR)*slot, &owner) || (owner != GetModuleHandleA(nullptr) && owner != self)) return false;

    if (!VirtualProtect(slot, sizeof(void*), PAGE_EXECUTE_READWRITE, &oldProt)) return false;

    if (origOut) *origOut = *slot;
    *slot = hook;

    VirtualProtect(slot, sizeof(void*), oldProt, &oldProt);
    return true;
}

static inline bool IsFinite(float x) { return _finite(x) != 0; }

static inline float WrapPi(float a)
{
    while (a > 3.14159265358979323846f) a -= 6.28318530717958647692f;
    while (a < -3.14159265358979323846f) a += 6.28318530717958647692f;
    return a;
}

static inline float WrapTwoPi(float a)
{
    while (a >= 6.28318530717958647692f) a -= 6.28318530717958647692f;
    while (a < 0.0f) a += 6.28318530717958647692f;
    return a;
}

static inline void Rotate2D(float& x, float& y, float ang)
{
    float c = cosf(ang);
    float s = sinf(ang);
    float nx = x * c - y * s;
    float ny = x * s + y * c;
    x = nx;
    y = ny;
}

// ---------------------------- External Lock On bridge ----------------------------
// Coeus does NOT own lock-on anymore.
// The external Lock On DLL keeps its own target/aim logic and exports state.
// Coeus only asks: "is Lock On active?" If yes, LM/camera ownership backs off.
typedef bool(__cdecl* FnExternalLockOnIsActive)();
typedef UInt32(__cdecl* FnExternalLockOnGetTargetHandle)();
typedef bool(__cdecl* FnExternalLockOnToggleFromPOV)();

static HMODULE gExternalLockOnModule = nullptr;
static FnExternalLockOnIsActive gExternalLockOn_IsActive = nullptr;
static FnExternalLockOnGetTargetHandle gExternalLockOn_GetTargetHandle = nullptr;
static FnExternalLockOnToggleFromPOV gExternalLockOn_ToggleFromPOV = nullptr;
static bool gExternalLockOnDetectedLogged = false;
static bool gExternalLockOnMissingLogged = false;
static DWORD gExternalLockOnNextProbeMs = 0;

// Explicit SLO/Lock-On compatibility gate.
// When external Lock On is active, Coeus must not own LM yaw/movement.
// This lets the external lock-on own target/facing while TK Dodge keeps its vanilla path.
static bool     gExternalLockOnCompatEnabled = true;
static bool     gExternalLockOnDisableLMWhenActive = true;
static bool     gExternalLockOnDisableTKDodgeCompatWhenActive = false;
static bool     gExternalLockOnClearTKDodgeAssistOnActive = true;
static bool     gExternalLockOnVerbose = false;
static uint32_t gExternalLockOnReleaseBlockMs = 120;
static uint32_t gExternalLockOnReleaseBlockUntilMs = 0;
static bool     gExternalLockOnHadSample = false;
static bool     gExternalLockOnLastActive = false;
static bool     gExternalLockOnPushedActive = false;
static UInt32   gExternalLockOnPushedTargetHandle = 0;
static DWORD    gExternalLockOnPushUntilMs = 0;
static const DWORD kExternalLockOnPushTtlMs = 500;

// Theia consumes Coeus' authoritative gameplay state. Coeus owns aim and
// LockOn.dll state detection; Theia only selects the matching camera profile.
static HMODULE gTheiaModule = nullptr;
static THEIA_BridgeHandshakeFn gTheiaHandshake = nullptr;
static THEIA_PushStateFn gTheiaPushState = nullptr;
static DWORD gTheiaNextProbeMs = 0;
static bool gTheiaBridgeEnabled = false;
static bool gTheiaBridgeConnected = false;
static bool gTheiaLastStateValid = false;
static TheiaExternalCameraState gTheiaLastState{};
// PERF1: coalesce the TPS/render/LockOn bridge callers. Theia only consumes
// gameplay state changes, so sampling at <=16 ms is enough even at high FPS.
static DWORD gTheiaNextStateSampleMs = 0;
static bool gTheiaStateDirty = true;
static const DWORD kTheiaStateSampleIntervalMs = 16;
static void UpdateTheiaBridge(bool forceProbe = false);

static inline bool IsExternalLockOnPushedActive()
{
    return gExternalLockOnPushedActive && GetTickCount() < gExternalLockOnPushUntilMs;
}


static bool TryBindExternalLockOn(bool forceLog)
{
    if (gExternalLockOn_IsActive)
        return true;

    const DWORD now = GetTickCount();
    if (!forceLog && now < gExternalLockOnNextProbeMs)
        return false;

    gExternalLockOnNextProbeMs = now + 2000;

    HMODULE mod = GetModuleHandleA("LockOn.dll");
    if (!mod)
        mod = GetModuleHandleA("SimpleLockOn.dll"); // legacy fallback only

    if (!mod)
    {
        if (forceLog || !gExternalLockOnMissingLogged)
        {
            Log("LOCKON BRIDGE: external Lock On not detected yet (expected LockOn.dll)");
            gExternalLockOnMissingLogged = true;
        }
        return false;
    }

    gExternalLockOnModule = mod;

    gExternalLockOn_IsActive =
        (FnExternalLockOnIsActive)GetProcAddress(mod, "Coeus_IsLockOnActive");
    if (!gExternalLockOn_IsActive)
        gExternalLockOn_IsActive =
            (FnExternalLockOnIsActive)GetProcAddress(mod, "LockOn_IsActive");
    if (!gExternalLockOn_IsActive)
        gExternalLockOn_IsActive =
            (FnExternalLockOnIsActive)GetProcAddress(mod, "Coeus_IsSimpleLockOnActive");
    if (!gExternalLockOn_IsActive)
        gExternalLockOn_IsActive =
            (FnExternalLockOnIsActive)GetProcAddress(mod, "SLO_IsLockOnActive");

    gExternalLockOn_GetTargetHandle =
        (FnExternalLockOnGetTargetHandle)GetProcAddress(mod, "Coeus_GetLockOnTargetHandle");
    if (!gExternalLockOn_GetTargetHandle)
        gExternalLockOn_GetTargetHandle =
            (FnExternalLockOnGetTargetHandle)GetProcAddress(mod, "LockOn_GetTargetRefHandle");
    if (!gExternalLockOn_GetTargetHandle)
        gExternalLockOn_GetTargetHandle =
            (FnExternalLockOnGetTargetHandle)GetProcAddress(mod, "Coeus_GetSimpleLockOnTargetHandle");
    if (!gExternalLockOn_GetTargetHandle)
        gExternalLockOn_GetTargetHandle =
            (FnExternalLockOnGetTargetHandle)GetProcAddress(mod, "SLO_GetTargetRefHandle");

    gExternalLockOn_ToggleFromPOV =
        (FnExternalLockOnToggleFromPOV)GetProcAddress(mod, "LockOn_ToggleFromPOV");

    if (!gExternalLockOn_IsActive)
    {
        if (forceLog || !gExternalLockOnDetectedLogged)
        {
            Log("LOCKON BRIDGE: DLL found, but active-state export is missing");
            gExternalLockOnDetectedLogged = true;
        }
        return false;
    }

    if (forceLog || !gExternalLockOnDetectedLogged)
    {
        Log("LOCKON BRIDGE: external Lock On detected module=%p IsActive=%p GetTarget=%p TogglePOV=%p",
            mod, gExternalLockOn_IsActive, gExternalLockOn_GetTargetHandle, gExternalLockOn_ToggleFromPOV);
        gExternalLockOnDetectedLogged = true;
    }

    return true;
}

static inline bool IsExternalLockOnActive()
{
    if (IsExternalLockOnPushedActive())
        return true;

    if (!TryBindExternalLockOn(false))
        return false;

    return gExternalLockOn_IsActive ? gExternalLockOn_IsActive() : false;
}

static inline UInt32 GetExternalLockOnTargetHandle()
{
    if (IsExternalLockOnPushedActive())
        return gExternalLockOnPushedTargetHandle;

    if (!TryBindExternalLockOn(false))
        return 0;

    return gExternalLockOn_GetTargetHandle ? gExternalLockOn_GetTargetHandle() : 0;
}


// ---------------------------- LockOn.ini / runtime config bridge ----------------------------
// Coeus remains the UI owner. LockOn remains the lock-on owner.
// This panel edits Data\SKSE\Plugins\LockOn.ini and, when the patched LockOn DLL
// exports the config API, pushes the same values live into LockOn.dll.
static const char* kLockOnIniPath = "Data\\SKSE\\Plugins\\LockOn.ini";

typedef void  (__cdecl* FnSLOVoid)();
typedef UInt32(__cdecl* FnSLOGetUInt)();
typedef void  (__cdecl* FnSLOSetUInt)(UInt32);
typedef bool  (__cdecl* FnSLOGetBool)();
typedef void  (__cdecl* FnSLOSetBool)(bool);

static FnSLOGetUInt gSLO_GetApiVersion = nullptr;
static FnSLOVoid    gSLO_ReloadINI = nullptr;
static FnSLOGetUInt gSLO_GetLockOnKeyCode = nullptr;
static FnSLOSetUInt gSLO_SetLockOnKeyCode = nullptr;
static FnSLOGetUInt gSLO_GetSwitchTargetKeyCode = nullptr;
static FnSLOSetUInt gSLO_SetSwitchTargetKeyCode = nullptr;
static FnSLOGetUInt gSLO_GetCameraSpeed = nullptr;
static FnSLOSetUInt gSLO_SetCameraSpeed = nullptr;
static FnSLOGetUInt gSLO_GetMaxDistance = nullptr;
static FnSLOSetUInt gSLO_SetMaxDistance = nullptr;
static FnSLOGetBool gSLO_GetOnlyHostile = nullptr;
static FnSLOSetBool gSLO_SetOnlyHostile = nullptr;
static FnSLOGetBool gSLO_GetIgnoreEssentialActor = nullptr;
static FnSLOSetBool gSLO_SetIgnoreEssentialActor = nullptr;

static bool gSLOConfigApiBound = false;
static bool gSLOConfigApiMissingLogged = false;
static bool gSLOConfigLoaded = false;
static bool gSLOConfigDirty = false;

static UInt32 gSLOIni_LockOnKeyCode = 46;
static UInt32 gSLOIni_SwitchTargetKeyCode = 47;
static UInt32 gSLOIni_CameraSpeed = 50;
static UInt32 gSLOIni_MaxDistance = 2048;
static bool   gSLOIni_OnlyHostile = false;
static bool   gSLOIni_IgnoreEssentialActor = false;

// Runtime key-capture for the Lock On panel.
// SLO keycode scheme: keyboard 0-255, mouse 256-265, gamepad 266-281.
enum SLOKeyCaptureTarget
{
    kSLOCapture_None = 0,
    kSLOCapture_LockOn,
    kSLOCapture_SwitchTarget
};

static SLOKeyCaptureTarget gSLOKeyCaptureTarget = kSLOCapture_None;
static DWORD gSLOKeyCaptureArmAtMs = 0;
static UInt32 gSLOLastCapturedKeyCode = 0;
static char gSLOLastCapturedLabel[64] = "none";

// Runtime key-capture for Coeus' TK Dodge assist key.
// This does not edit TK Dodge's own MCM/ESP setting; it only tells Coeus
// which button should open the temporary yaw/AxisX-Y assist window.
enum TKDodgeKeyCaptureTarget
{
    kTKCapture_None = 0,
    kTKCapture_KeyboardOrMouse,
    kTKCapture_Gamepad
};

static TKDodgeKeyCaptureTarget gTKDodgeKeyCaptureTarget = kTKCapture_None;
static DWORD gTKDodgeKeyCaptureArmAtMs = 0;
static UInt32 gTKDodgeLastCapturedKey = 0;
static char gTKDodgeLastCapturedLabel[64] = "none";


static bool ReadIniBoolA(const char* section, const char* key, bool defaultValue, const char* path)
{
    char buf[64] = { 0 };
    GetPrivateProfileStringA(section, key, defaultValue ? "true" : "false", buf, sizeof(buf), path);
    for (char* c = buf; *c; ++c)
        *c = (char)tolower(*c);
    return strcmp(buf, "1") == 0 || strcmp(buf, "true") == 0 || strcmp(buf, "yes") == 0 || strcmp(buf, "on") == 0;
}

static void WriteIniUIntA(const char* section, const char* key, UInt32 value, const char* path)
{
    char buf[32];
    sprintf_s(buf, "%u", value);
    WritePrivateProfileStringA(section, key, buf, path);
}

static bool TryBindSLOConfigAPI(bool forceLog)
{
    if (gSLOConfigApiBound)
        return true;

    // Reuse the already discovered module when possible, but do not require lock-on active.
    HMODULE mod = gExternalLockOnModule;
    if (!mod)
        mod = GetModuleHandleA("LockOn.dll");
    if (!mod)
        mod = GetModuleHandleA("SimpleLockOn.dll");

    if (!mod)
        return false;

    gSLO_GetApiVersion = (FnSLOGetUInt)GetProcAddress(mod, "LockOn_GetApiVersion");
    if (!gSLO_GetApiVersion) gSLO_GetApiVersion = (FnSLOGetUInt)GetProcAddress(mod, "SLO_GetApiVersion");
    gSLO_ReloadINI = (FnSLOVoid)GetProcAddress(mod, "LockOn_ReloadINI");
    if (!gSLO_ReloadINI) gSLO_ReloadINI = (FnSLOVoid)GetProcAddress(mod, "SLO_ReloadINI");
    gSLO_GetLockOnKeyCode = (FnSLOGetUInt)GetProcAddress(mod, "LockOn_GetLockOnKeyCode");
    if (!gSLO_GetLockOnKeyCode) gSLO_GetLockOnKeyCode = (FnSLOGetUInt)GetProcAddress(mod, "SLO_GetLockOnKeyCode");
    gSLO_SetLockOnKeyCode = (FnSLOSetUInt)GetProcAddress(mod, "LockOn_SetLockOnKeyCode");
    if (!gSLO_SetLockOnKeyCode) gSLO_SetLockOnKeyCode = (FnSLOSetUInt)GetProcAddress(mod, "SLO_SetLockOnKeyCode");
    gSLO_GetSwitchTargetKeyCode = (FnSLOGetUInt)GetProcAddress(mod, "LockOn_GetSwitchTargetKeyCode");
    if (!gSLO_GetSwitchTargetKeyCode) gSLO_GetSwitchTargetKeyCode = (FnSLOGetUInt)GetProcAddress(mod, "SLO_GetSwitchTargetKeyCode");
    gSLO_SetSwitchTargetKeyCode = (FnSLOSetUInt)GetProcAddress(mod, "LockOn_SetSwitchTargetKeyCode");
    if (!gSLO_SetSwitchTargetKeyCode) gSLO_SetSwitchTargetKeyCode = (FnSLOSetUInt)GetProcAddress(mod, "SLO_SetSwitchTargetKeyCode");
    gSLO_GetCameraSpeed = (FnSLOGetUInt)GetProcAddress(mod, "LockOn_GetCameraSpeed");
    if (!gSLO_GetCameraSpeed) gSLO_GetCameraSpeed = (FnSLOGetUInt)GetProcAddress(mod, "SLO_GetCameraSpeed");
    gSLO_SetCameraSpeed = (FnSLOSetUInt)GetProcAddress(mod, "LockOn_SetCameraSpeed");
    if (!gSLO_SetCameraSpeed) gSLO_SetCameraSpeed = (FnSLOSetUInt)GetProcAddress(mod, "SLO_SetCameraSpeed");
    gSLO_GetMaxDistance = (FnSLOGetUInt)GetProcAddress(mod, "LockOn_GetMaxDistance");
    if (!gSLO_GetMaxDistance) gSLO_GetMaxDistance = (FnSLOGetUInt)GetProcAddress(mod, "SLO_GetMaxDistance");
    gSLO_SetMaxDistance = (FnSLOSetUInt)GetProcAddress(mod, "LockOn_SetMaxDistance");
    if (!gSLO_SetMaxDistance) gSLO_SetMaxDistance = (FnSLOSetUInt)GetProcAddress(mod, "SLO_SetMaxDistance");
    gSLO_GetOnlyHostile = (FnSLOGetBool)GetProcAddress(mod, "LockOn_GetOnlyHostile");
    if (!gSLO_GetOnlyHostile) gSLO_GetOnlyHostile = (FnSLOGetBool)GetProcAddress(mod, "SLO_GetOnlyHostile");
    gSLO_SetOnlyHostile = (FnSLOSetBool)GetProcAddress(mod, "LockOn_SetOnlyHostile");
    if (!gSLO_SetOnlyHostile) gSLO_SetOnlyHostile = (FnSLOSetBool)GetProcAddress(mod, "SLO_SetOnlyHostile");
    gSLO_GetIgnoreEssentialActor = (FnSLOGetBool)GetProcAddress(mod, "LockOn_GetIgnoreEssentialActor");
    if (!gSLO_GetIgnoreEssentialActor) gSLO_GetIgnoreEssentialActor = (FnSLOGetBool)GetProcAddress(mod, "SLO_GetIgnoreEssentialActor");
    gSLO_SetIgnoreEssentialActor = (FnSLOSetBool)GetProcAddress(mod, "LockOn_SetIgnoreEssentialActor");
    if (!gSLO_SetIgnoreEssentialActor) gSLO_SetIgnoreEssentialActor = (FnSLOSetBool)GetProcAddress(mod, "SLO_SetIgnoreEssentialActor");

    const UInt32 sloApiVersion = gSLO_GetApiVersion ? gSLO_GetApiVersion() : 0u;
    gSLOConfigApiBound =
        sloApiVersion >= 3u &&
        gSLO_GetLockOnKeyCode && gSLO_SetLockOnKeyCode &&
        gSLO_GetSwitchTargetKeyCode && gSLO_SetSwitchTargetKeyCode &&
        gSLO_GetCameraSpeed && gSLO_SetCameraSpeed &&
        gSLO_GetMaxDistance && gSLO_SetMaxDistance &&
        gSLO_GetOnlyHostile && gSLO_SetOnlyHostile &&
        gSLO_GetIgnoreEssentialActor && gSLO_SetIgnoreEssentialActor;

    if (gSLOConfigApiBound)
    {
        Log("LOCKON CONFIG: live config API v%u detected module=%p", sloApiVersion, mod);
        return true;
    }

    if (forceLog || !gSLOConfigApiMissingLogged)
    {
        Log("LOCKON CONFIG: LockOn.dll API v3/config exports missing (detected=%u); disk INI edit only", sloApiVersion);
        gSLOConfigApiMissingLogged = true;
    }
    return false;
}

static void LoadSLOConfigFromDisk()
{
    gSLOIni_LockOnKeyCode = GetPrivateProfileIntA("Main", "LockOnKeyCode", 46, kLockOnIniPath);
    gSLOIni_SwitchTargetKeyCode = GetPrivateProfileIntA("Main", "SwitchTargetKeyCode", 47, kLockOnIniPath);
    gSLOIni_CameraSpeed = GetPrivateProfileIntA("Main", "CameraSpeed", 50, kLockOnIniPath);
    gSLOIni_MaxDistance = GetPrivateProfileIntA("Main", "MaxDistance", 2048, kLockOnIniPath);
    gSLOIni_OnlyHostile = ReadIniBoolA("Main", "OnlyHostile", false, kLockOnIniPath);
    gSLOIni_IgnoreEssentialActor = ReadIniBoolA("Main", "IgnoreEssentialActor", false, kLockOnIniPath);
    gSLOConfigLoaded = true;
    gSLOConfigDirty = false;
    Log("LOCKON CONFIG: loaded disk INI %s", kLockOnIniPath);
}

static void PullSLOConfigFromRuntime()
{
    if (!TryBindSLOConfigAPI(true))
        return;

    gSLOIni_LockOnKeyCode = gSLO_GetLockOnKeyCode();
    gSLOIni_SwitchTargetKeyCode = gSLO_GetSwitchTargetKeyCode();
    gSLOIni_CameraSpeed = gSLO_GetCameraSpeed();
    gSLOIni_MaxDistance = gSLO_GetMaxDistance();
    gSLOIni_OnlyHostile = gSLO_GetOnlyHostile();
    gSLOIni_IgnoreEssentialActor = gSLO_GetIgnoreEssentialActor();
    gSLOConfigLoaded = true;
    gSLOConfigDirty = false;
    Log("LOCKON CONFIG: pulled live settings from LockOn.dll");
}

static void SaveSLOConfigToDisk()
{
    WriteIniUIntA("Main", "LockOnKeyCode", gSLOIni_LockOnKeyCode, kLockOnIniPath);
    WriteIniUIntA("Main", "SwitchTargetKeyCode", gSLOIni_SwitchTargetKeyCode, kLockOnIniPath);
    WriteIniUIntA("Main", "CameraSpeed", gSLOIni_CameraSpeed, kLockOnIniPath);
    WriteIniUIntA("Main", "MaxDistance", gSLOIni_MaxDistance, kLockOnIniPath);
    WritePrivateProfileStringA("Main", "OnlyHostile", gSLOIni_OnlyHostile ? "true" : "false", kLockOnIniPath);
    WritePrivateProfileStringA("Main", "IgnoreEssentialActor", gSLOIni_IgnoreEssentialActor ? "true" : "false", kLockOnIniPath);
    gSLOConfigDirty = false;
    Log("LOCKON CONFIG: saved disk INI %s", kLockOnIniPath);
}

static void PushSLOConfigToRuntime()
{
    if (!TryBindSLOConfigAPI(true))
        return;

    gSLO_SetLockOnKeyCode(gSLOIni_LockOnKeyCode);
    gSLO_SetSwitchTargetKeyCode(gSLOIni_SwitchTargetKeyCode);
    gSLO_SetCameraSpeed(gSLOIni_CameraSpeed);
    gSLO_SetMaxDistance(gSLOIni_MaxDistance);
    gSLO_SetOnlyHostile(gSLOIni_OnlyHostile);
    gSLO_SetIgnoreEssentialActor(gSLOIni_IgnoreEssentialActor);
    Log("LOCKON CONFIG: pushed settings live into LockOn.dll");
}


static UInt32 SLO_GamepadMaskToKeycode(UInt32 keyMask)
{
    switch (keyMask)
    {
    case 0x0001: return 266; // DPad Up
    case 0x0002: return 267; // DPad Down
    case 0x0004: return 268; // DPad Left
    case 0x0008: return 269; // DPad Right
    case 0x0010: return 270; // Start
    case 0x0020: return 271; // Back
    case 0x0040: return 272; // Left Thumb / LS / L3
    case 0x0080: return 273; // Right Thumb / RS / R3
    case 0x0100: return 274; // Left Shoulder / LB
    case 0x0200: return 275; // Right Shoulder / RB
    case 0x1000: return 276; // A
    case 0x2000: return 277; // B
    case 0x4000: return 278; // X
    case 0x8000: return 279; // Y
    case 0x0009: return 280; // LT, Skyrim/SLO trigger pseudo-mask
    case 0x000A: return 281; // RT, Skyrim/SLO trigger pseudo-mask
    default:     return 0xFFFFFFFFu;
    }
}

static const char* SLO_KeyCodeDisplayName(UInt32 keyCode, char* out, size_t outSize)
{
    if (!out || outSize == 0)
        return "";

    switch (keyCode)
    {
    case 266: strcpy_s(out, outSize, "DPad Up"); return out;
    case 267: strcpy_s(out, outSize, "DPad Down"); return out;
    case 268: strcpy_s(out, outSize, "DPad Left"); return out;
    case 269: strcpy_s(out, outSize, "DPad Right"); return out;
    case 270: strcpy_s(out, outSize, "Start"); return out;
    case 271: strcpy_s(out, outSize, "Back/Select"); return out;
    case 272: strcpy_s(out, outSize, "LS / L3"); return out;
    case 273: strcpy_s(out, outSize, "RS / R3"); return out;
    case 274: strcpy_s(out, outSize, "LB"); return out;
    case 275: strcpy_s(out, outSize, "RB"); return out;
    case 276: strcpy_s(out, outSize, "Gamepad A"); return out;
    case 277: strcpy_s(out, outSize, "Gamepad B"); return out;
    case 278: strcpy_s(out, outSize, "Gamepad X"); return out;
    case 279: strcpy_s(out, outSize, "Gamepad Y"); return out;
    case 280: strcpy_s(out, outSize, "LT"); return out;
    case 281: strcpy_s(out, outSize, "RT"); return out;
    default:
        break;
    }

    if (keyCode >= 256 && keyCode <= 265)
        sprintf_s(out, outSize, "Mouse %u", keyCode - 256);
    else if (keyCode == 46)
        strcpy_s(out, outSize, "Keyboard C (46)");
    else if (keyCode == 47)
        strcpy_s(out, outSize, "Keyboard V (47)");
    else if (keyCode == 48)
        strcpy_s(out, outSize, "Keyboard B (48)");
    else if (keyCode == 56)
        strcpy_s(out, outSize, "Left Alt (56)");
    else if (keyCode < 256)
        sprintf_s(out, outSize, "Keyboard scancode %u", keyCode);
    else
        sprintf_s(out, outSize, "Unknown %u", keyCode);

    return out;
}

static UInt32 SLO_ButtonEventToKeyCode(const ButtonEvent* btn)
{
    if (!btn)
        return 0xFFFFFFFFu;

    if (btn->deviceType == kDeviceType_Mouse)
    {
        if (btn->keyMask < 10)
            return 256u + btn->keyMask;
        return 0xFFFFFFFFu;
    }

    if (btn->deviceType == kDeviceType_Gamepad)
        return SLO_GamepadMaskToKeycode(btn->keyMask);

    // Keyboard: SLO stores the DirectInput/Skyrim scancode directly.
    if (btn->keyMask < 256)
        return btn->keyMask;

    return 0xFFFFFFFFu;
}

static void ApplySLOCapturedKey(SLOKeyCaptureTarget target, UInt32 keyCode)
{
    if (keyCode == 0xFFFFFFFFu)
        return;

    if (!gSLOConfigLoaded)
        LoadSLOConfigFromDisk();

    if (target == kSLOCapture_LockOn)
        gSLOIni_LockOnKeyCode = keyCode;
    else if (target == kSLOCapture_SwitchTarget)
        gSLOIni_SwitchTargetKeyCode = keyCode;
    else
        return;

    SLO_KeyCodeDisplayName(keyCode, gSLOLastCapturedLabel, sizeof(gSLOLastCapturedLabel));
    gSLOLastCapturedKeyCode = keyCode;
    gSLOConfigDirty = true;

    // Match MCM behavior: commit to disk and push live immediately when the patched SLO API exists.
    SaveSLOConfigToDisk();
    if (TryBindSLOConfigAPI(false))
    {
        if (target == kSLOCapture_LockOn && gSLO_SetLockOnKeyCode)
            gSLO_SetLockOnKeyCode(keyCode);
        else if (target == kSLOCapture_SwitchTarget && gSLO_SetSwitchTargetKeyCode)
            gSLO_SetSwitchTargetKeyCode(keyCode);

        if (gSLO_ReloadINI)
            gSLO_ReloadINI();
    }
}

static bool SLO_CaptureButtonEventIfArmed(const ButtonEvent* btn)
{
    if (gSLOKeyCaptureTarget == kSLOCapture_None || !btn)
        return false;

    const DWORD now = GetTickCount();
    if (now < gSLOKeyCaptureArmAtMs)
        return true; // swallow early click/noise while arming

    UInt32 keyCode = SLO_ButtonEventToKeyCode(btn);
    if (keyCode == 0xFFFFFFFFu)
        return true;

    ApplySLOCapturedKey(gSLOKeyCaptureTarget, keyCode);
    gSLOKeyCaptureTarget = kSLOCapture_None;
    gSLOKeyCaptureArmAtMs = 0;
    return true;
}



// ---------------------------- INI ----------------------------
static const char* kIniPath = "Data\\SKSE\\Plugins\\Coeus.ini";

static bool     gLMEnabled = true;          // hard master on/off
static bool     gForceDisableLM = false;    // hard manual off from ini
static bool     gAlwaysForward = true;
static bool     gDecoupleCam = true;
static bool     gEnableYaw = true;
static bool     gVerbose = false;

// Build 33: camera ownership compatibility. Coeus yields directional yaw/freeRotation
// to dialogue-camera mods while Dialogue Menu is active, then resumes from the
// camera that is actually visible instead of restoring a stale LM snapshot.
// Enhanced Camera is detected independently; beast-form fake first-person is
// treated as external camera ownership when its corresponding EC INI policy is enabled.
static bool     gCameraCompatEnabled = true;
static bool     gConversationCameraCompatEnabled = true;
static bool     gConversationCameraYieldAnyDialogue = false;
static UInt32   gConversationCameraReleaseMs = 250;
static bool     gEnhancedCameraCompatEnabled = true;
static bool     gEnhancedCameraBeastFormYield = true;
static bool     gCameraCompatVerbose = false;
static bool     gEnhancedCameraPresent = false;
static HMODULE  gEnhancedCameraModule = nullptr;
static const UInt32* gEnhancedCameraEffectiveFirstPerson = nullptr;
static bool     gEnhancedCameraV14StateMapped = false;
static bool     gAlternateConversationCameraPresent = false;
static bool     gFaceToFaceConversationPresent = false;
static DWORD    gCameraCompatNextProbeMs = 0;
static DWORD    gConversationCameraReleaseUntilMs = 0;
static DWORD    gCameraCompatDecisionUntilMs = 0;
static bool     gEnhancedCameraIniWerewolfFirstPerson = true;
static bool     gEnhancedCameraIniVampireLordFirstPerson = true;

static bool     gEnablePOVZoomGate = false; // camera-safety default: POV gate is optional, not part of TK Dodge compat
static bool     gPOVGateGamepadOnly = true;
static uint32_t gPOVHoldThresholdMs = 250;
static uint32_t gPOVRecoverBlockMs = 220;
static bool     gRestoreSavedFreeRotAfterPOV = true;

static uint32_t gMoveVecX = 0x00;
static uint32_t gMoveVecY = 0x04;

// Vtable RVAs (LE 1.9.32)
static uint32_t gMovementVtblRVA = 0x00CD4594;
static uint32_t gThirdPersonVtblRVA = 0x00CE29EC;

// ThirdPersonState vfunc index
static int      gThirdPersonManagerIndex = 13;
static bool     gSkipManagerOriginal = true;
static bool     gZeroFreeRotOnEnable = false;

// ThirdPersonState offsets
static uint32_t gTPS_FreeRotX_Off = 0xAC;
static uint32_t gTPS_FreeRotY_Off = 0xB0;
static uint32_t gTPS_FreeRotEnabled_Off = 0xB4;

// Yaw tuning
static float    gYawMaxDegPerSec = 720.0f;
static float    gYawDeadZone = 0.08f;
static bool     gYawCompensateFreeRot = true;

// Swimming / dive
static bool     gEnableSwimDive = true;
static bool     gSwimUseJumpUp = true;
static bool     gSwimUseSneakDown = true;
static bool     gSwimForceForwardOnVertical = true;
static float    gSwimMovePitchDeg = 45.0f;
static float    gSwimIdlePitchDeg = 89.0f;
static float    gSwimMoveDeadZone = 0.08f;
static float    gSwimPitchInterpSpeed = 12.0f;

// Third-person mode toggles / hotkeys
static bool     gEnableSheathed = true;
static bool     gEnableUnsheathed = true;
static uint32_t gHotkeyToggleLM = 0xFFFFFFFFu;
static uint32_t gHotkeyToggleSheathed = 0xFFFFFFFFu;
static uint32_t gHotkeyToggleUnsheathed = 0xFFFFFFFFu;
static bool     gHotkeysKeyboardOnly = true;

// TK Dodge compatibility layer.
// Corrected path: TKPlugin.dll does not use its Papyrus GetAnalogStickAxisX/Y
// natives to choose dodge direction.  The real 0x0B sampler path loads the
// current input event axis from [esi+0x18]/[esi+0x1C], stores it to its cached
// globals, and then immediately decides Forward/Back/Left/Right from the live
// xmm0/xmm1 values.  Coeus therefore injects the desired movement vector into
// the sampler event itself instead of forcing TK to "forward" and rotating the actor.
static bool     gTKDodgeCompatEnabled = true;
static bool     gTKDodgeOnlyWithModule = true;
static bool     gTKDodgeDisableWhenLockOn = false;
static bool     gTKDodgeRequireThirdPerson = true;
static bool     gTKDodgeSnapYawOnPress = false;
static bool     gTKDodgeKeepYawDuringAssist = false;
static bool     gTKDodgeCompensateFreeRot = false;
static bool     gTKDodgeVerbose = false;
static uint32_t gTKDodgeKeyboardKey = 56;          // DirectInput Left Alt, TK Dodge default keyboard key
static uint32_t gTKDodgeGamepadKey = 274;          // Dedicated gamepad dodge key when Sprint-key mode is OFF.
static bool     gTKDodgeUseSprintControlForGamepad = false; // TK Dodge RE EnableSprintKeyDodge equivalent (OFF by default).
static float    gTKDodgeSprintPressDurationSec = 0.300f;    // TK Dodge RE SprintingPressDuration; identical sheathed/unsheathed.
static bool     gTKDodgeSprintStoppingSprint = false;       // RE-style guard when Sprint is pressed while already sprinting.
static bool     gTKDodgeForwardSpoofEnabled = false;       // legacy fallback only; off by default
static bool     gTKDodgeForceForwardMoveDuringAssist = false;

// F5 native TK Dodge runtime (LE).
// TK Dodge remains installed for its FNIS behavior/animations, but TKDodge.esp
// must be disabled. Coeus owns input, state checks, direction, stamina and graph events.
// The old TKPlugin sampler patch remains below only as an opt-in diagnostic fallback.
static bool     gTKDodgeNativeRuntime = true;
static bool     gTKDodgeBlockWhenEspActive = true;
static bool     gTKDodgeNativeSnapToMovement = true;
// Directional dodge follows Coeus' live LM ownership. If the current state really
// has LM ownership, Coeus rotates into the requested direction and uses forward
// root motion. Otherwise native TK Dodge keeps vanilla F/L/B/R graph directions.
static bool     gTKDodgeDirectionalFollow = true;
static bool     gTKDodgeDirectionalIgnoreWeaponState = true;
static bool     gTKDodgeEnableStaminaCost = true;
static float    gTKDodgeStaminaCost = 10.0f;
// TK Dodge RE semantic port: iStep=0 selects roll, iStep=2 selects step.
// The original TK Dodge LE 3.11 1hm/magic behaviors contain iStep/iStepSelector,
// so this is driven natively without TKDodge.esp/Papyrus.
static bool     gTKDodgeStepDodge = false;
static bool     gTKDodgeEnableSneakDodge = false;
static bool     gTKDodgeEnableAttackCancel = true;

// Build 35 removes the failed Build31 transient PlayIdle workaround entirely.
// Native runtime now uses the same animation-graph event route for every weapon state;
// actual sheathed support must come from the behavior transition, as in TK Dodge RE.
static bool     gTKDodgeAllowNoMove = true;
static uint32_t gTKDodgeNativeCooldownUntilMs = 0;

// Build 37: TK Dodge LE 3.11 does not define RE's bIsDodging graph variable.
// Coeus therefore owns the input/cooldown gate and commits stamina only after
// SendAnimationEvent reports that the current graph accepted the named dodge event.
// The coetk Nemesis bridge adds those named events to sheathed mt_behavior; tkuc
// continues to own the drawn 1hm path. This keeps both paths on one runtime policy.

static bool     gTKDodgeInstallDetected = false;
static bool     gTKDodgeEspActive = false;
static bool     gTKDodgeNativeReady = false;
static uint32_t gTKDodgeDetectNextProbeMs = 0;
static bool     gTKDodgeDetectHadSample = false;
static char     gTKDodgeLastNativeEvent[32] = "none";

// TK Dodge LE real compat path.  PatchTKPluginSampler installs a tiny hook at
// TKPlugin.dll RVA 0x146B, inside the 0x0B axis sampler, and writes the current
// Coeus digital/analog movement vector into the event before TK chooses direction.
// The old direction/native-axis patches are preserved as disabled fallbacks only.
static bool     gTKDodgePatchTKPluginSampler = true;
static bool     gTKDodgePatchTKPluginDirection = false;
static bool     gTKDodgePatchTKPluginAxes = false;
static bool     gTKDodgePatchTKPluginOnlyWhenLMActive = true;
static bool     gTKDodgePatchTKPluginAxesOnButton = false;
static uint32_t gTKDodgeAxisPatchMs = 160;
static uint32_t gTKDodgeAxisPatchUntilMs = 0;
static bool     gTKPluginSamplerPatchApplied = false;
static HMODULE  gTKPluginSamplerPatchModule = nullptr;
static uintptr_t gTKSamplerAxis0B_Return = 0;
static UInt32   gTKSamplerLastLogMs = 0;
static bool     gTKPluginDirectionPatchApplied = false;
static HMODULE  gTKPluginDirectionPatchModule = nullptr;
static bool     gTKPluginAxisNativePatchApplied = false;
static HMODULE  gTKPluginAxisNativePatchModule = nullptr;

static uint32_t gTKDodgeForwardSpoofMs = 120;              // short decision window; assist can be longer
static uint32_t gTKDodgeAssistDurationMs = 380;
static float    gTKDodgeDeadZone = 0.08f;
static float    gTKDodgeYawDegPerSec = 99999.0f;
static bool     gTKDodgeAssistActive = false;
static uint32_t gTKDodgeAssistUntilMs = 0;
static uint32_t gTKDodgeForwardSpoofUntilMs = 0;
static uint32_t gTKDodgeLastYawMs = 0;
static float    gTKDodgeAssistYaw = 0.0f;
static float    gTKDodgeCapturedMoveMag = 1.0f;
static bool     gTKDodgeModuleMissingLogged = false;
static bool     gTKDodgeModuleFoundLogged = false;

// Coeus standalone ImGui panel.  Temporary standalone host until KHA-OS owns menus globally.
// Architecture copied from the working Theia/Aether-style render-method detour:
// - real Skyrim D3D9 device from InitializeRenderer / NiDX9Renderer+0x38
// - detour RenderInterface method instead of stealing the shared call-site
// - WndProc installed only while menu is open
static bool     gCoeusImGuiEnable = true;
static bool     gCoeusImGuiMenuOpen = false;
static bool     gCoeusImGuiInitialized = false;
static bool     gCoeusImGuiHooksInstalled = false;
static bool     gCoeusImGuiHookInstallRequested = false;
static bool     gCoeusImGuiHookInstallFailed = false;
static bool     gCoeusImGuiBlockGameInput = true;
static UInt32   gCoeusImGuiToggleKey = VK_HOME; // temporary standalone key; KHA-OS will own this later
static HWND     gCoeusImGuiHwnd = nullptr;
static WNDPROC  gCoeusImGuiOrigWndProc = nullptr;
static bool     gCoeusImGuiLastToggleDown = false;
static bool     gCoeusImGuiShowDemo = false;

static bool     gCoeusKhaosHosted = false; // true when KHA-OS owns the menu hotkey.
static void*    gCoeusRenderer = nullptr;
static IDirect3DDevice9* gCoeusDevice = nullptr;

static inline const char* BoolText(bool v) { return v ? "YES" : "NO"; }

static inline UInt32 ParseVirtualKeyText(const char* text, UInt32 fallback)
{
    if (!text || !text[0]) return fallback;
    if (!_stricmp(text, "HOME") || !_stricmp(text, "VK_HOME")) return VK_HOME;
    if (!_stricmp(text, "INSERT") || !_stricmp(text, "INS") || !_stricmp(text, "VK_INSERT")) return VK_INSERT;
    if (!_stricmp(text, "DELETE") || !_stricmp(text, "DEL") || !_stricmp(text, "VK_DELETE")) return VK_DELETE;
    if (!_stricmp(text, "END") || !_stricmp(text, "VK_END")) return VK_END;
    if (!_stricmp(text, "PGUP") || !_stricmp(text, "PAGEUP") || !_stricmp(text, "VK_PRIOR")) return VK_PRIOR;
    if (!_stricmp(text, "PGDN") || !_stricmp(text, "PAGEDOWN") || !_stricmp(text, "VK_NEXT")) return VK_NEXT;
    if (!_stricmp(text, "F1")) return VK_F1;
    if (!_stricmp(text, "F2")) return VK_F2;
    if (!_stricmp(text, "F3")) return VK_F3;
    if (!_stricmp(text, "F4")) return VK_F4;
    if (!_stricmp(text, "F5")) return VK_F5;
    if (!_stricmp(text, "F6")) return VK_F6;
    if (!_stricmp(text, "F7")) return VK_F7;
    if (!_stricmp(text, "F8")) return VK_F8;
    if (!_stricmp(text, "F9")) return VK_F9;
    if (!_stricmp(text, "F10")) return VK_F10;
    if (!_stricmp(text, "F11")) return VK_F11;
    if (!_stricmp(text, "F12")) return VK_F12;

    char* end = nullptr;
    unsigned long n = strtoul(text, &end, 0);
    if (end && *end == 0 && n > 0 && n < 0xFF) return (UInt32)n;
    if (text[1] == 0) return (UInt32)toupper((unsigned char)text[0]);
    return fallback;
}

static inline bool PollExternalLockOnCompatState(const char* reason)
{
    if (!gExternalLockOnCompatEnabled)
        return false;

    const bool active = IsExternalLockOnActive();
    const UInt32 now = GetTickCount();

    if (!gExternalLockOnHadSample || active != gExternalLockOnLastActive)
    {
        if (gExternalLockOnVerbose || gVerbose)
        {
            Log("LOCKON COMPAT: state=%d reason=%s target=0x%08X",
                active ? 1 : 0, reason ? reason : "?", GetExternalLockOnTargetHandle());
        }

        if (active && gExternalLockOnClearTKDodgeAssistOnActive)
        {
            gTKDodgeAssistActive = false;
            gTKDodgeLastYawMs = 0;
        }

        if (!active && gExternalLockOnHadSample && gExternalLockOnLastActive && gExternalLockOnReleaseBlockMs > 0)
        {
            gExternalLockOnReleaseBlockUntilMs = now + gExternalLockOnReleaseBlockMs;
            if (gExternalLockOnVerbose || gVerbose)
                Log("LOCKON COMPAT: release block until=%u ms=%u", gExternalLockOnReleaseBlockUntilMs, gExternalLockOnReleaseBlockMs);
        }

        gExternalLockOnHadSample = true;
        gExternalLockOnLastActive = active;
    }

    if (active && gExternalLockOnClearTKDodgeAssistOnActive && gTKDodgeAssistActive)
    {
        gTKDodgeAssistActive = false;
        gTKDodgeLastYawMs = 0;
    }

    return active;
}

static inline bool ShouldExternalLockOnDisableLM(const char* reason)
{
    if (!gExternalLockOnCompatEnabled || !gExternalLockOnDisableLMWhenActive)
        return false;

    if (PollExternalLockOnCompatState(reason))
        return true;

    if (gExternalLockOnReleaseBlockMs > 0 && GetTickCount() < gExternalLockOnReleaseBlockUntilMs)
        return true;

    return false;
}

static inline bool ShouldExternalLockOnDisableTKDodgeCompat(const char* reason)
{
    if (!gExternalLockOnCompatEnabled || !gExternalLockOnDisableTKDodgeCompatWhenActive)
        return false;

    return PollExternalLockOnCompatState(reason);
}

// Lock-on core (LE 1.9.32) -- minimal soft-look prototype
static bool     gEnableLockOn = false;       // HARD OFF: internal Coeus lock-on is retired
static bool     gLockOnPreferCrosshair = true;
static float    gLockOnMaxDistance = 1800.0f;
static float    gLockOnPlayerZOffset = 64.0f;
static float    gLockOnTargetZOffset = 64.0f;
static float    gLockOnCameraYawAdjustDegPerSec = 540.0f;
static float    gLockOnFacingYawAdjustDegPerSec = 540.0f;
static bool     gLockOnUseMiddleMouse = false; // HARD OFF: Mouse 3 lock-on belongs to external Lock On later
static uint32_t gLockOnMouseMiddleKeyMask = 258; // matches TDM default target lock key

static const uint32_t gCrosshairRefHandleHolderRVA = 0x017115D8;
static const uint32_t gCreateRefHandleByREFR_RVA = 0x0025CC00;
static const uint32_t gLookupREFRByHandle_RVA = 0x000A9180;
static const uint32_t gRuntimeDynamicCast_RVA = 0x00B51DAE;
static const uint32_t gRTTI_TESObjectREFR_RVA = 0x00E3D0BC;
static const uint32_t gRTTI_Actor_RVA = 0x00E3EA2C;

// Horse camera core (LE 1.9.32)
static bool     gEnableHorseDirectional = true;
static uint32_t gHorseVtblRVA = 0x00CE2F6C;
static int      gHorseOnEnterIndex = 1;
static int      gHorseOnExitIndex = 2;
static int      gHorseUpdateRotIndex = 14;
static int      gHorseHandleLookIndex = 15;

static uint32_t gHorseRotObjOff = 0x2C;
static uint32_t gHorseFreeRotXOff = 0xAC;
static uint32_t gHorseFreeRotYOff = 0xB0;
static uint32_t gHorseFreeRotEnabledOff = 0xB4;
static uint32_t gHorseCurrentDirectionOff = 0xC0;

// Internal LE function used by HorseCameraState::UpdateRotation to rebuild camera rotation.
// VA in TESV.exe = 0x00AC0410 -> RVA 0x006C0410
static uint32_t gSetEulerRotationRVA = 0x006C0410;

// Internal LE actor pitch setter used by vanilla pitch/camera code.
// VA in TESV.exe = 0x006AE540 -> RVA 0x002AE540
static uint32_t gSetActorPitchAbsoluteRVA = 0x002AE540;


// ActorState / weapon / aim helpers (LE)
enum AimFollowMode
{
    kAimFollow_CharacterFollowsCamera = 0,
    kAimFollow_CameraFollowsCharacter = 1
};

// Aim policy is intentionally asymmetric:
// - Bow aim is always vanilla while aiming.
// - Magic stays directional by default; MagicAimVanillaMode temporarily yields
//   the directional pipeline only while an actual cast/aim input is active.
// FollowMode applies only to those vanilla ownership windows.
static bool     gDisableOnArcheryAim = true; // fixed on foot; legacy key kept for compatibility
static int      gArcheryAimFollowMode = kAimFollow_CharacterFollowsCamera;

static bool     gMagicAimVanillaMode = false;
static bool     gDisableOnMagicAim = false; // legacy mirror of MagicAimVanillaMode
static int      gMagicAimFollowMode = kAimFollow_CharacterFollowsCamera;

static bool     gDisableOnHorseArcheryAim = true;
static uint32_t gArcheryAimReleaseMs = 100;
static uint32_t gMagicAimReleaseMs = 100;
static bool     gAimReacquireFromCurrentCamera = true;
static bool     gAimReacquirePending = false;
static uint32_t gWeaponTransitionReleaseMs = 80;

static const uint32_t kActorStateFlags04_Off = 0x68; // Actor + 0x64 + ActorState.flags04
static const uint32_t kActorStateFlags08_Off = 0x6C; // Actor + 0x64 + ActorState.flags08
static const uint32_t kActorProcessManager_Off = 0x88;
static const uint32_t kActorProcessEquippedLeft_Off = 0x68;
static const uint32_t kActorProcessEquippedRight_Off = 0x6C; // ActorProcessManager + equippedObject[1]
static const uint32_t kTESForm_FormType_Off = 0x12;
static const uint32_t kTESForm_FormId_Off = 0x0C;
static const uint32_t kTESObjectWEAP_Type_Off = 0xF1; // TESObjectWEAP + GameData.type

enum
{
    kFormType_Spell = 22,
    kFormType_Scroll = 23,
    kFormType_Weapon = 41,

    kWeaponType_Bow = 7,
    kWeaponType_CrossBow = 9,
    kWeaponType_Bow2 = 17,
    kWeaponType_CBow = 19,

    kAttackState_None = 0,
    kAttackState_BowDraw = 8,
    kAttackState_BowAttached = 9,
    kAttackState_BowDrawn = 10,
    kAttackState_BowReleasing = 11,
    kAttackState_BowReleased = 12
};

static bool ReadIniBoolCompat(const char* section, const char* primaryKey, const char* legacyKey, bool defaultValue)
{
    int value = GetPrivateProfileIntA(section, primaryKey, -1, kIniPath);
    if (value == -1 && legacyKey && legacyKey[0])
        value = GetPrivateProfileIntA(section, legacyKey, defaultValue ? 1 : 0, kIniPath);
    if (value == -1)
        value = defaultValue ? 1 : 0;
    return value != 0;
}

static uint32_t ReadIniUIntCompat(const char* section, const char* primaryKey, const char* legacyKey, uint32_t defaultValue)
{
    int value = GetPrivateProfileIntA(section, primaryKey, -2147483647, kIniPath);
    if (value == -2147483647 && legacyKey && legacyKey[0])
        value = GetPrivateProfileIntA(section, legacyKey, (int)defaultValue, kIniPath);
    if (value == -2147483647)
        value = (int)defaultValue;
    return (uint32_t)value;
}

static void LoadIni()
{
    gLMEnabled = GetPrivateProfileIntA("General", "LMEnabled", gLMEnabled ? 1 : 0, kIniPath) != 0;
    gForceDisableLM = GetPrivateProfileIntA("General", "ForceDisableLM", gForceDisableLM ? 1 : 0, kIniPath) != 0;
    gAlwaysForward = GetPrivateProfileIntA("General", "AlwaysForward", gAlwaysForward ? 1 : 0, kIniPath) != 0;
    gDecoupleCam = GetPrivateProfileIntA("General", "DecoupleCam", gDecoupleCam ? 1 : 0, kIniPath) != 0;
    gEnableYaw = GetPrivateProfileIntA("General", "EnableYaw", gEnableYaw ? 1 : 0, kIniPath) != 0;
    gLoggingEnabled = GetPrivateProfileIntA("Logging", "Enabled", gLoggingEnabled ? 1 : 0, kIniPath) != 0;
    gVerbose = GetPrivateProfileIntA("General", "Verbose", gVerbose ? 1 : 0, kIniPath) != 0;
    gTheiaBridgeEnabled = GetPrivateProfileIntA("TheiaBridge", "Enabled", 0, kIniPath) != 0;

    gCameraCompatEnabled = ReadIniBoolCompat("CameraCompatibility", "Enabled", "", gCameraCompatEnabled);
    gConversationCameraCompatEnabled = ReadIniBoolCompat("CameraCompatibility", "ConversationCameras", "", gConversationCameraCompatEnabled);
    gConversationCameraYieldAnyDialogue = ReadIniBoolCompat("CameraCompatibility", "YieldAnyDialogue", "", gConversationCameraYieldAnyDialogue);
    gConversationCameraReleaseMs = ReadIniUIntCompat("CameraCompatibility", "DialogueReleaseMs", "", gConversationCameraReleaseMs);
    gEnhancedCameraCompatEnabled = ReadIniBoolCompat("CameraCompatibility", "EnhancedCamera", "", gEnhancedCameraCompatEnabled);
    gEnhancedCameraBeastFormYield = ReadIniBoolCompat("CameraCompatibility", "EnhancedCameraBeastFormYield", "", gEnhancedCameraBeastFormYield);
    gCameraCompatVerbose = ReadIniBoolCompat("CameraCompatibility", "Verbose", "", gCameraCompatVerbose);
    if (gConversationCameraReleaseMs > 2000u) gConversationCameraReleaseMs = 2000u;
    gCameraCompatDecisionUntilMs = 0;
    gCameraCompatNextProbeMs = 0;
    if (!gLoggingEnabled)
    {
        gVerbose = false;
        gExternalLockOnVerbose = false;
        gTKDodgeVerbose = false;
        gCameraCompatVerbose = false;
    }

    char buf[64]{};

    gCoeusImGuiEnable = ReadIniBoolCompat("ImGui", "Enable", "", gCoeusImGuiEnable);
    gCoeusImGuiBlockGameInput = ReadIniBoolCompat("ImGui", "BlockGameInput", "", gCoeusImGuiBlockGameInput);
    GetPrivateProfileStringA("ImGui", "ToggleKey", "", buf, sizeof(buf), kIniPath);
    if (buf[0]) gCoeusImGuiToggleKey = ParseVirtualKeyText(buf, gCoeusImGuiToggleKey);
    buf[0] = 0;
    if (gCoeusImGuiToggleKey == 0 || gCoeusImGuiToggleKey >= 0xFF) gCoeusImGuiToggleKey = VK_HOME;

    gEnablePOVZoomGate = GetPrivateProfileIntA("ZoomGate", "EnablePOVZoomGate", gEnablePOVZoomGate ? 1 : 0, kIniPath) != 0;
    gPOVGateGamepadOnly = GetPrivateProfileIntA("ZoomGate", "GamepadOnly", gPOVGateGamepadOnly ? 1 : 0, kIniPath) != 0;
    gPOVHoldThresholdMs = (uint32_t)GetPrivateProfileIntA("ZoomGate", "HoldThresholdMs", (int)gPOVHoldThresholdMs, kIniPath);
    gPOVRecoverBlockMs = (uint32_t)GetPrivateProfileIntA("ZoomGate", "RecoverBlockMs", (int)gPOVRecoverBlockMs, kIniPath);
    gRestoreSavedFreeRotAfterPOV = GetPrivateProfileIntA("ZoomGate", "RestoreSavedFreeRotAfterPOV", gRestoreSavedFreeRotAfterPOV ? 1 : 0, kIniPath) != 0;

    gThirdPersonManagerIndex = GetPrivateProfileIntA("ThirdPerson", "ManagerIndex", gThirdPersonManagerIndex, kIniPath);
    gSkipManagerOriginal = GetPrivateProfileIntA("ThirdPerson", "SkipManagerOriginal", gSkipManagerOriginal ? 1 : 0, kIniPath) != 0;
    gZeroFreeRotOnEnable = GetPrivateProfileIntA("ThirdPerson", "ZeroFreeRotOnEnable", gZeroFreeRotOnEnable ? 1 : 0, kIniPath) != 0;
    gEnableSheathed = ReadIniBoolCompat("ThirdPerson", "EnableSheathed", "EnableThirdPerson1", gEnableSheathed);
    gEnableUnsheathed = ReadIniBoolCompat("ThirdPerson", "EnableUnsheathed", "EnableThirdPerson2", gEnableUnsheathed);

    // Bow aim is always vanilla on foot. The old directional toggle is no longer
    // a runtime policy; keep only the legacy disable mirror for compatibility.
    gDisableOnArcheryAim = true;

    // Magic is directional by default. Only the new explicit Vanilla Mode key
    // changes that policy. Build 26/legacy aim keys are intentionally ignored on
    // load so an old test INI cannot silently turn vanilla aim back on forever.
    const int magicAimVanillaIni =
        GetPrivateProfileIntA("ThirdPerson", "MagicAimVanillaMode", -1, kIniPath);
    gMagicAimVanillaMode = magicAimVanillaIni >= 0 ? (magicAimVanillaIni != 0) : false;
    gDisableOnMagicAim = gMagicAimVanillaMode;

    gArcheryAimFollowMode = GetPrivateProfileIntA("ThirdPerson", "ArcheryAimFollowMode", gArcheryAimFollowMode, kIniPath);
    if (gArcheryAimFollowMode < kAimFollow_CharacterFollowsCamera || gArcheryAimFollowMode > kAimFollow_CameraFollowsCharacter)
        gArcheryAimFollowMode = kAimFollow_CharacterFollowsCamera;

    gMagicAimFollowMode = GetPrivateProfileIntA("ThirdPerson", "MagicAimFollowMode", gMagicAimFollowMode, kIniPath);
    if (gMagicAimFollowMode < kAimFollow_CharacterFollowsCamera || gMagicAimFollowMode > kAimFollow_CameraFollowsCharacter)
        gMagicAimFollowMode = kAimFollow_CharacterFollowsCamera;

    gArcheryAimReleaseMs = (uint32_t)GetPrivateProfileIntA("ThirdPerson", "ArcheryAimReleaseMs", (int)gArcheryAimReleaseMs, kIniPath);
    gMagicAimReleaseMs = (uint32_t)GetPrivateProfileIntA("ThirdPerson", "MagicAimReleaseMs", (int)gMagicAimReleaseMs, kIniPath);
    gAimReacquireFromCurrentCamera = ReadIniBoolCompat("ThirdPerson", "AimReacquireFromCurrentCamera", "", gAimReacquireFromCurrentCamera);
    gWeaponTransitionReleaseMs = (uint32_t)GetPrivateProfileIntA("ThirdPerson", "WeaponTransitionReleaseMs", (int)gWeaponTransitionReleaseMs, kIniPath);
    gDisableOnHorseArcheryAim = ReadIniBoolCompat("Horse", "DisableOnHorseArcheryAim", "", gDisableOnHorseArcheryAim);

    gTPS_FreeRotX_Off = (uint32_t)GetPrivateProfileIntA("ThirdPerson", "FreeRotXOff", (int)gTPS_FreeRotX_Off, kIniPath);
    gTPS_FreeRotY_Off = (uint32_t)GetPrivateProfileIntA("ThirdPerson", "FreeRotYOff", (int)gTPS_FreeRotY_Off, kIniPath);
    gTPS_FreeRotEnabled_Off = (uint32_t)GetPrivateProfileIntA("ThirdPerson", "FreeRotEnabledOff", (int)gTPS_FreeRotEnabled_Off, kIniPath);

    gHotkeysKeyboardOnly = GetPrivateProfileIntA("Hotkeys", "KeyboardOnly", gHotkeysKeyboardOnly ? 1 : 0, kIniPath) != 0;
    gHotkeyToggleLM = (uint32_t)GetPrivateProfileIntA("Hotkeys", "ToggleLM", -1, kIniPath);
    gHotkeyToggleSheathed = ReadIniUIntCompat("Hotkeys", "ToggleSheathed", "ToggleThirdPerson1", 0xFFFFFFFFu);
    gHotkeyToggleUnsheathed = ReadIniUIntCompat("Hotkeys", "ToggleUnsheathed", "ToggleThirdPerson2", 0xFFFFFFFFu);

    // Internal Coeus lock-on is retired permanently.
    // Do not read [LockOn] from Coeus.ini. The external Lock On DLL owns this domain.
    gEnableLockOn = false;
    gLockOnUseMiddleMouse = false;

    gExternalLockOnCompatEnabled = ReadIniBoolCompat("ExternalLockOnCompat", "Enabled", "", gExternalLockOnCompatEnabled);
    gExternalLockOnDisableLMWhenActive = ReadIniBoolCompat("ExternalLockOnCompat", "DisableLMWhenActive", "", gExternalLockOnDisableLMWhenActive);
    gExternalLockOnDisableTKDodgeCompatWhenActive = false; // Build 28: lock-on is not a dodge permission gate.
    gExternalLockOnClearTKDodgeAssistOnActive = ReadIniBoolCompat("ExternalLockOnCompat", "ClearTKDodgeAssistOnActive", "", gExternalLockOnClearTKDodgeAssistOnActive);
    gExternalLockOnReleaseBlockMs = ReadIniUIntCompat("ExternalLockOnCompat", "ReleaseBlockMs", "", gExternalLockOnReleaseBlockMs);
    gExternalLockOnVerbose = ReadIniBoolCompat("ExternalLockOnCompat", "Verbose", "", gExternalLockOnVerbose);

    gMoveVecX = (uint32_t)GetPrivateProfileIntA("Movement", "MoveVecX", (int)gMoveVecX, kIniPath);
    gMoveVecY = (uint32_t)GetPrivateProfileIntA("Movement", "MoveVecY", (int)gMoveVecY, kIniPath);

    gTKDodgeCompatEnabled = ReadIniBoolCompat("TKDodgeCompat", "Enabled", "", gTKDodgeCompatEnabled);
    gTKDodgeNativeRuntime = ReadIniBoolCompat("TKDodgeCompat", "NativeRuntime", "", gTKDodgeNativeRuntime);
    gTKDodgeBlockWhenEspActive = ReadIniBoolCompat("TKDodgeCompat", "BlockWhenESPActive", "", gTKDodgeBlockWhenEspActive);
    gTKDodgeNativeSnapToMovement = ReadIniBoolCompat("TKDodgeCompat", "NativeSnapToMovement", "", gTKDodgeNativeSnapToMovement);
    gTKDodgeDirectionalFollow = ReadIniBoolCompat("TKDodgeCompat", "DirectionalFollow", "", gTKDodgeDirectionalFollow);
    // Legacy diagnostic key only. Build 28 always follows the real live LM gate.
    gTKDodgeDirectionalIgnoreWeaponState = false;
    gTKDodgeEnableStaminaCost = ReadIniBoolCompat("TKDodgeCompat", "EnableStaminaCost", "", gTKDodgeEnableStaminaCost);
    gTKDodgeStepDodge = ReadIniBoolCompat("TKDodgeCompat", "StepDodge", "", gTKDodgeStepDodge);
    gTKDodgeEnableSneakDodge = ReadIniBoolCompat("TKDodgeCompat", "EnableSneakDodge", "", gTKDodgeEnableSneakDodge);
    gTKDodgeEnableAttackCancel = ReadIniBoolCompat("TKDodgeCompat", "EnableAttackCancel", "", gTKDodgeEnableAttackCancel);
    gTKDodgeAllowNoMove = ReadIniBoolCompat("TKDodgeCompat", "AllowNoMove", "", gTKDodgeAllowNoMove);
    gTKDodgeOnlyWithModule = ReadIniBoolCompat("TKDodgeCompat", "OnlyWithTKPlugin", "", gTKDodgeOnlyWithModule);
    gTKDodgeDisableWhenLockOn = false; // Build 28: lock-on yields LM, TK Dodge falls back to vanilla direction.
    gTKDodgeRequireThirdPerson = ReadIniBoolCompat("TKDodgeCompat", "RequireThirdPerson", "", gTKDodgeRequireThirdPerson);
    gTKDodgeSnapYawOnPress = ReadIniBoolCompat("TKDodgeCompat", "SnapYawOnPress", "", gTKDodgeSnapYawOnPress);
    gTKDodgeKeepYawDuringAssist = ReadIniBoolCompat("TKDodgeCompat", "KeepYawDuringAssist", "", gTKDodgeKeepYawDuringAssist);
    gTKDodgeCompensateFreeRot = ReadIniBoolCompat("TKDodgeCompat", "CompensateFreeRot", "", gTKDodgeCompensateFreeRot);
    gTKDodgeVerbose = ReadIniBoolCompat("TKDodgeCompat", "Verbose", "", gTKDodgeVerbose);
    if (!gLoggingEnabled)
    {
        gVerbose = false;
        gExternalLockOnVerbose = false;
        gTKDodgeVerbose = false;
        gCameraCompatVerbose = false;
    }
    gTKDodgeKeyboardKey = ReadIniUIntCompat("TKDodgeCompat", "KeyboardDodgeKey", "", gTKDodgeKeyboardKey);
    gTKDodgeGamepadKey = ReadIniUIntCompat("TKDodgeCompat", "GamepadDodgeKey", "", gTKDodgeGamepadKey);
    gTKDodgeUseSprintControlForGamepad = ReadIniBoolCompat("TKDodgeCompat", "UseSprintControlForGamepad", "", gTKDodgeUseSprintControlForGamepad);
    gTKDodgeSprintStoppingSprint = false;
    gTKDodgeForwardSpoofEnabled = ReadIniBoolCompat("TKDodgeCompat", "ForwardSpoofEnabled", "", gTKDodgeForwardSpoofEnabled);
    gTKDodgeForceForwardMoveDuringAssist = ReadIniBoolCompat("TKDodgeCompat", "ForceForwardMoveDuringAssist", "", gTKDodgeForceForwardMoveDuringAssist);
    gTKDodgePatchTKPluginSampler = ReadIniBoolCompat("TKDodgeCompat", "PatchTKPluginSampler", "", gTKDodgePatchTKPluginSampler);
    gTKDodgePatchTKPluginDirection = ReadIniBoolCompat("TKDodgeCompat", "PatchTKPluginDirection", "", gTKDodgePatchTKPluginDirection);
    gTKDodgePatchTKPluginAxes = ReadIniBoolCompat("TKDodgeCompat", "PatchTKPluginAxes", "", gTKDodgePatchTKPluginAxes);
    gTKDodgePatchTKPluginOnlyWhenLMActive = ReadIniBoolCompat("TKDodgeCompat", "PatchTKPluginOnlyWhenLMActive", "", gTKDodgePatchTKPluginOnlyWhenLMActive);
    gTKDodgePatchTKPluginAxesOnButton = ReadIniBoolCompat("TKDodgeCompat", "PatchTKPluginAxesOnButton", "", gTKDodgePatchTKPluginAxesOnButton);
    gTKDodgeAxisPatchMs = ReadIniUIntCompat("TKDodgeCompat", "AxisPatchMs", "", gTKDodgeAxisPatchMs);
    gTKDodgeForwardSpoofMs = ReadIniUIntCompat("TKDodgeCompat", "ForwardSpoofMs", "", gTKDodgeForwardSpoofMs);
    gTKDodgeAssistDurationMs = ReadIniUIntCompat("TKDodgeCompat", "AssistDurationMs", "", gTKDodgeAssistDurationMs);
    // Native runtime replaces TKPlugin direction/axis patching completely. Old INIs may
    // still contain experimental Build/F5 values; fail closed so they cannot fight the
    // RE-style native input/graph route or external Lock-On.
    if (gTKDodgeNativeRuntime)
    {
        gTKDodgePatchTKPluginSampler = false;
        gTKDodgePatchTKPluginDirection = false;
        gTKDodgePatchTKPluginAxes = false;
        gTKDodgePatchTKPluginAxesOnButton = false;
        gTKDodgeForwardSpoofEnabled = false;
        gTKDodgeForceForwardMoveDuringAssist = false;
        gTKDodgeSnapYawOnPress = false;
        gTKDodgeKeepYawDuringAssist = false;
        gTKDodgeCompensateFreeRot = false;
    }
    GetPrivateProfileStringA("TKDodgeCompat", "DeadZone", "", buf, sizeof(buf), kIniPath);
    if (buf[0]) gTKDodgeDeadZone = (float)atof(buf);
    buf[0] = 0;
    GetPrivateProfileStringA("TKDodgeCompat", "StaminaCost", "", buf, sizeof(buf), kIniPath);
    if (buf[0]) gTKDodgeStaminaCost = (float)atof(buf);
    if (!IsFinite(gTKDodgeStaminaCost) || gTKDodgeStaminaCost < 0.0f) gTKDodgeStaminaCost = 0.0f;
    buf[0] = 0;
    GetPrivateProfileStringA("TKDodgeCompat", "SprintDodgePressDuration", "", buf, sizeof(buf), kIniPath);
    if (buf[0]) gTKDodgeSprintPressDurationSec = (float)atof(buf);
    if (!IsFinite(gTKDodgeSprintPressDurationSec) || gTKDodgeSprintPressDurationSec < 0.05f || gTKDodgeSprintPressDurationSec > 1.0f)
        gTKDodgeSprintPressDurationSec = 0.300f;
    buf[0] = 0;
    GetPrivateProfileStringA("TKDodgeCompat", "YawDegPerSec", "", buf, sizeof(buf), kIniPath);
    if (buf[0]) gTKDodgeYawDegPerSec = (float)atof(buf);
    buf[0] = 0;

    GetPrivateProfileStringA("Yaw", "MaxDegPerSec", "", buf, sizeof(buf), kIniPath);
    if (buf[0]) gYawMaxDegPerSec = (float)atof(buf);

    GetPrivateProfileStringA("Yaw", "DeadZone", "", buf, sizeof(buf), kIniPath);
    if (buf[0]) gYawDeadZone = (float)atof(buf);

    gYawCompensateFreeRot = GetPrivateProfileIntA("Yaw", "CompensateFreeRot", gYawCompensateFreeRot ? 1 : 0, kIniPath) != 0;

    gEnableSwimDive = GetPrivateProfileIntA("Swimming", "EnableSwimDive", gEnableSwimDive ? 1 : 0, kIniPath) != 0;
    gSwimUseJumpUp = GetPrivateProfileIntA("Swimming", "UseJumpUp", gSwimUseJumpUp ? 1 : 0, kIniPath) != 0;
    gSwimUseSneakDown = GetPrivateProfileIntA("Swimming", "UseSneakDown", gSwimUseSneakDown ? 1 : 0, kIniPath) != 0;
    gSwimForceForwardOnVertical = GetPrivateProfileIntA("Swimming", "ForceForwardOnVertical", gSwimForceForwardOnVertical ? 1 : 0, kIniPath) != 0;
    GetPrivateProfileStringA("Swimming", "MovePitchDeg", "", buf, sizeof(buf), kIniPath);
    if (buf[0]) gSwimMovePitchDeg = (float)atof(buf);
    GetPrivateProfileStringA("Swimming", "IdlePitchDeg", "", buf, sizeof(buf), kIniPath);
    if (buf[0]) gSwimIdlePitchDeg = (float)atof(buf);
    GetPrivateProfileStringA("Swimming", "MoveDeadZone", "", buf, sizeof(buf), kIniPath);
    if (buf[0]) gSwimMoveDeadZone = (float)atof(buf);
    GetPrivateProfileStringA("Swimming", "PitchInterpSpeed", "", buf, sizeof(buf), kIniPath);
    if (buf[0]) gSwimPitchInterpSpeed = (float)atof(buf);

    gEnableHorseDirectional = GetPrivateProfileIntA("Horse", "EnableHorseDirectional", gEnableHorseDirectional ? 1 : 0, kIniPath) != 0;
    gHorseVtblRVA = (uint32_t)GetPrivateProfileIntA("Horse", "HorseVtblRVA", (int)gHorseVtblRVA, kIniPath);
    gHorseOnEnterIndex = GetPrivateProfileIntA("Horse", "OnEnterIndex", gHorseOnEnterIndex, kIniPath);
    gHorseOnExitIndex = GetPrivateProfileIntA("Horse", "OnExitIndex", gHorseOnExitIndex, kIniPath);
    gHorseUpdateRotIndex = GetPrivateProfileIntA("Horse", "UpdateRotationIndex", gHorseUpdateRotIndex, kIniPath);
    gHorseHandleLookIndex = GetPrivateProfileIntA("Horse", "HandleLookInputIndex", gHorseHandleLookIndex, kIniPath);
    gHorseRotObjOff = (uint32_t)GetPrivateProfileIntA("Horse", "RotationObjOff", (int)gHorseRotObjOff, kIniPath);
    gHorseFreeRotXOff = (uint32_t)GetPrivateProfileIntA("Horse", "FreeRotXOff", (int)gHorseFreeRotXOff, kIniPath);
    gHorseFreeRotYOff = (uint32_t)GetPrivateProfileIntA("Horse", "FreeRotYOff", (int)gHorseFreeRotYOff, kIniPath);
    gHorseFreeRotEnabledOff = (uint32_t)GetPrivateProfileIntA("Horse", "FreeRotEnabledOff", (int)gHorseFreeRotEnabledOff, kIniPath);
    gHorseCurrentDirectionOff = (uint32_t)GetPrivateProfileIntA("Horse", "HorseCurrentDirectionOff", (int)gHorseCurrentDirectionOff, kIniPath);

    Log("INI: LMEnabled=%d ForceDisableLM=%d AF=%d Decouple=%d Yaw=%d Verbose=%d Logging=%d",
        gLMEnabled ? 1 : 0, gForceDisableLM ? 1 : 0,
        gAlwaysForward ? 1 : 0, gDecoupleCam ? 1 : 0,
        gEnableYaw ? 1 : 0, gVerbose ? 1 : 0, gLoggingEnabled ? 1 : 0);
    Log("INI: ImGui Enable=%d ToggleKey=0x%02X BlockGameInput=%d",
        gCoeusImGuiEnable ? 1 : 0, (unsigned)gCoeusImGuiToggleKey, gCoeusImGuiBlockGameInput ? 1 : 0);
    Log("INI: POVGate Enable=%d GamepadOnly=%d HoldMs=%u RecoverMs=%u RestoreSavedFreeRot=%d",
        gEnablePOVZoomGate ? 1 : 0, gPOVGateGamepadOnly ? 1 : 0,
        gPOVHoldThresholdMs, gPOVRecoverBlockMs, gRestoreSavedFreeRotAfterPOV ? 1 : 0);
    Log("INI: Swimming Enable=%d JumpUp=%d SneakDown=%d ForceForward=%d MovePitchDeg=%.1f IdlePitchDeg=%.1f DeadZone=%.2f PitchInterp=%.2f",
        gEnableSwimDive ? 1 : 0, gSwimUseJumpUp ? 1 : 0, gSwimUseSneakDown ? 1 : 0,
        gSwimForceForwardOnVertical ? 1 : 0, gSwimMovePitchDeg, gSwimIdlePitchDeg, gSwimMoveDeadZone, gSwimPitchInterpSpeed);
    Log("INI: Horse Enable=%d VtblRVA=0x%08X slots{enter=%d exit=%d upd=%d look=%d} offs{rot=0x%X x=0x%X y=0x%X en=0x%X dir=0x%X}",
        gEnableHorseDirectional ? 1 : 0, gHorseVtblRVA,
        gHorseOnEnterIndex, gHorseOnExitIndex, gHorseUpdateRotIndex, gHorseHandleLookIndex,
        gHorseRotObjOff, gHorseFreeRotXOff, gHorseFreeRotYOff, gHorseFreeRotEnabledOff, gHorseCurrentDirectionOff);
    Log("INI: ThirdPerson EnableSheathed=%d EnableUnsheathed=%d BowAim{Vanilla=1 Follow=%d} MagicAim{VanillaMode=%d Follow=%d} ArcheryAimReleaseMs=%u MagicAimReleaseMs=%u WeaponTransitionReleaseMs=%u",
        gEnableSheathed ? 1 : 0, gEnableUnsheathed ? 1 : 0,
        gArcheryAimFollowMode,
        gMagicAimVanillaMode ? 1 : 0, gMagicAimFollowMode,
        gArcheryAimReleaseMs, gMagicAimReleaseMs, gWeaponTransitionReleaseMs);
    Log("INI: Horse DisableOnHorseArcheryAim=%d", gDisableOnHorseArcheryAim ? 1 : 0);
    Log("INI: Hotkeys KeyboardOnly=%d ToggleLM=%u ToggleSheathed=%u ToggleUnsheathed=%u",
        gHotkeysKeyboardOnly ? 1 : 0, gHotkeyToggleLM, gHotkeyToggleSheathed, gHotkeyToggleUnsheathed);
    Log("INI: ExternalLockOnCompat Enable=%d DisableLM=%d DisableTKDodgeCompat=%d ClearAssist=%d ReleaseBlockMs=%u Verbose=%d",
        gExternalLockOnCompatEnabled ? 1 : 0, gExternalLockOnDisableLMWhenActive ? 1 : 0,
        gExternalLockOnDisableTKDodgeCompatWhenActive ? 1 : 0, gExternalLockOnClearTKDodgeAssistOnActive ? 1 : 0,
        gExternalLockOnReleaseBlockMs, gExternalLockOnVerbose ? 1 : 0);
    Log("INI: TKDodgeCompat Enable=%d OnlyWithTKPlugin=%d DisableWhenLockOn=%d RequireTP=%d Snap=%d KeepYaw=%d CompFR=%d KeyKB=%u KeyGP=%u SprintGP=%d ForwardSpoof=%d ForceForwardMove=%d PatchTKSampler=%d PatchTKDir=%d PatchTKAxes=%d AxisOnButton=%d AxisPatchMs=%u PatchOnlyLM=%d SpoofMs=%u DurationMs=%u DeadZone=%.2f YawDegPerSec=%.1f Verbose=%d",
        gTKDodgeCompatEnabled ? 1 : 0, gTKDodgeOnlyWithModule ? 1 : 0, gTKDodgeDisableWhenLockOn ? 1 : 0,
        gTKDodgeRequireThirdPerson ? 1 : 0, gTKDodgeSnapYawOnPress ? 1 : 0, gTKDodgeKeepYawDuringAssist ? 1 : 0,
        gTKDodgeCompensateFreeRot ? 1 : 0, gTKDodgeKeyboardKey, gTKDodgeGamepadKey, gTKDodgeUseSprintControlForGamepad ? 1 : 0,
        gTKDodgeForwardSpoofEnabled ? 1 : 0, gTKDodgeForceForwardMoveDuringAssist ? 1 : 0,
        gTKDodgePatchTKPluginSampler ? 1 : 0, gTKDodgePatchTKPluginDirection ? 1 : 0, gTKDodgePatchTKPluginAxes ? 1 : 0, gTKDodgePatchTKPluginAxesOnButton ? 1 : 0, gTKDodgeAxisPatchMs, gTKDodgePatchTKPluginOnlyWhenLMActive ? 1 : 0,
        gTKDodgeForwardSpoofMs, gTKDodgeAssistDurationMs, gTKDodgeDeadZone, gTKDodgeYawDegPerSec, gTKDodgeVerbose ? 1 : 0);
    Log("INI: internal Coeus LockOn is HARD OFF. External Lock On bridge will be probed at runtime.");
}

// ---------------------------- Camera state gate ----------------------------
static const uintptr_t kPlayerCameraSingletonAddr = 0x012E7288;
static const uintptr_t kPlayerCamera_CameraState_Off = 0x20;
static const uintptr_t kPlayerCamera_CameraStates_Off = 0x6C;

enum
{
    kCameraState_FirstPerson = 0,
    kCameraState_AutoVanity,
    kCameraState_VATS,
    kCameraState_Free,
    kCameraState_IronSights,
    kCameraState_Furniture,
    kCameraState_Transition,
    kCameraState_TweenMenu,
    kCameraState_ThirdPerson1,
    kCameraState_ThirdPerson2,
    kCameraState_Horse,
    kCameraState_Bleedout,
    kCameraState_Dragon,
    kNumCameraStates
};

static inline void* GetPlayerCameraRaw()
{
    void** ppCam = (void**)kPlayerCameraSingletonAddr;
    if (!IsReadablePtr(ppCam, sizeof(void*))) return nullptr;
    return *ppCam;
}

static inline void* GetCurrentCameraStateRaw(void* playerCamera)
{
    if (!playerCamera) return nullptr;
    void** pState = (void**)((uint8_t*)playerCamera + kPlayerCamera_CameraState_Off);
    if (!IsReadablePtr(pState, sizeof(void*))) return nullptr;
    return *pState;
}

static inline void* GetCameraStateByIndexRaw(void* playerCamera, int index)
{
    if (!playerCamera) return nullptr;
    if (index < 0 || index >= kNumCameraStates) return nullptr;
    void** states = (void**)((uint8_t*)playerCamera + kPlayerCamera_CameraStates_Off);
    if (!IsReadablePtr(states, sizeof(void*) * kNumCameraStates)) return nullptr;
    return states[index];
}

// ---------------------------- ThirdPersonState tracking ----------------------------
static void* gLastTPS = nullptr;
static DWORD gLastTPSSeenMs = 0;
static void* gLearnedTPS_Sheathed = nullptr;
static void* gLearnedTPS_Unsheathed = nullptr;
static bool  gLastTPSWasSheathed = false;

static inline bool IsHotkeyConfigured(uint32_t key)
{
    return key != 0 && key != 0xFFFFFFFFu;
}

static inline bool HotkeyMatches(const ButtonEvent* btn, uint32_t configuredKey)
{
    if (!btn) return false;
    if (!IsHotkeyConfigured(configuredKey)) return false;
    if (gHotkeysKeyboardOnly && btn->deviceType != kDeviceType_Keyboard) return false;
    return btn->keyMask == configuredKey;
}

static inline PlayerCharacter* GetPlayer();
static bool IsPlayerAIDriven_TDM_LE();
static inline void SetActorYaw(PlayerCharacter* pc, float yaw);
static inline uint32_t GetActorWeaponState(PlayerCharacter* pc);

struct CameraStateSnapshot
{
    void* camera;
    void* current;
    void* firstPersonState;
    void* thirdPerson1State;
    void* thirdPerson2State;
    void* transitionState;
    void* horseState;
    bool valid;
    bool firstPerson;
    bool thirdPerson;
    bool transition;
    bool horse;

    CameraStateSnapshot()
        : camera(nullptr), current(nullptr), firstPersonState(nullptr),
          thirdPerson1State(nullptr), thirdPerson2State(nullptr),
          transitionState(nullptr), horseState(nullptr), valid(false),
          firstPerson(false), thirdPerson(false), transition(false), horse(false)
    {
    }
};

static bool SampleCameraStateSnapshot(CameraStateSnapshot& out)
{
    out = CameraStateSnapshot();

    // PERF2: validate PlayerCamera/currentState/cameraStates once and derive all
    // hot camera predicates from the same sample. This avoids repeating the
    // same VirtualQuery chain for first/third/transition/horse checks.
    void** ppCam = (void**)kPlayerCameraSingletonAddr;
    if (!IsReadablePtr(ppCam, sizeof(void*)) || !*ppCam)
        return false;

    out.camera = *ppCam;

    void** pCurrent = (void**)((uint8_t*)out.camera + kPlayerCamera_CameraState_Off);
    void** states = (void**)((uint8_t*)out.camera + kPlayerCamera_CameraStates_Off);
    if (!IsReadablePtr(pCurrent, sizeof(void*)) ||
        !IsReadablePtr(states, sizeof(void*) * kNumCameraStates))
        return false;

    out.current = *pCurrent;
    out.firstPersonState = states[kCameraState_FirstPerson];
    out.thirdPerson1State = states[kCameraState_ThirdPerson1];
    out.thirdPerson2State = states[kCameraState_ThirdPerson2];
    out.transitionState = states[kCameraState_Transition];
    out.horseState = states[kCameraState_Horse];

    out.valid = out.current != nullptr;
    out.firstPerson = out.valid && out.current == out.firstPersonState;
    out.thirdPerson = out.valid &&
        (out.current == out.thirdPerson1State ||
         out.current == out.thirdPerson2State ||
         (gLearnedTPS_Sheathed && out.current == gLearnedTPS_Sheathed) ||
         (gLearnedTPS_Unsheathed && out.current == gLearnedTPS_Unsheathed));
    out.transition = out.valid && out.current == out.transitionState;
    out.horse = out.valid && out.current == out.horseState;
    return out.valid;
}

static inline bool IsFirstPersonNow()
{
    CameraStateSnapshot camera;
    return SampleCameraStateSnapshot(camera) && camera.firstPerson;
}

// ---------------------------- Build 33 camera compatibility ----------------------------
enum CameraCompatYieldReason
{
    kCameraCompat_None = 0,
    kCameraCompat_Dialogue,
    kCameraCompat_EnhancedCameraBeast
};

static CameraCompatYieldReason gCameraCompatLastReason = kCameraCompat_None;

static const char* CameraCompatReasonName(CameraCompatYieldReason reason)
{
    switch (reason)
    {
    case kCameraCompat_Dialogue: return "DialogueCamera";
    case kCameraCompat_EnhancedCameraBeast: return "EnhancedCameraBeast";
    default: return "None";
    }
}

static void RefreshCameraCompatibilityModules(bool forceProbe)
{
    if (!gCameraCompatEnabled)
        return;

    const DWORD now = GetTickCount();
    if (!forceProbe && now < gCameraCompatNextProbeMs)
        return;
    gCameraCompatNextProbeMs = now + 2000;

    const bool oldEC = gEnhancedCameraPresent;
    const bool oldACC = gAlternateConversationCameraPresent;
    const bool oldF2F = gFaceToFaceConversationPresent;

    // LE's real Enhanced Camera filename is SKSE_EnhancedCamera.dll. Keep the
    // historical fallback because some repacks renamed the module.
    gEnhancedCameraModule = GetModuleHandleA("SKSE_EnhancedCamera.dll");
    if (!gEnhancedCameraModule)
        gEnhancedCameraModule = GetModuleHandleA("EnhancedCamera.dll");
    gEnhancedCameraPresent = gEnhancedCameraModule != nullptr;
    gEnhancedCameraEffectiveFirstPerson = nullptr;
    gEnhancedCameraV14StateMapped = false;

    // Enhanced Camera 1.4 keeps its *effective* POV state in a private DWORD.
    // This is the state its own 2016 camera logic toggles when horse/werewolf/etc
    // switch between true 3P and its hybrid/fake 1P.  We map it ONLY after an
    // exact PE fingerprint check, so a different EC build can never turn this
    // RVA into an unsafe blind read.
    if (gEnhancedCameraModule)
    {
        MODULEINFO mi{};
        if (GetModuleInformation(GetCurrentProcess(), gEnhancedCameraModule, &mi, sizeof(mi)))
        {
            const uint8_t* base = reinterpret_cast<const uint8_t*>(mi.lpBaseOfDll);
            if (IsReadablePtr(base, sizeof(IMAGE_DOS_HEADER)))
            {
                const IMAGE_DOS_HEADER* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(base);
                if (dos->e_magic == IMAGE_DOS_SIGNATURE && dos->e_lfanew > 0 &&
                    IsReadablePtr(base + dos->e_lfanew, sizeof(IMAGE_NT_HEADERS32)))
                {
                    const IMAGE_NT_HEADERS32* nt =
                        reinterpret_cast<const IMAGE_NT_HEADERS32*>(base + dos->e_lfanew);
                    const bool exact14 = nt->Signature == IMAGE_NT_SIGNATURE &&
                        nt->FileHeader.TimeDateStamp == 0x57BE0AE6u &&
                        nt->OptionalHeader.SizeOfImage == 0x00035000u &&
                        mi.SizeOfImage == 0x00035000u;
                    if (exact14)
                    {
                        const UInt32* state = reinterpret_cast<const UInt32*>(base + 0x0002FCC0u);
                        if (IsReadablePtr(state, sizeof(UInt32)))
                        {
                            gEnhancedCameraEffectiveFirstPerson = state;
                            gEnhancedCameraV14StateMapped = true;
                        }
                    }
                }
            }
        }
    }

    gAlternateConversationCameraPresent =
        GetModuleHandleA("AlternateConversationCamera.dll") != nullptr;
    gFaceToFaceConversationPresent =
        GetModuleHandleA("towConversation.dll") != nullptr;

    if (gEnhancedCameraPresent)
    {
        gEnhancedCameraIniWerewolfFirstPerson =
            GetPrivateProfileIntA("Main", "bFirstPersonWerewolf", 1,
                "Data\\SKSE\\Plugins\\SKSE_EnhancedCamera.ini") != 0;
        gEnhancedCameraIniVampireLordFirstPerson =
            GetPrivateProfileIntA("Main", "bFirstPersonVampireLord", 1,
                "Data\\SKSE\\Plugins\\SKSE_EnhancedCamera.ini") != 0;
    }

    if ((gCameraCompatVerbose || forceProbe) &&
        (forceProbe || oldEC != gEnhancedCameraPresent ||
         oldACC != gAlternateConversationCameraPresent ||
         oldF2F != gFaceToFaceConversationPresent))
    {
        Log("CAMERA COMPAT: EC=%d EC14POV=%d ACC=%d F2F=%d",
            gEnhancedCameraPresent ? 1 : 0,
            gEnhancedCameraV14StateMapped ? 1 : 0,
            gAlternateConversationCameraPresent ? 1 : 0,
            gFaceToFaceConversationPresent ? 1 : 0);
    }
}

static bool IsDialogueMenuOpenLE()
{
    // Exact TESV 1.9.32 mapping from libSkyrim / the bundled LockOn source:
    // MenuManager singleton 0x012E3548, UIStringHolder 0x012E35E0,
    // UIStringHolder::dialogueMenu +0x4C, MenuManager::IsMenuOpen 0x00A5CE90.
    void** ppManager = (void**)0x012E3548;
    void** ppStrings = (void**)0x012E35E0;
    if (!IsReadablePtr(ppManager, sizeof(void*)) || !IsReadablePtr(ppStrings, sizeof(void*)))
        return false;

    void* manager = *ppManager;
    void* strings = *ppStrings;
    if (!manager || !strings)
        return false;

    BSFixedString* dialogueMenu = (BSFixedString*)((uint8_t*)strings + 0x4C);
    if (!IsReadablePtr(dialogueMenu, sizeof(BSFixedString)) || !dialogueMenu->data)
        return false;

    typedef bool(__thiscall* FnIsMenuOpen)(void*, const BSFixedString&);
    FnIsMenuOpen fn = (FnIsMenuOpen)0x00A5CE90;
    return fn(manager, *dialogueMenu);
}

static UInt32 GetPlayerRaceFormIdLE()
{
    PlayerCharacter* pc = GetPlayer();
    if (!pc)
        return 0;

    // Actor::race is +0x130 in the bundled LE libSkyrim layout.
    void** raceSlot = (void**)((uint8_t*)pc + 0x130);
    if (!IsReadablePtr(raceSlot, sizeof(void*)) || !*raceSlot)
        return 0;

    UInt32* formId = (UInt32*)((uint8_t*)(*raceSlot) + kTESForm_FormId_Off);
    return IsReadablePtr(formId, sizeof(UInt32)) ? *formId : 0;
}

static bool GetPlayerBeastFormLE(bool* vampireLordOut = nullptr)
{
    if (vampireLordOut) *vampireLordOut = false;
    const UInt32 formId = GetPlayerRaceFormIdLE();
    const UInt32 localId = formId & 0x00FFFFFFu;

    // WerewolfBeastRace = 000CDD84. DLC1VampireBeastRace local id = 00283A;
    // compare the DLC race by local id because Dawnguard's load index is not fixed.
    if (localId == 0x000CDD84u)
        return true;
    if (localId == 0x0000283Au)
    {
        if (vampireLordOut) *vampireLordOut = true;
        return true;
    }
    return false;
}

static bool EnhancedCameraBeastFirstPersonPolicyEnabled()
{
    bool vampireLord = false;
    if (!GetPlayerBeastFormLE(&vampireLord))
        return false;

    // Use Enhanced Camera's own 1.4 INI policy instead of inventing a parallel setting.
    // Values are refreshed with module detection, not read from disk on hot paths.
    return vampireLord ? gEnhancedCameraIniVampireLordFirstPerson
                       : gEnhancedCameraIniWerewolfFirstPerson;
}

static bool IsEnhancedCameraFakeFirstPersonActive()
{
    if (!gEnhancedCameraPresent || !gEnhancedCameraV14StateMapped ||
        !gEnhancedCameraEffectiveFirstPerson)
        return false;

    if (!IsReadablePtr(gEnhancedCameraEffectiveFirstPerson, sizeof(UInt32)))
        return false;

    // Engine first person is already handled by Coeus' normal camera gate.
    // We care specifically about EC's effective-first-person bit while Skyrim
    // still exposes a 3P/special camera state.
    return !IsFirstPersonNow() && (*gEnhancedCameraEffectiveFirstPerson != 0u);
}

static bool IsConversationCameraOwnershipActive()
{
    if (!gCameraCompatEnabled || !gConversationCameraCompatEnabled)
    {
        gConversationCameraReleaseUntilMs = 0;
        return false;
    }

    RefreshCameraCompatibilityModules(false);
    const bool cameraModPresent = gAlternateConversationCameraPresent || gFaceToFaceConversationPresent;
    if (!cameraModPresent && !gConversationCameraYieldAnyDialogue)
    {
        gConversationCameraReleaseUntilMs = 0;
        return false;
    }

    const DWORD now = GetTickCount();
    if (IsDialogueMenuOpenLE())
    {
        gConversationCameraReleaseUntilMs = now + gConversationCameraReleaseMs;
        return true;
    }

    // Give ACC/F2F a short tail to finish their own camera return before Coeus
    // reacquires LM. Re-entry then seeds from the visible camera, never a snapshot.
    return now < gConversationCameraReleaseUntilMs;
}

static CameraCompatYieldReason GetCameraCompatibilityYieldReason()
{
    if (!gCameraCompatEnabled)
        return kCameraCompat_None;

    // This function is consulted by movement, TPS, yaw and TK Dodge in the same
    // frame. Cache the ownership decision briefly so Dialogue Menu checks and
    // race reads do not multiply across hot paths.
    static CameraCompatYieldReason sCachedReason = kCameraCompat_None;
    const DWORD now = GetTickCount();
    if (now < gCameraCompatDecisionUntilMs)
        return sCachedReason;
    gCameraCompatDecisionUntilMs = now + 8;

    RefreshCameraCompatibilityModules(false);

    if (IsConversationCameraOwnershipActive())
        sCachedReason = kCameraCompat_Dialogue;
    else if (gEnhancedCameraCompatEnabled && gEnhancedCameraBeastFormYield &&
        gEnhancedCameraPresent && EnhancedCameraBeastFirstPersonPolicyEnabled() &&
        IsEnhancedCameraFakeFirstPersonActive())
    {
        // Enhanced Camera uses hybrid/fake first person for beast forms while
        // Skyrim may still report a third-person state. The exact EC 1.4 internal
        // POV bit keeps real third-person beast gameplay untouched. Horse remains
        // in the separate Horse Aim pass.
        sCachedReason = kCameraCompat_EnhancedCameraBeast;
    }
    else
        sCachedReason = kCameraCompat_None;

    return sCachedReason;
}

static bool ShouldYieldCameraCompatibility(const char* where, CameraCompatYieldReason* reasonOut = nullptr)
{
    const CameraCompatYieldReason reason = GetCameraCompatibilityYieldReason();
    if (reasonOut) *reasonOut = reason;

    if (reason != gCameraCompatLastReason)
    {
        if (gCameraCompatVerbose || gVerbose)
            Log("CAMERA OWNER: %s -> %s at %s",
                CameraCompatReasonName(gCameraCompatLastReason),
                CameraCompatReasonName(reason),
                where ? where : "?");
        gCameraCompatLastReason = reason;
    }
    return reason != kCameraCompat_None;
}

enum LMWeaponPhase
{
    kLMWeapon_Sheathed = 0,
    kLMWeapon_Transition,
    kLMWeapon_Unsheathed
};

static const char* DescribeLMWeaponPhase(LMWeaponPhase phase)
{
    switch (phase)
    {
    case kLMWeapon_Sheathed: return "Sheathed";
    case kLMWeapon_Transition: return "Transition";
    case kLMWeapon_Unsheathed: return "Unsheathed";
    default: return "Unknown";
    }
}

static UInt32 gWeaponTransitionDisableUntilMs = 0;

static inline LMWeaponPhase LMWeaponPhaseFromState(UInt32 weaponState)
{
    if (weaponState == 0u)
        return kLMWeapon_Sheathed;
    if (weaponState >= 3u)
        return kLMWeapon_Unsheathed;
    return kLMWeapon_Transition;
}

static inline LMWeaponPhase GetCurrentLMWeaponPhase()
{
    PlayerCharacter* pc = GetPlayer();
    if (!pc)
        return kLMWeapon_Sheathed;
    return LMWeaponPhaseFromState(GetActorWeaponState(pc));
}

static inline bool IsThirdPersonModeEnabledForPhase(LMWeaponPhase phase)
{
    switch (phase)
    {
    case kLMWeapon_Sheathed:
        return gEnableSheathed;
    case kLMWeapon_Unsheathed:
        return gEnableUnsheathed;
    case kLMWeapon_Transition:
        // TDM parity: drawing/sheathing does not stop free-camera ownership when
        // both stable weapon modes use Legendary Movement. Keeping LM alive here
        // prevents the old snapshot -> freeRotation off/zero -> vanilla recenter ->
        // snapshot restore visual jump.
        return gEnableSheathed && gEnableUnsheathed;
    default:
        return false;
    }
}

static inline bool IsCurrentThirdPersonModeEnabledForLM(LMWeaponPhase* outPhase = nullptr)
{
    const LMWeaponPhase phase = GetCurrentLMWeaponPhase();
    if (outPhase)
        *outPhase = phase;
    return IsThirdPersonModeEnabledForPhase(phase);
}

static inline bool ShouldDisableForWeaponTransitionSampled(LMWeaponPhase phase)
{
    // TDM parity: when both sheathed and unsheathed modes are enabled, weapon
    // draw/sheath is not an ownership boundary. Do not arm the transition-disable
    // buffer, because that path snapshots freeRotation, disables/zeros it, lets
    // vanilla recenter, then restores the stale snapshot (the visible camera snap).
    if (gEnableSheathed && gEnableUnsheathed)
    {
        gWeaponTransitionDisableUntilMs = 0;
        return false;
    }

    const UInt32 now = GetTickCount();
    if (phase == kLMWeapon_Transition)
    {
        gWeaponTransitionDisableUntilMs = now + gWeaponTransitionReleaseMs;
        return true;
    }

    return now < gWeaponTransitionDisableUntilMs;
}

static inline bool ShouldDisableForWeaponTransition(LMWeaponPhase* outPhase = nullptr)
{
    const LMWeaponPhase phase = GetCurrentLMWeaponPhase();
    if (outPhase)
        *outPhase = phase;
    return ShouldDisableForWeaponTransitionSampled(phase);
}

static inline bool IsThisThirdPersonStateEnabled(void* state)
{
    (void)state;
    return IsCurrentThirdPersonModeEnabledForLM(nullptr);
}

static inline bool IsThirdPersonNow()
{
    CameraStateSnapshot camera;
    return SampleCameraStateSnapshot(camera) && camera.thirdPerson;
}

static inline bool WantLegendaryMovementForThirdPersonStateSampled(
    void* state, bool archeryDisableBuffered, LMWeaponPhase phase)
{
    if (!state) return false;
    if (!gLMEnabled || gForceDisableLM || !gDecoupleCam) return false;
    if (ShouldExternalLockOnDisableLM("TPSState")) return false;
    if (ShouldYieldCameraCompatibility("TPSState")) return false;

    const bool transitionDisableBuffered = ShouldDisableForWeaponTransitionSampled(phase);
    if (transitionDisableBuffered) return false;
    if (!IsThirdPersonModeEnabledForPhase(phase)) return false;
    if (archeryDisableBuffered) return false;
    return true;
}

static inline bool WantLegendaryMovementForThirdPersonState(void* state, bool archeryDisableBuffered)
{
    return WantLegendaryMovementForThirdPersonStateSampled(
        state, archeryDisableBuffered, GetCurrentLMWeaponPhase());
}

static inline bool WantLegendaryMovementForCurrentCamera(bool archeryDisableBuffered)
{
    CameraStateSnapshot camera;
    if (!SampleCameraStateSnapshot(camera) || !camera.thirdPerson)
        return false;
    return WantLegendaryMovementForThirdPersonState(camera.current, archeryDisableBuffered);
}

static inline bool IsCameraTransitionNow()
{
    CameraStateSnapshot camera;
    return SampleCameraStateSnapshot(camera) && camera.transition;
}

static inline bool IsHorseCameraNow()
{
    CameraStateSnapshot camera;
    return SampleCameraStateSnapshot(camera) && camera.horse;
}

static const char* DescribeCameraState(void* state)
{
    void* cam = GetPlayerCameraRaw();
    if (!cam || !state) return "None";

    void* fp = GetCameraStateByIndexRaw(cam, kCameraState_FirstPerson);
    void* tp1 = GetCameraStateByIndexRaw(cam, kCameraState_ThirdPerson1);
    void* tp2 = GetCameraStateByIndexRaw(cam, kCameraState_ThirdPerson2);
    void* horse = GetCameraStateByIndexRaw(cam, kCameraState_Horse);
    void* trans = GetCameraStateByIndexRaw(cam, kCameraState_Transition);

    if (state == fp) return "FirstPerson";
    if (state == tp1) return "ThirdPerson1";
    if (state == tp2) return "ThirdPerson2";
    if (state == horse) return "Horse";
    if (state == trans) return "Transition";
    return "Other";
}


static inline bool IsTPSFresh()
{
    DWORD now = GetTickCount();
    return gLastTPS != nullptr && (now - gLastTPSSeenMs) < 250;
}

static inline float* TPS_FreeRotX(void* tps) { return (float*)((uint8_t*)tps + gTPS_FreeRotX_Off); }
static inline float* TPS_FreeRotY(void* tps) { return (float*)((uint8_t*)tps + gTPS_FreeRotY_Off); }

static inline bool* TPS_FreeRotEnabledBool(void* tps)
{
    return (bool*)((uint8_t*)tps + gTPS_FreeRotEnabled_Off);
}

struct TPSValidationCache
{
    void* tps;
    uint32_t offX;
    uint32_t offY;
    uint32_t offEnabled;
};

static TPSValidationCache gTPSValidationCache = { nullptr, 0, 0, 0 };

static inline bool EnsureTPSPointersReadable(void* tps)
{
    if (!tps) return false;
    if (gTPSValidationCache.tps == tps &&
        gTPSValidationCache.offX == gTPS_FreeRotX_Off &&
        gTPSValidationCache.offY == gTPS_FreeRotY_Off &&
        gTPSValidationCache.offEnabled == gTPS_FreeRotEnabled_Off)
        return true;

    // PERF1: ThirdPersonState is engine-owned and persistent. Validate the
    // configured fields once for each state/offset set instead of issuing
    // VirtualQuery from every camera/yaw/swim helper.
    if (!IsReadablePtr(TPS_FreeRotX(tps), sizeof(float)) ||
        !IsReadablePtr(TPS_FreeRotY(tps), sizeof(float)) ||
        !IsReadablePtr(TPS_FreeRotEnabledBool(tps), sizeof(bool)) ||
        !IsReadablePtr((uint8_t*)tps + 0x7C, sizeof(uint32_t)))
        return false;

    gTPSValidationCache.tps = tps;
    gTPSValidationCache.offX = gTPS_FreeRotX_Off;
    gTPSValidationCache.offY = gTPS_FreeRotY_Off;
    gTPSValidationCache.offEnabled = gTPS_FreeRotEnabled_Off;
    return true;
}

static inline void SetFreeRotEnabled(void* tps, bool v)
{
    if (!EnsureTPSPointersReadable(tps)) return;

    uint32_t* flags = (uint32_t*)((uint8_t*)tps + 0x7C);
    const uint32_t oldFlags = *flags;
    const uint32_t newFlags = v ? (oldFlags | 0x20u) : (oldFlags & ~0x20u);
    if (newFlags != oldFlags)
        *flags = newFlags;

    bool* enabled = TPS_FreeRotEnabledBool(tps);
    if (*enabled != v)
        *enabled = v;
}

static inline void ZeroFreeRotNow(void* tps)
{
    if (!EnsureTPSPointersReadable(tps)) return;
    *TPS_FreeRotX(tps) = 0.0f;
    *TPS_FreeRotY(tps) = 0.0f;
}

// ---------------------------- Lock-on core ----------------------------
typedef void(*FnCreateRefHandleByREFR)(UInt32* refHandleOut, TESObjectREFR* refr);
typedef bool(*FnLookupREFRByHandle)(UInt32* refHandle, TESObjectREFR** refrOut);
typedef void* (*FnRuntimeDynamicCast)(void* srcObj, UInt32 arg1, const void* fromType, const void* toType, UInt32 arg4);

struct RawTArrayRef
{
    void** entries;
    UInt32 capacity;
    UInt32 count;
};

static void SyncLegendaryMovementStateAfterToggle(bool logReason, const char* reason);
static bool   gLockOnActive = false;
static UInt32 gLockOnTargetHandle = 0;
static UInt32 gLastLockOnTickMs = 0;

static inline void ZeroFreeRotIfWanted(void* tps)
{
    if (!gZeroFreeRotOnEnable || !EnsureTPSPointersReadable(tps)) return;
    *TPS_FreeRotX(tps) = 0.0f;
    *TPS_FreeRotY(tps) = 0.0f;
}

static void ResetLegendaryMovementTemporalState();
static const char* DescribeCameraState(void* state);
static void SyncLegendaryMovementStateAfterToggle(bool logReason, const char* reason);
static void RearmLegendaryMovementForCurrentCamera();
static void SaveLMFreeRotSnapshot(void* tps, const char* reason);
static void RestoreLMFreeRotSnapshot(void* tps, const char* reason);
static inline PlayerCharacter* GetPlayer();
static inline float GetActorYaw(PlayerCharacter* pc);
static inline uint32_t GetActorWeaponState(PlayerCharacter* pc);
static inline bool IsWeaponSheathedNow(PlayerCharacter* pc);
static inline bool ShouldDisableForAim();
static inline bool IsVanillaAimNow(bool archeryAimNow, bool magicAimNow);
static inline bool ShouldCharacterFollowCameraForVanillaAim(bool archeryAimNow, bool magicAimNow);
static void ApplyVanillaAimEntryFollowPolicy(void* tps, bool archeryAimNow, bool magicAimNow);
static bool UpdateLockOnSoftLookX(void* tps);
static void BeginPOVHoldTransition();
static void EndPOVHoldTransition();
static bool HookPOVStateProcessButtons();

// ---------------------------- Real TogglePOV handler hook (LE) ----------------------------
static uint32_t gTogglePOVHandlerVtblRVA = 0x00CD4574;

using FnButtonProc = void(__thiscall*)(void*, ButtonEvent*, void*);

static void* gOrigTogglePOV_ProcessButton = nullptr;
static bool  gPOVShortWindowOpen = false;

// ---------------------------- TogglePOV / Zoom gate ----------------------------
static bool   gPOVWasDown = false;
static bool   gPOVRegisteredSink = false;
static bool   gJumpHeld = false;
static bool   gSneakHeld = false;
static bool   gForwardHeld = false;
static bool   gBackHeld = false;
static bool   gLeftHeld = false;
static bool   gRightHeld = false;
static bool   gLeftAttackHeld = false;
static bool   gRightAttackHeld = false;
static bool   gDualAttackHeld = false;
static float  gAnalogMoveX = 0.0f;
static float  gAnalogMoveY = 0.0f;
static void* gLastMoveData = nullptr;
static UInt32 gPOVLastDeviceType = kDeviceType_Gamepad;

static bool   gPOVHoldLatched = false;
static bool   gPOVRecovering = false;
static UInt32 gPOVRecoverBlockUntilMs = 0;
static bool   gNeedRestoreSavedFreeRot = false;
static bool   gHaveSavedFreeRot = false;
static float  gSavedFreeRotX = 0.0f;
static float  gSavedFreeRotY = 0.0f;

static bool   gNeedRestoreLMFreeRot = false;
static bool   gHaveSavedLMFreeRot = false;
static float  gSavedLMFreeRotX = 0.0f;
static float  gSavedLMFreeRotY = 0.0f;

static bool   gWasArcheryAimLastFrame = false;
static bool   gWasMagicAimLastFrame = false;
static bool   gWasVanillaAimLastFrame = false;
static bool   gLastWeaponWasSheathedForSave = true;
static UInt32 gArcheryAimDisableUntilMs = 0;
static UInt32 gMagicAimDisableUntilMs = 0;
static bool   gManagerLMWasActive = false;
static bool   gNeedOneShotOriginalTPSRearm = true;

static inline float POVEvent_HeldDuration(const ButtonEvent* e) { return e ? e->timer : 0.0f; }
static inline float POVHoldThresholdSec() { return (float)gPOVHoldThresholdMs * (1.0f / 1000.0f); }

static inline bool POVEvent_UsesThisSwitch(const ButtonEvent* e)
{
    if (!e || !gEnablePOVZoomGate) return false;
    if (gPOVGateGamepadOnly) return e->deviceType == kDeviceType_Gamepad;
    return true;
}

static inline bool POVEvent_IsTogglePOV(ButtonEvent* e)
{
    if (!e || !e->IsIDEvent()) return false;
    InputStringHolder* strings = InputStringHolder::GetSingleton();
    if (!strings || !strings->togglePOV.data) return false;
    BSFixedString* control = e->GetControlID();
    return control && control->data && _stricmp(control->data, strings->togglePOV.data) == 0;
}

static inline FnCreateRefHandleByREFR GetCreateRefHandleByREFR()
{
    uintptr_t base = 0;
    if (!GetExeBase(base)) return nullptr;
    return (FnCreateRefHandleByREFR)(base + gCreateRefHandleByREFR_RVA);
}

static inline FnLookupREFRByHandle GetLookupREFRByHandle()
{
    uintptr_t base = 0;
    if (!GetExeBase(base)) return nullptr;
    return (FnLookupREFRByHandle)(base + gLookupREFRByHandle_RVA);
}

static inline FnRuntimeDynamicCast GetRuntimeDynamicCastFn()
{
    uintptr_t base = 0;
    if (!GetExeBase(base)) return nullptr;
    return (FnRuntimeDynamicCast)(base + gRuntimeDynamicCast_RVA);
}

static inline const void* GetRTTI_TESObjectREFR()
{
    uintptr_t base = 0;
    if (!GetExeBase(base)) return nullptr;
    return (const void*)(base + gRTTI_TESObjectREFR_RVA);
}

static inline const void* GetRTTI_Actor()
{
    uintptr_t base = 0;
    if (!GetExeBase(base)) return nullptr;
    return (const void*)(base + gRTTI_Actor_RVA);
}

static inline UInt32 GetFormIDRaw(const void* form)
{
    const UInt32* p = (const UInt32*)((const uint8_t*)form + 0x0C);
    return (form && IsReadablePtr(p, sizeof(UInt32))) ? *p : 0;
}

static inline bool IsLikelyGameObjectPtr(const void* p, size_t minReadableBytes)
{
    if (!p) return false;
    if (!IsReadablePtr(p, minReadableBytes)) return false;

    void* const* pVtbl = (void* const*)p;
    if (!IsReadablePtr(pVtbl, sizeof(void*))) return false;
    if (!*pVtbl) return false;
    if (!IsReadablePtr(*pVtbl, sizeof(void*) * 2)) return false;
    return true;
}

static inline NiPoint3 GetRefPosRaw(const void* refr)
{
    NiPoint3 out{ 0.0f, 0.0f, 0.0f };
    const NiPoint3* p = (const NiPoint3*)((const uint8_t*)refr + 0x34);
    if (refr && IsReadablePtr(p, sizeof(NiPoint3)))
        out = *p;
    return out;
}

static inline TESObjectCELL* GetRefParentCellRaw(const void* refr)
{
    TESObjectCELL* const* p = (TESObjectCELL* const*)((const uint8_t*)refr + 0x40);
    return (refr && IsReadablePtr(p, sizeof(TESObjectCELL*))) ? *p : nullptr;
}

static inline bool HasReadableRefCore(const void* refr)
{
    if (!IsLikelyGameObjectPtr(refr, 0x44))
        return false;

    const NiPoint3* pPos = (const NiPoint3*)((const uint8_t*)refr + 0x34);
    TESObjectCELL* const* pCell = (TESObjectCELL* const*)((const uint8_t*)refr + 0x40);
    if (!IsReadablePtr(pPos, sizeof(NiPoint3)))
        return false;
    if (!IsReadablePtr(pCell, sizeof(TESObjectCELL*)))
        return false;
    return true;
}

static inline float Distance3D(const NiPoint3& a, const NiPoint3& b)
{
    const float dx = a.x - b.x;
    const float dy = a.y - b.y;
    const float dz = a.z - b.z;
    return sqrtf(dx * dx + dy * dy + dz * dz);
}

static inline Actor* CastRefrToActor(TESObjectREFR* refr)
{
    if (!refr) return nullptr;

    FnRuntimeDynamicCast fn = GetRuntimeDynamicCastFn();
    const void* fromType = GetRTTI_TESObjectREFR();
    const void* toType = GetRTTI_Actor();
    if (!fn || !fromType || !toType) return nullptr;

    return (Actor*)fn((void*)refr, 0, fromType, toType, 0);
}

static inline TESObjectREFR* ResolveRefrHandle(UInt32 handle)
{
    if (handle == 0)
        return nullptr;

    FnLookupREFRByHandle fn = GetLookupREFRByHandle();
    if (!fn)
        return nullptr;

    TESObjectREFR* out = nullptr;
    UInt32 tmp = handle;
    if (!fn(&tmp, &out))
        return nullptr;
    return out;
}

static inline UInt32 CreateHandleForRefr(TESObjectREFR* refr)
{
    if (!refr)
        return 0;

    FnCreateRefHandleByREFR fn = GetCreateRefHandleByREFR();
    if (!fn)
        return 0;

    UInt32 handle = 0;
    fn(&handle, refr);
    return handle;
}

static TESObjectREFR* GetCrosshairRefrRaw()
{
    if (!gLockOnPreferCrosshair)
        return nullptr;

    uintptr_t base = 0;
    if (!GetExeBase(base))
        return nullptr;

    LockOnCrosshairRefHandleHolder** ppHolder = (LockOnCrosshairRefHandleHolder**)(base + gCrosshairRefHandleHolderRVA);
    if (!IsReadablePtr(ppHolder, sizeof(void*)) || !*ppHolder)
        return nullptr;

    LockOnCrosshairRefHandleHolder* holder = *ppHolder;
    if (!IsReadablePtr(holder, sizeof(LockOnCrosshairRefHandleHolder)))
        return nullptr;

    return ResolveRefrHandle(holder->crosshairRefHandle);
}

static bool IsLockOnCandidateValid(Actor* actor)
{
    if (!actor)
        return false;

    PlayerCharacter* player = GetPlayer();
    if (!player)
        return false;

    if (!HasReadableRefCore(player))
        return false;
    if (!HasReadableRefCore(actor))
        return false;

    if ((void*)actor == (void*)player)
        return false;

    TESObjectCELL* playerCell = GetRefParentCellRaw(player);
    TESObjectCELL* actorCell = GetRefParentCellRaw(actor);
    if (!playerCell || !actorCell)
        return false;
    if (playerCell != actorCell)
        return false;

    NiPoint3 playerPos = GetRefPosRaw(player);
    NiPoint3 actorPos = GetRefPosRaw(actor);
    const float dist = Distance3D(playerPos, actorPos);
    if (!IsFinite(dist))
        return false;
    if (dist < 8.0f)
        return false;
    return dist <= gLockOnMaxDistance;
}

static bool ResolveValidLockOnTarget(UInt32 handle, TESObjectREFR** refrOut, Actor** actorOut)
{
    if (refrOut) *refrOut = nullptr;
    if (actorOut) *actorOut = nullptr;
    if (handle == 0)
        return false;

    TESObjectREFR* refr = ResolveRefrHandle(handle);
    if (!HasReadableRefCore(refr))
        return false;

    Actor* actor = CastRefrToActor(refr);
    if (!actor)
        return false;
    if (!IsLockOnCandidateValid(actor))
        return false;

    if (refrOut) *refrOut = refr;
    if (actorOut) *actorOut = actor;
    return true;
}

static UInt32 FindNearestActorHandleInPlayerCell(bool skipCurrentTarget)
{
    PlayerCharacter* player = GetPlayer();
    if (!player)
        return 0;

    TESObjectCELL* cell = GetRefParentCellRaw(player);
    if (!cell)
        return 0;

    RawTArrayRef* objectList = (RawTArrayRef*)((uint8_t*)cell + 0x4C);
    if (!IsReadablePtr(objectList, sizeof(RawTArrayRef)))
        return 0;

    if (objectList->count == 0 || objectList->count > 8192 || !objectList->entries)
        return 0;

    if (!IsReadablePtr(objectList->entries, sizeof(void*) * objectList->count))
        return 0;

    const NiPoint3 playerPos = GetRefPosRaw(player);
    float bestDist = FLT_MAX;
    UInt32 bestHandle = 0;

    for (UInt32 i = 0; i < objectList->count; ++i)
    {
        TESObjectREFR* refr = (TESObjectREFR*)objectList->entries[i];
        if (!refr || refr == (TESObjectREFR*)player)
            continue;
        if (!HasReadableRefCore(refr))
            continue;

        Actor* actor = CastRefrToActor(refr);
        if (!IsLockOnCandidateValid(actor))
            continue;

        UInt32 handle = CreateHandleForRefr(refr);
        if (handle == 0)
            continue;

        if (skipCurrentTarget && handle == gLockOnTargetHandle)
            continue;

        const NiPoint3 actorPos = GetRefPosRaw(actor);
        const float dist = Distance3D(playerPos, actorPos);
        if (dist < bestDist)
        {
            bestDist = dist;
            bestHandle = handle;
        }
    }

    return bestHandle;
}

static UInt32 AcquireBestLockOnTargetHandle(bool skipCurrentTarget)
{
    if (TESObjectREFR* crosshair = GetCrosshairRefrRaw())
    {
        if (HasReadableRefCore(crosshair))
        {
            if (Actor* crosshairActor = CastRefrToActor(crosshair))
            {
                if (IsLockOnCandidateValid(crosshairActor))
                {
                    UInt32 handle = CreateHandleForRefr(crosshair);
                    if (handle != 0 && (!skipCurrentTarget || handle != gLockOnTargetHandle))
                        return handle;
                }
            }
        }
    }

    return FindNearestActorHandleInPlayerCell(skipCurrentTarget);
}

static void ClearLockOnState(const char* reason)
{
    const bool wasActive = gLockOnActive;

    if (gVerbose || wasActive)
        Log("LOCKON: OFF reason=%s handle=0x%08X", reason ? reason : "(null)", gLockOnTargetHandle);

    gLockOnActive = false;
    gLockOnTargetHandle = 0;
    gLastLockOnTickMs = 0;
}

static bool EnableLockOnToHandle(UInt32 handle, const char* reason)
{
    TESObjectREFR* refr = nullptr;
    Actor* actor = nullptr;
    if (!ResolveValidLockOnTarget(handle, &refr, &actor))
        return false;

    gLockOnTargetHandle = handle;
    gLockOnActive = true;
    gLastLockOnTickMs = 0;

    Log("LOCKON: ON reason=%s handle=0x%08X ptr=%p actor=%p",
        reason ? reason : "(null)",
        gLockOnTargetHandle,
        refr,
        actor);
    return true;
}

static void ToggleLockOnFromPOVShortTap()
{
    if (!gEnableLockOn)
        return;

    if (!IsThirdPersonNow() || IsHorseCameraNow() || IsFirstPersonNow())
    {
        Log("LOCKON: ignored POV short tap because camera state is not on-foot third person");
        return;
    }

    if (gLockOnActive)
    {
        ClearLockOnState("TogglePOVShortTapOff");
        return;
    }

    UInt32 handle = AcquireBestLockOnTargetHandle(false);
    if (!EnableLockOnToHandle(handle, "TogglePOVShortTapOn"))
        Log("LOCKON: no valid target found from TogglePOV short tap");
}

static bool UpdateLockOnSoftLookX(void* tps)
{
    if (!gEnableLockOn || !gLockOnActive)
        return false;

    if (!tps)
    {
        ClearLockOnState("NoTPS");
        return false;
    }

    PlayerCharacter* player = GetPlayer();
    if (!player)
    {
        ClearLockOnState("NoPlayer");
        return false;
    }

    TESObjectREFR* refr = nullptr;
    Actor* actor = nullptr;
    if (!ResolveValidLockOnTarget(gLockOnTargetHandle, &refr, &actor))
    {
        ClearLockOnState("TargetInvalid");
        return false;
    }

    float* frx = TPS_FreeRotX(tps);
    if (!IsReadablePtr(frx, sizeof(float)))
        return false;

    NiPoint3 playerPos = GetRefPosRaw(player);
    NiPoint3 targetPos = GetRefPosRaw(actor);
    playerPos.z += gLockOnPlayerZOffset;
    targetPos.z += gLockOnTargetZOffset;

    const float dx = targetPos.x - playerPos.x;
    const float dy = targetPos.y - playerPos.y;
    const float dist = sqrtf(dx * dx + dy * dy);
    if (!IsFinite(dist) || dist > gLockOnMaxDistance || dist < 0.001f)
    {
        ClearLockOnState("TargetOutOfRange");
        return false;
    }

    const float desiredYaw = WrapTwoPi(atan2f(dx, dy));
    const float currentActorYaw = GetActorYaw(player);
    const float currentFreeRotX = *frx;

    DWORD now = GetTickCount();
    float dt = 0.016f;
    if (gLastLockOnTickMs != 0)
    {
        DWORD dms = now - gLastLockOnTickMs;
        if (dms < 250)
            dt = (float)dms / 1000.0f;
    }
    gLastLockOnTickMs = now;

    const float maxFacingStep = (gLockOnFacingYawAdjustDegPerSec * 3.14159265358979323846f / 180.0f) * dt;
    float actorDelta = WrapPi(desiredYaw - currentActorYaw);
    if (actorDelta > maxFacingStep) actorDelta = maxFacingStep;
    if (actorDelta < -maxFacingStep) actorDelta = -maxFacingStep;
    const float newActorYaw = WrapTwoPi(currentActorYaw + actorDelta);
    SetActorYaw(player, newActorYaw);

    const float desiredFreeRotX = WrapPi(desiredYaw - newActorYaw);
    const float maxCameraStep = (gLockOnCameraYawAdjustDegPerSec * 3.14159265358979323846f / 180.0f) * dt;
    float cameraDelta = WrapPi(desiredFreeRotX - currentFreeRotX);
    if (cameraDelta > maxCameraStep) cameraDelta = maxCameraStep;
    if (cameraDelta < -maxCameraStep) cameraDelta = -maxCameraStep;

    *frx = WrapPi(currentFreeRotX + cameraDelta);

    if (gVerbose)
        Log("LOCKON SOFT: handle=0x%08X actorYaw=%.3f->%.3f freeRotX=%.3f->%.3f desiredYaw=%.3f desiredFreeRot=%.3f planar=%.1f ptr=%p",
            gLockOnTargetHandle, currentActorYaw, newActorYaw, currentFreeRotX, *frx, desiredYaw, desiredFreeRotX, dist, refr);

    return true;
}

static inline void OnPOVShortTapLockOnTrigger()
{
    // Coeus owns Skyrim's TogglePOV short-tap/hold discrimination. The external
    // LockOn DLL owns the actual target state. Bridge the short tap into LockOn's
    // canonical toggle so on-foot and HorseCamera use exactly the same gateway.
    if (!TryBindExternalLockOn(false) || !gExternalLockOn_ToggleFromPOV)
    {
        if (gVerbose)
            Log("LOCKON BRIDGE: TogglePOV short tap has no external toggle export");
        return;
    }

    const bool activeAfterToggle = gExternalLockOn_ToggleFromPOV();
    if (gVerbose)
        Log("LOCKON BRIDGE: TogglePOV short tap -> external LockOn active=%d target=0x%08X horse=%d",
            activeAfterToggle ? 1 : 0, GetExternalLockOnTargetHandle(), IsHorseCameraNow() ? 1 : 0);
}

static inline bool IsMiddleMouseLockOnDown(const ButtonEvent* btn)
{
    (void)btn;
    // Mouse 3 handling in Coeus is retired. Future mouse-wheel-click support belongs to external Lock On.
    return false;
}

static inline void ToggleLockOnFromMouseMiddle()
{
    if (!gEnableLockOn)
        return;
    if (!IsThirdPersonNow() || IsHorseCameraNow() || IsFirstPersonNow())
    {
        Log("LOCKON: ignored middle mouse because camera state is not on-foot third person");
        return;
    }
    if (gLockOnActive)
    {
        ClearLockOnState("MiddleMouseOff");
        return;
    }
    UInt32 handle = AcquireBestLockOnTargetHandle(false);
    if (!EnableLockOnToHandle(handle, "MiddleMouseOn"))
        Log("LOCKON: no valid target found from middle mouse");
}

static void __fastcall Hook_TogglePOV_ProcessButton(void* self, void*, ButtonEvent* e, void* data)
{
    HookPOVStateProcessButtons();
    auto orig = (FnButtonProc)gOrigTogglePOV_ProcessButton;

    if (!e || !POVEvent_UsesThisSwitch(e) || !POVEvent_IsTogglePOV(e))
    {
        if (orig) orig(self, e, data);
        return;
    }

    gPOVLastDeviceType = e->deviceType;

    const bool isDownNow  = (e->flags != 0);
    const bool isDownEdge = isDownNow && !gPOVWasDown;
    const bool isUpEdge   = !isDownNow && gPOVWasDown;
    const float held      = POVEvent_HeldDuration(e);
    const float thres     = POVHoldThresholdSec();

    if (held < thres)
    {
        if (isDownEdge)
        {
            gPOVShortWindowOpen = true;
            if (gVerbose)
                Log("POV REAL DOWN(short-window): deviceType=%u keyMask=0x%X held=%.3f", e->deviceType, e->keyMask, held);
        }

        if (isUpEdge)
        {
            if (gPOVShortWindowOpen)
            {
                if (gVerbose)
                    Log("POV REAL short UP: held=%.3f => lock-on trigger", held);
                OnPOVShortTapLockOnTrigger();
            }

            gPOVShortWindowOpen = false;
        }

        gPOVWasDown = isDownNow;
        return;
    }

    if (gPOVShortWindowOpen)
    {
        gPOVShortWindowOpen = false;

        if (!gPOVHoldLatched)
            BeginPOVHoldTransition();

        e->timer = 0.0f;

        if (gVerbose)
            Log("POV REAL: threshold crossed held=%.3f => vanilla handoff", held);
    }

    if (orig)
        orig(self, e, data);

    if (isUpEdge && gPOVHoldLatched)
        EndPOVHoldTransition();

    gPOVWasDown = isDownNow;
}

static bool HookTogglePOVHandler()
{
    uintptr_t base = 0;
    if (!GetExeBase(base)) return false;

    void** povV = (void**)(base + gTogglePOVHandlerVtblRVA);
    if (!IsReadablePtr(povV, sizeof(void*) * 8)) return false;

    bool ok = PatchVFunc(povV, 4, (void*)&Hook_TogglePOV_ProcessButton, &gOrigTogglePOV_ProcessButton);
    Log("POV handler hook OK=%d toggle=%p", ok ? 1 : 0, gOrigTogglePOV_ProcessButton);
    return ok;
}

static bool CoeusImGui_ShouldBlockGameInputNow();

// ---------------------------- TDM-style camera-state ProcessButton swallow ----------------------------
static void* gOrigFPState_ProcessButton = nullptr;
static void* gOrigTP1State_ProcessButton = nullptr;
static void* gOrigTP2State_ProcessButton = nullptr;
static void* gOrigHorseState_ProcessButton = nullptr;
static void** gFPStateInputVtbl = nullptr;
static void** gTP1StateInputVtbl = nullptr;
static void** gTP2StateInputVtbl = nullptr;
static void** gHorseStateInputVtbl = nullptr;
static bool   gPOVStateHooksInstalled = false;

static inline bool POVEvent_IsUpShortTap(ButtonEvent* e)
{
    if (!e) return false;
    if (!POVEvent_UsesThisSwitch(e)) return false;
    if (!POVEvent_IsTogglePOV(e)) return false;

    const bool isDownNow = (e->flags != 0);
    const float held = POVEvent_HeldDuration(e);
    return !isDownNow && held < POVHoldThresholdSec();
}

static inline void** GetSecondaryInputVTable(void* obj)
{
    if (!obj) return nullptr;

    void*** pVtbl = (void***)((uint8_t*)obj + 0x10);
    if (!IsReadablePtr(pVtbl, sizeof(void*)))
        return nullptr;

    void** vtbl = *pVtbl;
    if (!vtbl || !IsReadablePtr(vtbl, sizeof(void*) * 8))
        return nullptr;

    return vtbl;
}

static void __fastcall Hook_FPState_ProcessButton(void* self, void*, ButtonEvent* e, void* data)
{
    if (CoeusImGui_ShouldBlockGameInputNow())
    {
        if (gVerbose) Log("IMGUI block: FP camera-state ProcessButton swallowed");
        return;
    }

    if (POVEvent_IsUpShortTap(e))
    {
        if (gVerbose)
            Log("POV FP swallow: short release held=%.3f flags=0x%X", POVEvent_HeldDuration(e), e ? e->flags : 0);
        return;
    }

    auto orig = (FnButtonProc)gOrigFPState_ProcessButton;
    if (orig)
        orig(self, e, data);
}

static void __fastcall Hook_TPState_ProcessButton(void* self, void*, ButtonEvent* e, void* data)
{
    if (CoeusImGui_ShouldBlockGameInputNow())
    {
        if (gVerbose) Log("IMGUI block: TP camera-state ProcessButton swallowed");
        return;
    }

    if (POVEvent_IsUpShortTap(e))
    {
        if (gVerbose)
            Log("POV TP swallow: short release held=%.3f flags=0x%X self=%p", POVEvent_HeldDuration(e), e ? e->flags : 0, self);
        return;
    }

    void** selfVtbl = nullptr;
    if (self && IsReadablePtr(self, sizeof(void*)))
        selfVtbl = *(void***)self;

    FnButtonProc orig = nullptr;
    if (selfVtbl && selfVtbl == gTP2StateInputVtbl && gOrigTP2State_ProcessButton)
        orig = (FnButtonProc)gOrigTP2State_ProcessButton;
    else
        orig = (FnButtonProc)gOrigTP1State_ProcessButton;

    if (orig)
        orig(self, e, data);
}

static void __fastcall Hook_HorseState_ProcessButton(void* self, void*, ButtonEvent* e, void* data)
{
    if (CoeusImGui_ShouldBlockGameInputNow())
    {
        if (gVerbose) Log("IMGUI block: Horse camera-state ProcessButton swallowed");
        return;
    }

    // Match TDM HorseCameraState::ProcessButton semantics for POV lock-on:
    // the global TogglePOV handler owns the short tap, so HorseCamera must not
    // also treat the short release as its vanilla camera-reset action.
    if (POVEvent_IsUpShortTap(e))
    {
        if (gVerbose)
            Log("POV HORSE swallow: short release held=%.3f flags=0x%X", POVEvent_HeldDuration(e), e ? e->flags : 0);
        return;
    }

    auto orig = (FnButtonProc)gOrigHorseState_ProcessButton;
    if (orig)
        orig(self, e, data);
}

static bool HookPOVStateProcessButtons()
{
    if (gPOVStateHooksInstalled)
        return true;

    void* cam = GetPlayerCameraRaw();
    if (!cam)
        return false;

    void* fp = GetCameraStateByIndexRaw(cam, kCameraState_FirstPerson);
    void* tp1 = GetCameraStateByIndexRaw(cam, kCameraState_ThirdPerson1);
    void* tp2 = GetCameraStateByIndexRaw(cam, kCameraState_ThirdPerson2);
    void* horse = GetCameraStateByIndexRaw(cam, kCameraState_Horse);

    gFPStateInputVtbl = GetSecondaryInputVTable(fp);
    gTP1StateInputVtbl = GetSecondaryInputVTable(tp1);
    gTP2StateInputVtbl = GetSecondaryInputVTable(tp2);
    gHorseStateInputVtbl = GetSecondaryInputVTable(horse);

    bool okFP = false;
    bool okTP1 = false;
    bool okTP2 = false;
    bool okHorse = false;

    if (gFPStateInputVtbl)
        okFP = PatchVFunc(gFPStateInputVtbl, 4, (void*)&Hook_FPState_ProcessButton, &gOrigFPState_ProcessButton);

    if (gTP1StateInputVtbl)
        okTP1 = PatchVFunc(gTP1StateInputVtbl, 4, (void*)&Hook_TPState_ProcessButton, &gOrigTP1State_ProcessButton);

    if (gTP2StateInputVtbl && gTP2StateInputVtbl != gTP1StateInputVtbl)
        okTP2 = PatchVFunc(gTP2StateInputVtbl, 4, (void*)&Hook_TPState_ProcessButton, &gOrigTP2State_ProcessButton);
    else if (gTP2StateInputVtbl && gTP2StateInputVtbl == gTP1StateInputVtbl)
    {
        okTP2 = okTP1;
        gOrigTP2State_ProcessButton = gOrigTP1State_ProcessButton;
    }

    if (gHorseStateInputVtbl)
    {
        if (gHorseStateInputVtbl == gTP1StateInputVtbl)
        {
            okHorse = okTP1;
            gOrigHorseState_ProcessButton = gOrigTP1State_ProcessButton;
        }
        else if (gHorseStateInputVtbl == gTP2StateInputVtbl)
        {
            okHorse = okTP2;
            gOrigHorseState_ProcessButton = gOrigTP2State_ProcessButton;
        }
        else
        {
            okHorse = PatchVFunc(gHorseStateInputVtbl, 4, (void*)&Hook_HorseState_ProcessButton, &gOrigHorseState_ProcessButton);
        }
    }

    gPOVStateHooksInstalled = okFP || okTP1 || okTP2 || okHorse;

    if (gPOVStateHooksInstalled)
    {
        Log("POV state ProcessButton hooks installed: fpSec=%p tp1Sec=%p tp2Sec=%p horseSec=%p okFP=%d okTP1=%d okTP2=%d okHorse=%d origFP=%p origTP1=%p origTP2=%p origHorse=%p",
            gFPStateInputVtbl ? gFPStateInputVtbl[4] : nullptr,
            gTP1StateInputVtbl ? gTP1StateInputVtbl[4] : nullptr,
            gTP2StateInputVtbl ? gTP2StateInputVtbl[4] : nullptr,
            gHorseStateInputVtbl ? gHorseStateInputVtbl[4] : nullptr,
            okFP ? 1 : 0,
            okTP1 ? 1 : 0,
            okTP2 ? 1 : 0,
            okHorse ? 1 : 0,
            gOrigFPState_ProcessButton,
            gOrigTP1State_ProcessButton,
            gOrigTP2State_ProcessButton,
            gOrigHorseState_ProcessButton);
    }
    else if (gVerbose)
    {
        Log("POV state ProcessButton hooks pending: cam=%p fp=%p tp1=%p tp2=%p horse=%p fpSec=%p tp1Sec=%p tp2Sec=%p horseSec=%p",
            cam, fp, tp1, tp2, horse, gFPStateInputVtbl, gTP1StateInputVtbl, gTP2StateInputVtbl, gHorseStateInputVtbl);
    }

    return gPOVStateHooksInstalled;
}

static inline bool IsPOVGateHeldNow()
{
    return gPOVHoldLatched;
}

static void SaveCurrentTPSFreeRotIfFresh()
{
    if (!IsTPSFresh()) return;
    float* x = TPS_FreeRotX(gLastTPS);
    float* y = TPS_FreeRotY(gLastTPS);
    if (!EnsureTPSPointersReadable(gLastTPS)) return;
    if (!IsFinite(*x) || !IsFinite(*y)) return;

    gSavedFreeRotX = *x;
    gSavedFreeRotY = *y;
    gHaveSavedFreeRot = true;

    if (gVerbose)
        Log("Saved TPS freeRot before POV hold: (%.3f, %.3f)", gSavedFreeRotX, gSavedFreeRotY);
}

static void RestoreSavedTPSFreeRot(void* tps)
{
    if (!tps || !gHaveSavedFreeRot || !gRestoreSavedFreeRotAfterPOV) return;

    float* x = TPS_FreeRotX(tps);
    float* y = TPS_FreeRotY(tps);
    if (!EnsureTPSPointersReadable(tps)) return;

    if (IsFinite(gSavedFreeRotX)) *x = gSavedFreeRotX;
    if (IsFinite(gSavedFreeRotY)) *y = gSavedFreeRotY;

    if (gVerbose)
        Log("Restored TPS freeRot after POV recovery: (%.3f, %.3f)", gSavedFreeRotX, gSavedFreeRotY);
}

static void SaveLMFreeRotSnapshot(void* tps, const char* reason)
{
    if (!tps) return;

    float* x = TPS_FreeRotX(tps);
    float* y = TPS_FreeRotY(tps);
    if (!EnsureTPSPointersReadable(tps)) return;
    if (!IsFinite(*x) || !IsFinite(*y)) return;

    gSavedLMFreeRotX = *x;
    gSavedLMFreeRotY = *y;
    gHaveSavedLMFreeRot = true;
    gNeedRestoreLMFreeRot = true;

    if (gVerbose)
        Log("Saved LM freeRot snapshot: reason=%s values=(%.3f, %.3f)",
            reason ? reason : "(null)", gSavedLMFreeRotX, gSavedLMFreeRotY);
}

static void RestoreLMFreeRotSnapshot(void* tps, const char* reason)
{
    if (!tps) return;

    SetFreeRotEnabled(tps, true);

    float* x = TPS_FreeRotX(tps);
    float* y = TPS_FreeRotY(tps);
    if (!EnsureTPSPointersReadable(tps)) return;

    if (gHaveSavedLMFreeRot && IsFinite(gSavedLMFreeRotX) && IsFinite(gSavedLMFreeRotY))
    {
        *x = gSavedLMFreeRotX;
        *y = gSavedLMFreeRotY;

        if (gVerbose)
            Log("Restored LM freeRot snapshot: reason=%s values=(%.3f, %.3f)",
                reason ? reason : "(null)", gSavedLMFreeRotX, gSavedLMFreeRotY);
    }
    else if (gZeroFreeRotOnEnable)
    {
        ZeroFreeRotNow(tps);

        if (gVerbose)
            Log("Restored LM freeRot snapshot: reason=%s no saved snapshot -> zeroed by config",
                reason ? reason : "(null)");
    }

    gNeedRestoreLMFreeRot = false;
}

static void ClearLMFreeRotSnapshot(const char* reason)
{
    gHaveSavedLMFreeRot = false;
    gNeedRestoreLMFreeRot = false;
    gSavedLMFreeRotX = 0.0f;
    gSavedLMFreeRotY = 0.0f;

    if (gVerbose)
        Log("Cleared LM freeRot snapshot: reason=%s", reason ? reason : "(null)");
}

static void BeginPOVHoldTransition()
{
    gPOVHoldLatched = true;
    gPOVRecovering = true;
    gNeedRestoreSavedFreeRot = false;
    gPOVRecoverBlockUntilMs = GetTickCount() + gPOVRecoverBlockMs;
    SaveCurrentTPSFreeRotIfFresh();

    if (IsTPSFresh() && gLastTPS && gManagerLMWasActive)
        SaveLMFreeRotSnapshot(gLastTPS, "POVHoldBegin");

    SyncLegendaryMovementStateAfterToggle(true, "POVHoldBegin");
    if (gVerbose) Log("POV hold entered");
}

static void EndPOVHoldTransition()
{
    gPOVHoldLatched = false;
    gPOVRecovering = true;
    gNeedRestoreSavedFreeRot = gHaveSavedFreeRot && gRestoreSavedFreeRotAfterPOV;
    gPOVRecoverBlockUntilMs = GetTickCount() + gPOVRecoverBlockMs;

    SyncLegendaryMovementStateAfterToggle(true, "POVHoldEnd");
    if (gVerbose) Log("POV hold released -> recovery pending");
}

static inline void SetDigitalMoveState(const char* controlName, bool held, InputStringHolder* strings)
{
    if (!controlName || !strings) return;
    if (strings->forward.data && _stricmp(controlName, strings->forward.data) == 0) { gForwardHeld = held; return; }
    if (strings->back.data && _stricmp(controlName, strings->back.data) == 0) { gBackHeld = held; return; }
    if (strings->strafeLeft.data && _stricmp(controlName, strings->strafeLeft.data) == 0) { gLeftHeld = held; return; }
    if (strings->strafeRight.data && _stricmp(controlName, strings->strafeRight.data) == 0) { gRightHeld = held; return; }
    if (gSwimUseJumpUp && strings->jump.data && _stricmp(controlName, strings->jump.data) == 0) { gJumpHeld = held; return; }
    if (gSwimUseSneakDown && strings->sneak.data && _stricmp(controlName, strings->sneak.data) == 0) { gSneakHeld = held; return; }
}

static inline void NormalizeMove2D(float& x, float& y)
{
    float len = sqrtf(x * x + y * y);
    if (!IsFinite(len) || len < 0.0001f)
    {
        x = 0.0f;
        y = 0.0f;
        return;
    }

    if (len > 1.0f)
    {
        x /= len;
        y /= len;
    }
}

static inline void BuildCurrentMoveInput(float& outX, float& outY, bool* outUsedDigital = nullptr)
{
    outX = gAnalogMoveX;
    outY = gAnalogMoveY;

    if (outUsedDigital)
        *outUsedDigital = false;

    // TDM-style idea: prefer analog when active; otherwise rebuild the vector
    // from the currently held digital directions instead of trusting the last
    // single button event processed by vanilla.
    float amag = sqrtf(outX * outX + outY * outY);
    if (IsFinite(amag) && amag >= 0.001f)
        return;

    outX = 0.0f;
    outY = 0.0f;
    if (gLeftHeld) outX -= 1.0f;
    if (gRightHeld) outX += 1.0f;
    if (gBackHeld) outY -= 1.0f;
    if (gForwardHeld) outY += 1.0f;

    if (outUsedDigital)
        *outUsedDigital = (fabsf(outX) > 0.001f || fabsf(outY) > 0.001f);
}

static bool PatchTKPluginSamplerAxis0B(bool enable);
// Build 28A compile fix: native TK Dodge calls these helpers before their
// implementations later in this translation unit. Forward declarations only;
// runtime behavior is unchanged from Build 28.
static bool ComputeDesiredYawFromMoveInput(float& outYaw, float* outMag);
static bool ApplyTKDodgeYaw(float desiredYaw, bool snapNow, const char* reason);

static inline bool IsTKDodgePluginLoaded()
{
    if (GetModuleHandleA("tkplugin.dll") || GetModuleHandleA("TKPlugin.dll"))
    {
        if (!gTKDodgeModuleFoundLogged)
        {
            Log("TKDodgeCompat: tkplugin.dll detected");
            gTKDodgeModuleFoundLogged = true;
        }
        if (gTKDodgeCompatEnabled && gTKDodgePatchTKPluginSampler)
            PatchTKPluginSamplerAxis0B(true);
        return true;
    }

    if (!gTKDodgeModuleMissingLogged)
    {
        Log("TKDodgeCompat: tkplugin.dll not detected yet");
        gTKDodgeModuleMissingLogged = true;
    }
    return false;
}

// --- F5 native TK Dodge runtime -------------------------------------------------
// Verified LE contracts used here:
// - TESDataHandler singleton pointer: 0x012E2CB8; modList +0x694, loadedModCount +0x69C,
//   loadedMods +0x6A0; TESFile::name +0x20.
// - TESObjectREFR/Actor IAnimationGraphManagerHolder subobject: +0x20.
// - IAnimationGraphManagerHolder::SendAnimationEvent: 0x0064F7D0.
// - IAnimationGraphManagerHolder::GetAnimationVariableBool: 0x00650C20.
// - IAnimationGraphManagerHolder::SetAnimationVariableInt: 0x00650C80.
// - BSFixedString ctor/release: 0x00A511C0 / 0x00A511B0.
// - ActorValueOwner subobject: Actor +0x60; stamina ActorValue ID 26.
// These are Skyrim LE 1.9.32 addresses/layouts from the libSkyrim snapshot bundled with Coeus.
static inline bool TKDodge_FileExists(const char* path)
{
    if (!path || !path[0]) return false;
    DWORD attrs = GetFileAttributesA(path);
    return attrs != INVALID_FILE_ATTRIBUTES && (attrs & FILE_ATTRIBUTE_DIRECTORY) == 0;
}

static bool TKDodge_IsEspActiveLE()
{
    uint8_t* handler = nullptr;
    uint8_t** ppHandler = reinterpret_cast<uint8_t**>(0x012E2CB8);
    if (!IsReadablePtr(ppHandler, sizeof(void*))) return false;
    handler = *ppHandler;
    if (!handler || !IsReadablePtr(handler + 0x69C, sizeof(UInt32)) || !IsReadablePtr(handler + 0x6A0, sizeof(void*) * 0xFF))
        return false;

    UInt32 count = *reinterpret_cast<UInt32*>(handler + 0x69C);
    if (count > 0xFF) count = 0xFF;
    void** loadedMods = reinterpret_cast<void**>(handler + 0x6A0);
    for (UInt32 i = 0; i < count; ++i)
    {
        uint8_t* file = reinterpret_cast<uint8_t*>(loadedMods[i]);
        if (!file || !IsReadablePtr(file + 0x20, 1)) continue;
        const char* name = reinterpret_cast<const char*>(file + 0x20);
        if (_stricmp(name, "TKDodge.esp") == 0)
            return true;
    }
    return false;
}

static void TKDodge_RefreshNativeStatus(bool force = false)
{
    const UInt32 now = GetTickCount();
    if (!force && gTKDodgeDetectHadSample && now < gTKDodgeDetectNextProbeMs)
        return;

    gTKDodgeDetectNextProbeMs = now + 1000;
    const bool oldInstall = gTKDodgeInstallDetected;
    const bool oldEsp = gTKDodgeEspActive;
    const bool oldReady = gTKDodgeNativeReady;

    const bool tkDll = TKDodge_FileExists("Data\\SKSE\\Plugins\\tkplugin.dll") ||
                       TKDodge_FileExists("Data\\SKSE\\Plugins\\TKPlugin.dll") ||
                       GetModuleHandleA("tkplugin.dll") || GetModuleHandleA("TKPlugin.dll");
    const bool tkBehavior = TKDodge_FileExists("Data\\Meshes\\actors\\character\\behaviors\\FNIS_TKDodge_Behavior.hkx");
    gTKDodgeInstallDetected = tkDll && tkBehavior;
    gTKDodgeEspActive = TKDodge_IsEspActiveLE();
    gTKDodgeNativeReady = gTKDodgeCompatEnabled && gTKDodgeNativeRuntime && gTKDodgeInstallDetected &&
                          (!gTKDodgeBlockWhenEspActive || !gTKDodgeEspActive);
    gTKDodgeDetectHadSample = true;

    if (oldInstall != gTKDodgeInstallDetected || oldEsp != gTKDodgeEspActive || oldReady != gTKDodgeNativeReady || force)
    {
        Log("TKDodgeNative: installed=%d espActive=%d nativeReady=%d (DLL+FNIS behavior signature; TKDodge.esp must be disabled)",
            gTKDodgeInstallDetected ? 1 : 0, gTKDodgeEspActive ? 1 : 0, gTKDodgeNativeReady ? 1 : 0);
    }
}

static bool TKDodge_InternString(const char* text, BSFixedString& out)
{
    if (!text || !text[0]) return false;
    typedef BSFixedString* (__thiscall* FnCtor)(BSFixedString*, const char*);
    FnCtor ctor = reinterpret_cast<FnCtor>(0x00A511C0);
    return ctor && ctor(&out, text) != nullptr && out.data != nullptr;
}

static void TKDodge_ReleaseString(BSFixedString& value)
{
    if (!value.data) return;
    typedef void (__thiscall* FnRelease)(BSFixedString*);
    FnRelease release = reinterpret_cast<FnRelease>(0x00A511B0);
    if (release) release(&value);
    value.data = nullptr;
}

static bool TKDodge_GetGraphBool(PlayerCharacter* pc, const char* variable, bool& out)
{
    out = false;
    if (!pc || !variable) return false;

    // Skyrim LE 1.9.32: TESObjectREFR/Actor embeds IAnimationGraphManagerHolder at +0x20.
    // Use the holder base implementation here rather than the Actor override so the
    // helper has one unambiguous this-pointer contract across all TK Dodge calls.
    void* holder = reinterpret_cast<uint8_t*>(pc) + 0x20;
    if (!IsReadablePtr(holder, sizeof(void*))) return false;

    BSFixedString name{};
    if (!TKDodge_InternString(variable, name)) return false;
    typedef bool (__thiscall* FnGetBool)(void*, const BSFixedString&, bool&);
    FnGetBool fn = reinterpret_cast<FnGetBool>(0x00650C20); // IAnimationGraphManagerHolder::GetAnimationVariableBool
    bool ok = fn ? fn(holder, name, out) : false;
    TKDodge_ReleaseString(name);
    return ok;
}

static bool TKDodge_SetGraphInt(PlayerCharacter* pc, const char* variable, SInt32 value)
{
    if (!pc || !variable) return false;
    BSFixedString name{};
    if (!TKDodge_InternString(variable, name)) return false;

    // TESObjectREFR inherits IAnimationGraphManagerHolder at +0x20 in Skyrim LE.
    // libSkyrim LE 1.9.32: IAnimationGraphManagerHolder::SetAnimationVariableInt = 0x00650C80.
    void* holder = reinterpret_cast<uint8_t*>(pc) + 0x20;
    typedef bool (__thiscall* FnSetInt)(void*, const BSFixedString&, SInt32);
    FnSetInt fn = reinterpret_cast<FnSetInt>(0x00650C80);
    bool ok = fn ? fn(holder, name, value) : false;
    TKDodge_ReleaseString(name);
    return ok;
}

static bool TKDodge_SendGraphEvent(PlayerCharacter* pc, const char* eventName)
{
    if (!pc || !eventName) return false;

    void* holder = reinterpret_cast<uint8_t*>(pc) + 0x20;
    if (!IsReadablePtr(holder, sizeof(void*))) return false;

    BSFixedString event{};
    if (!TKDodge_InternString(eventName, event)) return false;
    typedef bool (__thiscall* FnSend)(void*, const BSFixedString&);
    FnSend fn = reinterpret_cast<FnSend>(0x0064F7D0); // IAnimationGraphManagerHolder::SendAnimationEvent
    bool ok = fn ? fn(holder, event) : false;
    TKDodge_ReleaseString(event);
    return ok;
}

static bool TKDodge_GetStamina(PlayerCharacter* pc, float& out)
{
    out = 0.0f;
    if (!pc) return false;
    void* owner = reinterpret_cast<uint8_t*>(pc) + 0x60;
    if (!IsReadablePtr(owner, sizeof(void*))) return false;
    void** vtbl = *reinterpret_cast<void***>(owner);
    if (!vtbl || !IsReadablePtr(vtbl + 7, sizeof(void*) * 1)) return false;
    typedef float (__thiscall* FnGet)(void*, UInt32);
    FnGet getCurrent = reinterpret_cast<FnGet>(vtbl[1]);
    if (!getCurrent) return false;
    out = getCurrent(owner, 26); // ActorValue::Stamina
    return IsFinite(out);
}

static bool TKDodge_DamageStamina(PlayerCharacter* pc, float amount)
{
    // Build 38: match TK Dodge RE/NG actor-value semantics instead of writing
    // an absolute stamina value. ActorValueOwner vfunc 06 is RestoreActorValue:
    //   modifier 2 = kDamage, actor value 26 = Stamina.
    // A negative restore amount damages the current pool while preserving the
    // base/permanent ActorValue, so normal stamina regeneration remains intact.
    if (!pc || !IsFinite(amount) || amount <= 0.0f) return false;

    void* owner = reinterpret_cast<uint8_t*>(pc) + 0x60;
    if (!IsReadablePtr(owner, sizeof(void*))) return false;
    void** vtbl = *reinterpret_cast<void***>(owner);
    if (!vtbl || !IsReadablePtr(vtbl + 6, sizeof(void*) * 1)) return false;

    typedef void (__thiscall* FnRestoreActorValue)(void*, UInt32, UInt32, float);
    FnRestoreActorValue restore = reinterpret_cast<FnRestoreActorValue>(vtbl[6]);
    if (!restore) return false;

    const UInt32 kActorValueModifierDamage = 2;
    const UInt32 kActorValueStamina = 26;
    restore(owner, kActorValueModifierDamage, kActorValueStamina, -amount);
    return true;
}

enum TKDodgeNativeDirection
{
    kTKNative_Forward = 0,
    kTKNative_Left,
    kTKNative_Back,
    kTKNative_Right
};

static bool TKDodge_ResolveDirection(TKDodgeNativeDirection& outDir, float& outX, float& outY)
{
    BuildCurrentMoveInput(outX, outY, nullptr);
    float mag = sqrtf(outX * outX + outY * outY);
    if (!IsFinite(mag) || mag < gTKDodgeDeadZone)
    {
        if (!gTKDodgeAllowNoMove) return false;
        outX = 0.0f;
        outY = 1.0f;
        outDir = kTKNative_Forward;
        return true;
    }
    if (mag > 1.0f)
    {
        outX /= mag;
        outY /= mag;
    }

    // Same four 90-degree sectors as TK Dodge RE.
    if (outY >= fabsf(outX)) outDir = kTKNative_Forward;
    else if (-outY >= fabsf(outX)) outDir = kTKNative_Back;
    else if (outX < 0.0f) outDir = kTKNative_Left;
    else outDir = kTKNative_Right;
    return true;
}

static const char* TKDodge_EventForDirection(TKDodgeNativeDirection dir)
{
    switch (dir)
    {
    case kTKNative_Left: return "TKDodgeLeft";
    case kTKNative_Back: return "TKDodgeBack";
    case kTKNative_Right: return "TKDodgeRight";
    case kTKNative_Forward:
    default: return "TKDodgeForward";
    }
}

static UInt32 TKDodge_CooldownForEvent(const char* eventName)
{
    // Original TK Dodge 3.11 animationdatasinglefile.txt: L/R stop ~0.70s,
    // Back ~0.80s, Forward ~0.867s. Give each route a small safety margin.
    if (eventName && (_stricmp(eventName, "TKDodgeLeft") == 0 || _stricmp(eventName, "TKDodgeRight") == 0)) return 760;
    if (eventName && _stricmp(eventName, "TKDodgeBack") == 0) return 860;
    return 930;
}

static bool TKDodge_NativeCanDodge(PlayerCharacter* pc, bool fromSprintControl, const char** denyReason)
{
    if (denyReason) *denyReason = "unknown";
    TKDodge_RefreshNativeStatus(false);
    if (!gTKDodgeNativeReady) { if (denyReason) *denyReason = gTKDodgeEspActive ? "TKDodge.esp active" : "native runtime not ready"; return false; }
    if (!pc) { if (denyReason) *denyReason = "no player"; return false; }
    if (IsPlayerAIDriven_TDM_LE()) { if (denyReason) *denyReason = "AI-driven"; return false; }
    if (ShouldYieldCameraCompatibility("TKDodgeNative")) { if (denyReason) *denyReason = "camera ownership"; return false; }
    if (gTKDodgeRequireThirdPerson && !IsThirdPersonNow()) { if (denyReason) *denyReason = "not third-person"; return false; }
    if (IsFirstPersonNow() || IsCameraTransitionNow() || IsHorseCameraNow() || IsPOVGateHeldNow() || gPOVRecovering) { if (denyReason) *denyReason = "camera gate"; return false; }

    const UInt32 now = GetTickCount();
    if (now < gTKDodgeNativeCooldownUntilMs) { if (denyReason) *denyReason = "cooldown"; return false; }

    if (!IsReadablePtr(reinterpret_cast<uint8_t*>(pc) + 0x68, sizeof(UInt32)) ||
        !IsReadablePtr(reinterpret_cast<uint8_t*>(pc) + 0x138, sizeof(UInt32)))
    { if (denyReason) *denyReason = "player layout unreadable"; return false; }

    const UInt32 state = *reinterpret_cast<UInt32*>(reinterpret_cast<uint8_t*>(pc) + 0x68);
    const UInt32 flags2 = *reinterpret_cast<UInt32*>(reinterpret_cast<uint8_t*>(pc) + 0x138);
    const UInt32 attackState = (state >> 28) & 0x0F;
    const UInt32 sitSleep = (state >> 14) & 0x0F;
    const UInt32 flyState = (state >> 18) & 0x07;

    if (attackState != 0 && !gTKDodgeEnableAttackCancel) { if (denyReason) *denyReason = "attacking"; return false; }
    if ((state & 0x00000100u) && !fromSprintControl) { if (denyReason) *denyReason = "sprinting"; return false; }
    if ((state & 0x00000200u) && !gTKDodgeEnableSneakDodge) { if (denyReason) *denyReason = "sneaking"; return false; }
    if (state & 0x00000400u) { if (denyReason) *denyReason = "swimming"; return false; }
    if (sitSleep != 0) { if (denyReason) *denyReason = "sit/sleep"; return false; }
    if (flyState != 0 && flyState != 5) { if (denyReason) *denyReason = "flying"; return false; }
    if (flags2 & 0x00004000u) { if (denyReason) *denyReason = "killmove"; return false; }

    bool inJump = false;
    if (TKDodge_GetGraphBool(pc, "bInJumpState", inJump) && inJump) { if (denyReason) *denyReason = "jumping"; return false; }

    float stamina = 0.0f;
    if (gTKDodgeEnableStaminaCost && gTKDodgeStaminaCost > 0.0f && TKDodge_GetStamina(pc, stamina) && stamina < gTKDodgeStaminaCost)
    { if (denyReason) *denyReason = "stamina"; return false; }

    if (denyReason) *denyReason = nullptr;
    return true;
}

static bool IsLegendaryMovementOwnershipActiveNow()
{
    if (!gLMEnabled || gForceDisableLM || !gAlwaysForward || !gDecoupleCam || !gEnableYaw)
        return false;
    if (IsPlayerAIDriven_TDM_LE())
        return false;
    if (ShouldYieldCameraCompatibility("LMOwnership"))
        return false;
    if (IsFirstPersonNow() || !IsThirdPersonNow() || IsCameraTransitionNow() || IsHorseCameraNow())
        return false;
    if (IsPOVGateHeldNow() || gPOVRecovering)
        return false;

    const bool aimDisableBuffered = ShouldDisableForAim();
    return WantLegendaryMovementForCurrentCamera(aimDisableBuffered);
}

static bool TKDodge_ShouldUseDirectionalForwardDodge()
{
    if (!gTKDodgeDirectionalFollow)
        return false;

    // Build 28 rule: TK Dodge has no separate lock-on/weapon-state LM policy.
    // LM ON  -> Coeus facing + TKDodgeForward root motion.
    // LM OFF -> untouched facing + vanilla TKDodgeForward/Left/Back/Right.
    return IsLegendaryMovementOwnershipActiveNow();
}

static bool TKDodge_NativeTryDodge(const char* reason, bool fromSprintControl = false)
{
    if (!gTKDodgeNativeRuntime)
        return false;

    PlayerCharacter* pc = GetPlayer();
    const char* deny = nullptr;
    if (!TKDodge_NativeCanDodge(pc, fromSprintControl, &deny))
    {
        if (gTKDodgeVerbose || gVerbose)
            Log("TKDodgeNative: denied reason=%s trigger=%s", deny ? deny : "?", reason ? reason : "?");
        return false;
    }

    TKDodgeNativeDirection dir = kTKNative_Forward;
    float moveX = 0.0f, moveY = 0.0f;
    if (!TKDodge_ResolveDirection(dir, moveX, moveY))
    {
        if (gTKDodgeVerbose || gVerbose) Log("TKDodgeNative: no movement vector trigger=%s", reason ? reason : "?");
        return false;
    }

    const bool coeusDirectional = TKDodge_ShouldUseDirectionalForwardDodge();
    const char* eventName = TKDodge_EventForDirection(dir);

    // Same policy as TK Dodge RE + TDM: while directional movement owns facing,
    // orient actor to Coeus' movement vector and use the forward root-motion dodge.
    // This avoids double-transforming a camera-left input into a local-left dodge.
    if (coeusDirectional)
    {
        if (gTKDodgeNativeSnapToMovement)
        {
            float desiredYaw = 0.0f;
            float mag = 0.0f;
            if (ComputeDesiredYawFromMoveInput(desiredYaw, &mag))
                ApplyTKDodgeYaw(desiredYaw, true, "TKDodgeNativePreGraph");
        }
        eventName = "TKDodgeForward";
    }

    // TK Dodge RE semantics, translated to LE: the original LE TK behaviors use
    // iStep/iStepSelector too. Explicitly write every dodge so live UI changes are
    // deterministic: 0 = roll, 2 = step. No TKDodge.esp/Papyrus is required.
    const SInt32 stepValue = gTKDodgeStepDodge ? 2 : 0;
    if (!TKDodge_SetGraphInt(pc, "iStep", stepValue) && (gTKDodgeVerbose || gVerbose))
        Log("TKDodgeNative: SetGraphInt(iStep=%d) failed; sending event anyway", (int)stepValue);

    // Build 35: literal TK Dodge RE dispatch semantics. RE does not branch on
    // weapon draw state: it writes the graph variables and notifies the same
    // TKDodgeForward/Left/Back/Right event for drawn and sheathed locomotion.
    // The failed transient PlayIdle workaround has been removed. If this event is
    // rejected while sheathed, the remaining missing piece is the LE behavior transition.
    const bool sheathed = IsWeaponSheathedNow(pc);
    const bool dispatched = TKDodge_SendGraphEvent(pc, eventName);
    if (!dispatched)
    {
        Log("TKDodgeNative: graph dispatch FAILED event=%s iStep=%d sheathed=%d", eventName, (int)stepValue, sheathed ? 1 : 0);
        return false;
    }

    // Build 38: preserve Build 37's accepted-event timing, but spend stamina with
    // the same ActorValue damage modifier semantics used by TK Dodge RE/NG. Never
    // write an absolute current/base stamina value. This applies identically to
    // keyboard, dedicated gamepad and Sprint-key gamepad dodge paths.
    if (gTKDodgeEnableStaminaCost && gTKDodgeStaminaCost > 0.0f)
    {
        float staminaBefore = 0.0f;
        const bool sampledBefore = TKDodge_GetStamina(pc, staminaBefore);
        if (TKDodge_DamageStamina(pc, gTKDodgeStaminaCost))
        {
            if (gTKDodgeVerbose || gVerbose)
            {
                float staminaAfter = 0.0f;
                const bool sampledAfter = TKDodge_GetStamina(pc, staminaAfter);
                if (sampledBefore && sampledAfter)
                    Log("TKDodgeNative: stamina damage committed cost=%.3f before=%.3f after=%.3f", gTKDodgeStaminaCost, staminaBefore, staminaAfter);
                else
                    Log("TKDodgeNative: stamina damage committed cost=%.3f", gTKDodgeStaminaCost);
            }
        }
        else if (gTKDodgeVerbose || gVerbose)
        {
            Log("TKDodgeNative: stamina damage FAILED cost=%.3f", gTKDodgeStaminaCost);
        }
    }

    gTKDodgeNativeCooldownUntilMs = GetTickCount() + TKDodge_CooldownForEvent(eventName);
    strcpy_s(gTKDodgeLastNativeEvent, sizeof(gTKDodgeLastNativeEvent), eventName);

    if (gTKDodgeVerbose || gVerbose)
        Log("TKDodgeNative: DODGE event=%s rawDir=%d move=(%.3f,%.3f) coeusDirectional=%d trigger=%s cooldownUntil=%u",
            eventName, (int)dir, moveX, moveY, coeusDirectional ? 1 : 0, reason ? reason : "?", gTKDodgeNativeCooldownUntilMs);
    return true;
}

static inline bool IsTKDodgeAssistAllowed()
{
    // TDM AI-driven ownership rule: while the engine owns the player, Coeus must not inject directional yaw.
    if (IsPlayerAIDriven_TDM_LE()) return false;
    if (ShouldYieldCameraCompatibility("TKDodgeAssist")) return false;
    if (!gTKDodgeCompatEnabled) return false;
    if (gTKDodgeOnlyWithModule && !IsTKDodgePluginLoaded()) return false;
    if (gTKDodgeDisableWhenLockOn && ShouldExternalLockOnDisableTKDodgeCompat("TKDodgeAssist")) return false;
    if (gTKDodgeRequireThirdPerson && !IsThirdPersonNow()) return false;
    if (IsFirstPersonNow() || IsCameraTransitionNow() || IsHorseCameraNow()) return false;
    if (IsPOVGateHeldNow() || gPOVRecovering) return false;
    return true;
}

static inline bool ButtonMatchesTKDodgeKey(const ButtonEvent* btn)
{
    if (!btn) return false;

    // Coeus/TK stores Skyrim logical keycodes (266..281 for gamepad), while LE
    // ButtonEvent::keyMask carries raw XInput masks (LB=0x0100). Reuse the proven
    // Lock-On conversion instead of comparing 274 directly with 0x0100.
    const UInt32 logicalKey = SLO_ButtonEventToKeyCode(btn);
    if (logicalKey == 0xFFFFFFFFu)
        return false;

    if (btn->deviceType == kDeviceType_Gamepad)
        return gTKDodgeGamepadKey != 0xFFFFFFFFu && logicalKey == gTKDodgeGamepadKey;

    // Keyboard and mouse share the user-facing Keyboard/Mouse key slot.
    return gTKDodgeKeyboardKey != 0xFFFFFFFFu && logicalKey == gTKDodgeKeyboardKey;
}

static inline bool ButtonIsSprintControlForTKDodge(const ButtonEvent* btn, const char* controlName, InputStringHolder* strings)
{
    if (!btn || !controlName || !strings || !gTKDodgeUseSprintControlForGamepad)
        return false;

    // TK Dodge gamepad default is usually LB/Sprint.  Reading the control name
    // is safer than hardcoding one gamepad keyMask because users can remap controls.
    if (btn->deviceType != kDeviceType_Gamepad)
        return false;

    return strings->sprint.data && _stricmp(controlName, strings->sprint.data) == 0;
}

static bool TKDodge_IsPlayerSprintingNow(PlayerCharacter* pc)
{
    if (!pc || !IsReadablePtr(reinterpret_cast<uint8_t*>(pc) + 0x68, sizeof(UInt32)))
        return false;
    const UInt32 state = *reinterpret_cast<UInt32*>(reinterpret_cast<uint8_t*>(pc) + 0x68);
    return (state & 0x00000100u) != 0;
}

// TK Dodge RE SprintHandler semantics translated to LE ButtonEvent::timer:
// - EnableSprintKeyDodge OFF: Sprint is untouched; dedicated dodge key is used.
// - ON: release before SprintingPressDuration (RE default 0.300 s) => dodge.
// - Hold to/through the threshold => pass a clean Sprint press to vanilla.
// - Press while already sprinting => vanilla owns it so Sprint can stop normally.
// Weapon draw state is intentionally irrelevant: RE uses the same 0.300 s threshold
// for sheathed and unsheathed locomotion.
static bool TKDodge_HandleSprintKeyGamepad(ButtonEvent* btn)
{
    if (!btn || !gTKDodgeNativeRuntime || !gTKDodgeUseSprintControlForGamepad)
        return false;

    const bool isDownEdge = (btn->flags != 0 && btn->timer == 0.0f);
    const bool isUp = (btn->flags == 0);
    const float heldSec = btn->timer >= 0.0f ? btn->timer : 0.0f;
    const float threshold = (gTKDodgeSprintPressDurationSec >= 0.05f && gTKDodgeSprintPressDurationSec <= 1.0f)
        ? gTKDodgeSprintPressDurationSec : 0.300f;

    PlayerCharacter* pc = GetPlayer();
    const bool sprinting = TKDodge_IsPlayerSprintingNow(pc);

    if (isDownEdge && sprinting)
    {
        // Match RE intent: a new Sprint press while sprinting belongs to vanilla
        // so it can stop Sprint; never reinterpret this press as a dodge.
        gTKDodgeSprintStoppingSprint = true;
        return false;
    }

    if (gTKDodgeSprintStoppingSprint)
    {
        if (isUp)
            gTKDodgeSprintStoppingSprint = false;
        return false;
    }

    if (heldSec < threshold)
    {
        if (isUp)
            TKDodge_NativeTryDodge("TKDodgeSprintControlTap", true);

        // Consume the short press so vanilla never sees a partial Sprint press.
        btn->flags = 0;
        btn->timer = 0.0f;
        return true;
    }

    // Hold reached RE's threshold. Give vanilla a fresh Sprint transition, then
    // leave subsequent held/release events untouched.
    if (!sprinting)
        btn->timer = 0.0f;
    return false;
}

static inline bool IsTKDodgeForwardSpoofActive()
{
    if (!gTKDodgeForwardSpoofEnabled || !gTKDodgeAssistActive)
        return false;
    return GetTickCount() <= gTKDodgeForwardSpoofUntilMs;
}

static HMODULE GetTKPluginModuleForPatch()
{
    HMODULE tk = GetModuleHandleA("tkplugin.dll");
    if (!tk) tk = GetModuleHandleA("TKPlugin.dll");
    return tk;
}

static bool PatchBytesChecked(uint8_t* dst, const uint8_t* expected, const uint8_t* patch, size_t len, const char* tag)
{
    if (!dst || !expected || !patch || len == 0) return false;

    const bool alreadyPatched = (memcmp(dst, patch, len) == 0);
    const bool isOriginal = (memcmp(dst, expected, len) == 0);
    if (alreadyPatched) return true;
    if (!isOriginal)
    {
        if (gTKDodgeVerbose || gVerbose)
            Log("TKDodgeCompat: TKPlugin patch refused at %s addr=%p pattern mismatch", tag ? tag : "?", dst);
        return false;
    }

    DWORD oldProtect = 0;
    if (!VirtualProtect(dst, len, PAGE_EXECUTE_READWRITE, &oldProtect))
        return false;

    memcpy(dst, patch, len);
    FlushInstructionCache(GetCurrentProcess(), dst, len);

    DWORD ignored = 0;
    VirtualProtect(dst, len, oldProtect, &ignored);
    return true;
}

static bool RestoreBytesChecked(uint8_t* dst, const uint8_t* expectedPatch, const uint8_t* original, size_t len, const char* tag)
{
    if (!dst || !expectedPatch || !original || len == 0) return false;

    if (memcmp(dst, original, len) == 0) return true;
    if (memcmp(dst, expectedPatch, len) != 0)
    {
        if (gTKDodgeVerbose || gVerbose)
            Log("TKDodgeCompat: TKPlugin restore refused at %s addr=%p pattern mismatch", tag ? tag : "?", dst);
        return false;
    }

    DWORD oldProtect = 0;
    if (!VirtualProtect(dst, len, PAGE_EXECUTE_READWRITE, &oldProtect))
        return false;

    memcpy(dst, original, len);
    FlushInstructionCache(GetCurrentProcess(), dst, len);

    DWORD ignored = 0;
    VirtualProtect(dst, len, oldProtect, &ignored);
    return true;
}


static bool IsTKDodgeSamplerInjectionAllowed()
{
    if (gTKDodgeNativeRuntime) return false;
    if (!gTKDodgeCompatEnabled || !gTKDodgePatchTKPluginSampler)
        return false;

    // The hook is installed permanently once TKPlugin.dll is present, but it only
    // changes the event while the same gameplay gates that allow the old compat
    // layer are valid.  This keeps Lock On / POV / first-person paths untouched.
    if (gTKDodgePatchTKPluginOnlyWhenLMActive && (!gLMEnabled || gForceDisableLM))
        return false;
    if (gTKDodgeDisableWhenLockOn && ShouldExternalLockOnDisableTKDodgeCompat("TKSamplerAxis0B"))
        return false;
    if (gTKDodgeRequireThirdPerson && !IsThirdPersonNow())
        return false;
    if (IsFirstPersonNow() || IsCameraTransitionNow() || IsHorseCameraNow())
        return false;
    if (IsPOVGateHeldNow() || gPOVRecovering)
        return false;
    return true;
}

static void __cdecl TKDodge_OnTKSamplerAxis0B(void* eventPtr)
{
    if (!eventPtr || !IsTKDodgeSamplerInjectionAllowed())
        return;

    float* evX = (float*)((uint8_t*)eventPtr + 0x18);
    float* evY = (float*)((uint8_t*)eventPtr + 0x1C);
    if (!IsReadablePtr(evX, sizeof(float) * 2))
        return;

    const UInt32 now = GetTickCount();
    const bool assistWindow = gTKDodgeAssistActive && (now <= gTKDodgeAssistUntilMs);
    const bool buttonAxisWindow = now <= gTKDodgeAxisPatchUntilMs;

    float inX = 0.0f;
    float inY = 0.0f;
    bool usedDigital = false;
    BuildCurrentMoveInput(inX, inY, &usedDigital);

    float len = sqrtf(inX * inX + inY * inY);
    if (!IsFinite(len) || len < gTKDodgeDeadZone)
    {
        // Button-only dodge should remain a forward roll.  For ordinary double-tap
        // input without a tracked vector, leave TK's event untouched.
        if (!assistWindow && !buttonAxisWindow)
            return;

        inX = 0.0f;
        inY = 1.0f;
        len = 1.0f;
    }
    else if (len > 1.0f)
    {
        inX /= len;
        inY /= len;
        len = 1.0f;
    }

    // This is the actual fix: feed TK's real direction decision path.  TK will
    // reload xmm0/xmm1 from the event in Hook_TKSamplerAxis0B, then its original
    // code stores these values into 0x215F8/0x215FC and chooses the dodge event.
    *evX = inX;
    *evY = inY;
    gTKDodgeCapturedMoveMag = len;

    if ((gTKDodgeVerbose || gVerbose) && (assistWindow || buttonAxisWindow || now - gTKSamplerLastLogMs > 150))
    {
        gTKSamplerLastLogMs = now;
        Log("TKDodgeSamplerInject: event=%p axis=(%.3f,%.3f) len=%.3f digital=%d assist=%d buttonWindow=%d",
            eventPtr, inX, inY, len, usedDigital ? 1 : 0, assistWindow ? 1 : 0, buttonAxisWindow ? 1 : 0);
    }
}

extern "C" __declspec(naked) void Hook_TKSamplerAxis0B()
{
    __asm
    {
        pushfd
        pushad
        push esi
        call TKDodge_OnTKSamplerAxis0B
        add esp, 4
        popad
        popfd

        // Original bytes overwritten at TKPlugin.dll RVA 0x146B:
        // movss xmm0, [esi+0x18]
        // movss xmm1, [esi+0x1C]
        movss xmm0, dword ptr [esi+18h]
        movss xmm1, dword ptr [esi+1Ch]
        jmp dword ptr [gTKSamplerAxis0B_Return]
    }
}

static bool PatchTKPluginSamplerAxis0B(bool enable)
{
    HMODULE tk = GetTKPluginModuleForPatch();
    if (!tk)
    {
        gTKPluginSamplerPatchApplied = false;
        gTKPluginSamplerPatchModule = nullptr;
        gTKSamplerAxis0B_Return = 0;
        return false;
    }

    const uintptr_t base = (uintptr_t)tk;
    uint8_t* site = (uint8_t*)(base + 0x146B);
    gTKSamplerAxis0B_Return = base + 0x1475;

    // TKPlugin.dll LE 2018 exact bytes at RVA 0x146B.
    static const uint8_t kOrigSamplerAxis0B[10] = {
        0xF3, 0x0F, 0x10, 0x46, 0x18, // movss xmm0,[esi+18h]
        0xF3, 0x0F, 0x10, 0x4E, 0x1C  // movss xmm1,[esi+1Ch]
    };

    uint8_t patch[10] = { 0xE9, 0, 0, 0, 0, 0x90, 0x90, 0x90, 0x90, 0x90 };
    const intptr_t rel = (intptr_t)((uintptr_t)&Hook_TKSamplerAxis0B - ((uintptr_t)site + 5));
    *(int32_t*)&patch[1] = (int32_t)rel;

    bool ok = false;
    if (enable)
    {
        ok = PatchBytesChecked(site, kOrigSamplerAxis0B, patch, sizeof(kOrigSamplerAxis0B), "sampler.axis0B");
        if (ok && !gTKPluginSamplerPatchApplied)
        {
            gTKPluginSamplerPatchApplied = true;
            gTKPluginSamplerPatchModule = tk;
            Log("TKDodgeCompat: TKPlugin sampler axis hook ENABLED module=%p site=%p hook=%p return=0x%p",
                tk, site, &Hook_TKSamplerAxis0B, (void*)gTKSamplerAxis0B_Return);
        }
    }
    else
    {
        ok = RestoreBytesChecked(site, patch, kOrigSamplerAxis0B, sizeof(kOrigSamplerAxis0B), "sampler.axis0B");
        if (ok && gTKPluginSamplerPatchApplied)
        {
            gTKPluginSamplerPatchApplied = false;
            gTKPluginSamplerPatchModule = nullptr;
            Log("TKDodgeCompat: TKPlugin sampler axis hook DISABLED module=%p", tk);
        }
    }

    return ok;
}

static bool SetTKPluginForceForwardDirectionPatch(bool enable)
{
    HMODULE tk = GetTKPluginModuleForPatch();
    if (!tk)
    {
        gTKPluginSamplerPatchApplied = false;
        gTKPluginSamplerPatchModule = nullptr;
        gTKSamplerAxis0B_Return = 0;
        gTKPluginDirectionPatchApplied = false;
        gTKPluginDirectionPatchModule = nullptr;
        gTKPluginAxisNativePatchApplied = false;
        gTKPluginAxisNativePatchModule = nullptr;
        return false;
    }

    const UInt32 now = GetTickCount();
    const bool axisButtonWindow = gTKDodgePatchTKPluginAxesOnButton && (now <= gTKDodgeAxisPatchUntilMs);
    const bool wantSampler = gTKDodgeCompatEnabled && gTKDodgePatchTKPluginSampler;
    const bool wantDir = enable && gTKDodgePatchTKPluginDirection;
    const bool wantAxis = enable && (gTKDodgePatchTKPluginAxes || axisButtonWindow);

    bool okSampler = PatchTKPluginSamplerAxis0B(wantSampler);

    const uintptr_t base = (uintptr_t)tk;

    // TKPlugin.dll LE 2018, image RVAs:
    // 0x162C: conditional branch choosing lateral vs vertical direction for OnKeyDown/double tap path.
    // 0x16EF: conditional branch choosing Back when Y <= 0.
    // 0x1940: Papyrus native GetAnalogStickAxisX(bool rightStick)
    // 0x1980: Papyrus native GetAnalogStickAxisY(bool rightStick)
    static const uint8_t kOrigChooseAxis[6] = { 0x0F, 0x86, 0xB9, 0x00, 0x00, 0x00 };
    static const uint8_t kPatchChooseAxis[6] = { 0xE9, 0xBA, 0x00, 0x00, 0x00, 0x90 };
    static const uint8_t kOrigBackBranch[2] = { 0x76, 0x5B };
    static const uint8_t kPatchBackBranch[2] = { 0x90, 0x90 };

    static const uint8_t kOrigAxisPrologue[3] = { 0x55, 0x8B, 0xEC };
    static const uint8_t kPatchAxisXZero[3]   = { 0xD9, 0xEE, 0xC3 }; // fldz; ret
    static const uint8_t kPatchAxisYOne[3]    = { 0xD9, 0xE8, 0xC3 }; // fld1; ret

    uint8_t* chooseAxis = (uint8_t*)(base + 0x162C);
    uint8_t* backBranch = (uint8_t*)(base + 0x16EF);
    uint8_t* axisXNative = (uint8_t*)(base + 0x1940);
    uint8_t* axisYNative = (uint8_t*)(base + 0x1980);

    bool okDir = true;
    bool okAxis = true;

    if (wantDir)
    {
        okDir = PatchBytesChecked(chooseAxis, kOrigChooseAxis, kPatchChooseAxis, sizeof(kOrigChooseAxis), "dir.chooseAxis") &&
                PatchBytesChecked(backBranch, kOrigBackBranch, kPatchBackBranch, sizeof(kOrigBackBranch), "dir.backBranch");
        if (okDir && !gTKPluginDirectionPatchApplied)
        {
            gTKPluginDirectionPatchApplied = true;
            gTKPluginDirectionPatchModule = tk;
            Log("TKDodgeCompat: TKPlugin direction patch ENABLED module=%p", tk);
        }
    }
    else
    {
        okDir = RestoreBytesChecked(backBranch, kPatchBackBranch, kOrigBackBranch, sizeof(kOrigBackBranch), "dir.backBranch") &&
                RestoreBytesChecked(chooseAxis, kPatchChooseAxis, kOrigChooseAxis, sizeof(kOrigChooseAxis), "dir.chooseAxis");
        if (okDir && gTKPluginDirectionPatchApplied)
        {
            gTKPluginDirectionPatchApplied = false;
            Log("TKDodgeCompat: TKPlugin direction patch DISABLED module=%p", tk);
        }
    }

    if (wantAxis)
    {
        okAxis = PatchBytesChecked(axisXNative, kOrigAxisPrologue, kPatchAxisXZero, sizeof(kOrigAxisPrologue), "axis.nativeX") &&
                 PatchBytesChecked(axisYNative, kOrigAxisPrologue, kPatchAxisYOne, sizeof(kOrigAxisPrologue), "axis.nativeY");
        if (okAxis && !gTKPluginAxisNativePatchApplied)
        {
            gTKPluginAxisNativePatchApplied = true;
            gTKPluginAxisNativePatchModule = tk;
            Log("TKDodgeCompat: TKPlugin native AxisX/Y patch ENABLED module=%p mode=%s", tk, gTKDodgePatchTKPluginAxes ? "global" : "button-window");
        }
    }
    else
    {
        okAxis = RestoreBytesChecked(axisYNative, kPatchAxisYOne, kOrigAxisPrologue, sizeof(kOrigAxisPrologue), "axis.nativeY") &&
                 RestoreBytesChecked(axisXNative, kPatchAxisXZero, kOrigAxisPrologue, sizeof(kOrigAxisPrologue), "axis.nativeX");
        if (okAxis && gTKPluginAxisNativePatchApplied)
        {
            gTKPluginAxisNativePatchApplied = false;
            Log("TKDodgeCompat: TKPlugin native AxisX/Y patch DISABLED module=%p", tk);
        }
    }

    return okSampler && okDir && okAxis;
}

static bool IsTKPluginForwardPatchAllowed(bool lmMoveActive)
{
    if (gTKDodgeNativeRuntime) return false;
    if (!gTKDodgeCompatEnabled) return false;
    if (gTKDodgePatchTKPluginOnlyWhenLMActive && !lmMoveActive) return false;
    if (gTKDodgeOnlyWithModule && !IsTKDodgePluginLoaded()) return false;
    if (gTKDodgeDisableWhenLockOn && ShouldExternalLockOnDisableTKDodgeCompat("TKPluginForwardPatch")) return false;
    if (gTKDodgeRequireThirdPerson && !IsThirdPersonNow()) return false;
    if (IsFirstPersonNow() || IsCameraTransitionNow() || IsHorseCameraNow()) return false;
    if (IsPOVGateHeldNow() || gPOVRecovering) return false;
    return true;
}

static void WriteTKPluginForwardAxes(float mag)
{
    const bool axisButtonWindow = gTKDodgePatchTKPluginAxesOnButton && (GetTickCount() <= gTKDodgeAxisPatchUntilMs);
    if (!gTKDodgePatchTKPluginAxes && !axisButtonWindow)
        return;

    HMODULE tk = GetTKPluginModuleForPatch();
    if (!tk)
        return;

    if (!IsFinite(mag) || mag < gTKDodgeDeadZone)
        mag = 1.0f;
    if (mag > 1.0f)
        mag = 1.0f;

    const uintptr_t base = (uintptr_t)tk;

    float* axis1X = (float*)(base + 0x215F8);
    float* axis1Y = (float*)(base + 0x215FC);
    float* axis2X = (float*)(base + 0x21608);
    float* axis2Y = (float*)(base + 0x2160C);

    if (!IsReadablePtr(axis1X, sizeof(float) * 2) || !IsReadablePtr(axis2X, sizeof(float) * 2))
        return;

    *axis1X = 0.0f;
    *axis1Y = mag;
    *axis2X = 0.0f;
    *axis2Y = mag;
}

static void UpdateTKPluginForwardCompatibility(bool lmMoveActive, float mag)
{
    // PERF2: NativeRuntime is now the supported Coeus/TK Dodge path. In that mode
    // TKPlugin.dll is only an old compatibility backend and must not be probed,
    // patched/restored or have its sampler axes touched on every movement event.
    //
    // If the user switches from legacy patching to NativeRuntime at runtime,
    // restore any patch that was actually left applied once; after that this is
    // a zero-work return on the normal movement hot path.
    if (gTKDodgeNativeRuntime)
    {
        if (gTKPluginSamplerPatchApplied ||
            gTKPluginDirectionPatchApplied ||
            gTKPluginAxisNativePatchApplied)
        {
            SetTKPluginForceForwardDirectionPatch(false);
        }
        return;
    }

    const bool allow = IsTKPluginForwardPatchAllowed(lmMoveActive);
    SetTKPluginForceForwardDirectionPatch(allow);
    if (allow)
        WriteTKPluginForwardAxes(mag);
}

static inline void ApplyTKDodgeForwardSpoofToMove(float* x, float* y, float& vx, float& vy)
{
    if (!x || !y || !gTKDodgeForceForwardMoveDuringAssist || !IsTKDodgeForwardSpoofActive())
        return;

    float mag = sqrtf(vx * vx + vy * vy);
    if (!IsFinite(mag) || mag < gTKDodgeDeadZone)
        mag = gTKDodgeCapturedMoveMag;
    if (!IsFinite(mag) || mag < gTKDodgeDeadZone)
        mag = 1.0f;
    if (mag > 1.0f)
        mag = 1.0f;

    // Legacy fallback only.  The corrected TK path now injects the real vector into
    // TKPlugin.dll's sampler; forcing forward here is intentionally disabled by default.
    vx = 0.0f;
    vy = mag;
    *x = vx;
    *y = vy;

    if (gTKDodgeVerbose || gVerbose)
        Log("TKDodgeForwardSpoof: movement forced forward mag=%.3f until=%u", mag, gTKDodgeForwardSpoofUntilMs);
}

static bool ComputeDesiredYawFromMoveInput(float& outYaw, float* outMag = nullptr)
{
    float inX = 0.0f;
    float inY = 0.0f;
    bool usedDigital = false;
    BuildCurrentMoveInput(inX, inY, &usedDigital);

    float len = sqrtf(inX * inX + inY * inY);
    if (!IsFinite(len) || len < gTKDodgeDeadZone)
        return false;

    if (len > 1.0f)
    {
        inX /= len;
        inY /= len;
        len = 1.0f;
    }

    PlayerCharacter* pc = GetPlayer();
    if (!pc) return false;

    float freeRotX = 0.0f;
    void* tps = IsTPSFresh() ? gLastTPS : nullptr;
    if (tps)
    {
        float* frx = TPS_FreeRotX(tps);
        if (IsReadablePtr(frx, sizeof(float)) && IsFinite(*frx))
            freeRotX = *frx;
    }

    float cx = inX;
    float cy = inY;
    Rotate2D(cx, cy, -freeRotX);

    float actorYaw = GetActorYaw(pc);
    if (!IsFinite(actorYaw)) actorYaw = 0.0f;

    outYaw = WrapTwoPi(actorYaw + atan2f(cx, cy));
    if (outMag) *outMag = len;
    return IsFinite(outYaw);
}

static bool ApplyTKDodgeYaw(float desiredYaw, bool snapNow, const char* reason)
{
    PlayerCharacter* pc = GetPlayer();
    if (!pc) return false;

    float actorYaw = GetActorYaw(pc);
    if (!IsFinite(actorYaw)) actorYaw = 0.0f;

    UInt32 now = GetTickCount();
    float dt = 0.016f;
    if (gTKDodgeLastYawMs != 0)
    {
        UInt32 dms = now - gTKDodgeLastYawMs;
        if (dms < 250) dt = (float)dms / 1000.0f;
    }
    gTKDodgeLastYawMs = now;

    float delta = WrapPi(desiredYaw - actorYaw);
    if (!snapNow && gTKDodgeYawDegPerSec > 0.0f && gTKDodgeYawDegPerSec < 90000.0f)
    {
        float maxStep = (gTKDodgeYawDegPerSec * 3.14159265358979323846f / 180.0f) * dt;
        if (delta > maxStep) delta = maxStep;
        if (delta < -maxStep) delta = -maxStep;
    }

    float newYaw = WrapTwoPi(actorYaw + delta);
    SetActorYaw(pc, newYaw);

    void* tps = IsTPSFresh() ? gLastTPS : nullptr;
    if (gTKDodgeCompensateFreeRot && tps)
    {
        float* frx = TPS_FreeRotX(tps);
        if (IsReadablePtr(frx, sizeof(float)) && IsFinite(*frx))
            *frx = WrapPi(*frx - delta);
    }

    if (gTKDodgeVerbose || gVerbose)
        Log("TKDodgeCompat: yaw assist reason=%s snap=%d actorYaw=%.3f newYaw=%.3f desired=%.3f delta=%.3f",
            reason ? reason : "?", snapNow ? 1 : 0, actorYaw, newYaw, desiredYaw, delta);

    return true;
}

static void BeginTKDodgeYawAssist(const char* reason)
{
    if (!IsTKDodgeAssistAllowed())
        return;

    float desiredYaw = 0.0f;
    float mag = 0.0f;
    if (!ComputeDesiredYawFromMoveInput(desiredYaw, &mag))
        return;

    UInt32 now = GetTickCount();
    gTKDodgeAssistYaw = desiredYaw;
    gTKDodgeCapturedMoveMag = mag;
    gTKDodgeAssistUntilMs = now + gTKDodgeAssistDurationMs;
    gTKDodgeForwardSpoofUntilMs = now + gTKDodgeForwardSpoofMs;
    if (gTKDodgePatchTKPluginAxesOnButton)
        gTKDodgeAxisPatchUntilMs = now + gTKDodgeAxisPatchMs;
    gTKDodgeAssistActive = true;
    gTKDodgeLastYawMs = 0;

    if (gTKDodgeSnapYawOnPress)
        ApplyTKDodgeYaw(gTKDodgeAssistYaw, true, reason ? reason : "ButtonDown");

    if (gTKDodgeVerbose || gVerbose)
        Log("TKDodgeForwardSpoof: assist begin reason=%s yaw=%.3f mag=%.3f assistUntil=%u spoofUntil=%u",
            reason ? reason : "?", gTKDodgeAssistYaw, mag, gTKDodgeAssistUntilMs, gTKDodgeForwardSpoofUntilMs);
}

static bool UpdateTKDodgeYawAssist()
{
    if (!gTKDodgeAssistActive)
        return false;

    UInt32 now = GetTickCount();
    const bool allowed = IsTKDodgeAssistAllowed();
    if (now > gTKDodgeAssistUntilMs || !allowed)
    {
        if (gTKDodgeVerbose || gVerbose)
            Log("TKDodgeCompat: assist end now=%u until=%u allowed=%d", now, gTKDodgeAssistUntilMs, allowed ? 1 : 0);
        gTKDodgeAssistActive = false;
        return false;
    }

    if (gTKDodgeKeepYawDuringAssist)
        ApplyTKDodgeYaw(gTKDodgeAssistYaw, false, "AssistWindow");

    return true;
}


static bool TKDodge_CaptureButtonEventIfArmed(const ButtonEvent* btn)
{
    if (gTKDodgeKeyCaptureTarget == kTKCapture_None || !btn)
        return false;

    const DWORD now = GetTickCount();
    if (now < gTKDodgeKeyCaptureArmAtMs)
        return true;

    char label[64] = { 0 };
    UInt32 displayCode = SLO_ButtonEventToKeyCode(btn);
    if (displayCode != 0xFFFFFFFFu)
        SLO_KeyCodeDisplayName(displayCode, label, sizeof(label));
    else
        sprintf_s(label, sizeof(label), "device=%u raw=0x%X", btn->deviceType, btn->keyMask);

    if (gTKDodgeKeyCaptureTarget == kTKCapture_Gamepad)
    {
        if (btn->deviceType == kDeviceType_Gamepad)
        {
            const UInt32 logicalKey = SLO_ButtonEventToKeyCode(btn);
            if (logicalKey != 0xFFFFFFFFu)
                gTKDodgeGamepadKey = logicalKey;
            gTKDodgeLastCapturedKey = logicalKey;
            strcpy_s(gTKDodgeLastCapturedLabel, sizeof(gTKDodgeLastCapturedLabel), label);
        }
    }
    else if (gTKDodgeKeyCaptureTarget == kTKCapture_KeyboardOrMouse)
    {
        if (btn->deviceType != kDeviceType_Gamepad)
        {
            gTKDodgeKeyboardKey = btn->keyMask;
            gTKDodgeLastCapturedKey = btn->keyMask;
            strcpy_s(gTKDodgeLastCapturedLabel, sizeof(gTKDodgeLastCapturedLabel), label);
        }
    }

    gTKDodgeKeyCaptureTarget = kTKCapture_None;
    gTKDodgeKeyCaptureArmAtMs = 0;
    return true;
}

static bool CoeusImGui_ShouldBlockGameInputNow()
{
    return gCoeusImGuiEnable && gCoeusImGuiMenuOpen && gCoeusImGuiBlockGameInput;
}

static void CoeusImGui_NeutralizeInputEvents(InputEvent* first)
{
    for (InputEvent* e = first; e; e = e->next)
    {
        if (e->eventType == InputEvent::kEventType_Button)
        {
            ButtonEvent* btn = (ButtonEvent*)e;
            btn->flags = 0;
            btn->timer = 0.0f;
        }
        else if (e->eventType == InputEvent::kEventType_Thumbstick)
        {
            ThumbstickEvent* stick = (ThumbstickEvent*)e;
            stick->x = 0.0f;
            stick->y = 0.0f;
        }
    }
}

static void CoeusImGui_ClearTrackedInputState()
{
    gJumpHeld = false;
    gSneakHeld = false;
    gForwardHeld = false;
    gBackHeld = false;
    gLeftHeld = false;
    gRightHeld = false;
    gLeftAttackHeld = false;
    gRightAttackHeld = false;
    gDualAttackHeld = false;
    gAnalogMoveX = 0.0f;
    gAnalogMoveY = 0.0f;
    gTKDodgeAssistActive = false;
    gTKDodgeAxisPatchUntilMs = 0;
    gTKDodgeNativeCooldownUntilMs = 0;
    gTKDodgeSprintStoppingSprint = false;
    SetTKPluginForceForwardDirectionPatch(false);
}

class LMInputEventSink : public BSTEventSink<InputEvent*>
{
public:
    virtual EventResult ReceiveEvent(InputEvent** evns, InputEventDispatcher* dispatcher) override
    {
        (void)dispatcher;

        if (!evns)
            return kEvent_Continue;

        // If the ImGui menu is open and a key-capture button is armed, consume exactly
        // one real ButtonEvent before the hard game-input block. The old order aborted
        // here first, so SLO/TK key capture inside the menu could never receive the key.
        if (CoeusImGui_ShouldBlockGameInputNow() && (gSLOKeyCaptureTarget != kSLOCapture_None || gTKDodgeKeyCaptureTarget != kTKCapture_None))
        {
            for (InputEvent* e = *evns; e; e = e->next)
            {
                if (e->eventType == InputEvent::kEventType_Button)
                {
                    ButtonEvent* btn = (ButtonEvent*)e;
                    const bool isDown = (btn->flags != 0 && btn->timer == 0.0f);
                    if (isDown)
                    {
                        if (SLO_CaptureButtonEventIfArmed(btn) || TKDodge_CaptureButtonEventIfArmed(btn))
                        {
                            CoeusImGui_NeutralizeInputEvents(*evns);
                            return kEvent_Abort;
                        }
                    }
                }
            }
        }

        if (CoeusImGui_ShouldBlockGameInputNow())
        {
            CoeusImGui_NeutralizeInputEvents(*evns);
            return kEvent_Abort;
        }

        InputStringHolder* strings = InputStringHolder::GetSingleton();
        if (!strings)
            return kEvent_Continue;

        for (InputEvent* e = *evns; e; e = e->next)
        {
            if (e->eventType == InputEvent::kEventType_Button)
            {
                ButtonEvent* btn = (ButtonEvent*)e;

                const bool isDown = (btn->flags != 0 && btn->timer == 0.0f);
                const bool held = (btn->flags != 0);

                const bool tkDodgeConfiguredKeyEvent = ButtonMatchesTKDodgeKey(btn);
                if (isDown)
                {
                    if (SLO_CaptureButtonEventIfArmed(btn))
                        return kEvent_Abort;

                    if (TKDodge_CaptureButtonEventIfArmed(btn))
                        return kEvent_Abort;

                    if (HotkeyMatches(btn, gHotkeyToggleLM))
                    {
                        gLMEnabled = !gLMEnabled;
                        SyncLegendaryMovementStateAfterToggle(true, "ToggleLM");
                        Log("HOTKEY: LMEnabled -> %d", gLMEnabled ? 1 : 0);
                    }

                    if (HotkeyMatches(btn, gHotkeyToggleSheathed))
                    {
                        gEnableSheathed = !gEnableSheathed;
                        SyncLegendaryMovementStateAfterToggle(true, "ToggleSheathed");
                        Log("HOTKEY: EnableSheathed -> %d", gEnableSheathed ? 1 : 0);
                    }

                    if (HotkeyMatches(btn, gHotkeyToggleUnsheathed))
                    {
                        gEnableUnsheathed = !gEnableUnsheathed;
                        SyncLegendaryMovementStateAfterToggle(true, "ToggleUnsheathed");
                        Log("HOTKEY: EnableUnsheathed -> %d", gEnableUnsheathed ? 1 : 0);
                    }

                    if (IsMiddleMouseLockOnDown(btn))
                    {
                        if (gVerbose)
                            Log("LOCKON: middle mouse down => toggle lock-on");
                        ToggleLockOnFromMouseMiddle();
                    }

                    // Keyboard/mouse dedicated hotkey remains immediate. When the
                    // RE-style Sprint-key gamepad mode is ON, gamepad input must NOT
                    // enter this direct path first; the Sprint control owns it below.
                    if (tkDodgeConfiguredKeyEvent && btn->deviceType != kDeviceType_Gamepad)
                    {
                        if (gTKDodgeNativeRuntime)
                            TKDodge_NativeTryDodge("TKDodgeKeyDown", false);
                        else
                            BeginTKDodgeYawAssist("TKDodgeKeyDown");
                    }
                }

                if (!btn->IsIDEvent())
                    continue;

                BSFixedString* control = btn->GetControlID();
                if (!control || !control->data)
                    continue;

                if (strings->leftAttack.data && _stricmp(control->data, strings->leftAttack.data) == 0)
                    gLeftAttackHeld = held;
                else if (strings->rightAttack.data && _stricmp(control->data, strings->rightAttack.data) == 0)
                    gRightAttackHeld = held;
                else if (strings->dualAttack.data && _stricmp(control->data, strings->dualAttack.data) == 0)
                    gDualAttackHeld = held;

                const bool sprintControl = ButtonIsSprintControlForTKDodge(btn, control->data, strings);

                // Build 36: exact RE-style gamepad Sprint-key arbitration. This is
                // authoritative when enabled, regardless of GamepadDodgeKey.
                if (sprintControl && TKDodge_HandleSprintKeyGamepad(btn))
                    continue;

                // Dedicated gamepad key mode (Sprint-key dodge OFF). If the configured
                // direct key happens to be the current Sprint control, leave it to vanilla
                // instead of silently stealing Sprint; enable Sprint-key dodge to share it.
                if (btn->deviceType == kDeviceType_Gamepad && !gTKDodgeUseSprintControlForGamepad && tkDodgeConfiguredKeyEvent)
                {
                    const bool configuredKeyIsSprint = strings->sprint.data && _stricmp(control->data, strings->sprint.data) == 0;
                    if (!configuredKeyIsSprint)
                    {
                        if (isDown)
                        {
                            if (gTKDodgeNativeRuntime)
                                TKDodge_NativeTryDodge("TKDodgeGamepadKeyDown", false);
                            else
                                BeginTKDodgeYawAssist("TKDodgeGamepadKeyDown");
                        }

                        if (gTKDodgeNativeRuntime && btn->flags != 0)
                        {
                            btn->flags = 0;
                            btn->timer = 0.0f;
                            continue;
                        }
                    }
                    else if ((gTKDodgeVerbose || gVerbose) && isDown)
                    {
                        Log("TKDodgeNative: GamepadDodgeKey is Sprint while Sprint-key dodge is OFF; leaving Sprint vanilla");
                    }
                }

                SetDigitalMoveState(control->data, held, strings);

                // Real TogglePOV timing now comes from Hook_TogglePOV_ProcessButton.
            }
            else if (e->eventType == InputEvent::kEventType_Thumbstick)
            {
                ThumbstickEvent* stick = (ThumbstickEvent*)e;
                if (!stick->IsIDEvent())
                    continue;

                BSFixedString* control = stick->GetControlID();
                if (!control || !control->data)
                    continue;

                if (strings->move.data && _stricmp(control->data, strings->move.data) == 0)
                {
                    gAnalogMoveX = stick->x;
                    gAnalogMoveY = stick->y;
                }
            }
        }

        return kEvent_Continue;
    }
};

static LMInputEventSink gLMInputEventSink;

static void EnsureInputSinkInstalled()
{
    if (gPOVRegisteredSink) return;
    if (!g_inputEventDispatcher || !*g_inputEventDispatcher) return;
    return; // O plugin principal e o unico consumidor de entrada.
    gPOVRegisteredSink = true;
    Log("Input sink installed on InputEventDispatcher=%p", *g_inputEventDispatcher);
}

static void UpdatePOVGateStateMachine()
{
    EnsureInputSinkInstalled();
    HookPOVStateProcessButtons();
}

static void TryFinishPOVRecovery(void* preferredTPS)
{
    if (!gPOVRecovering) return;
    if (IsPOVGateHeldNow()) return;
    if (GetTickCount() < gPOVRecoverBlockUntilMs) return;
    if (IsCameraTransitionNow()) return;
    if (!IsThirdPersonNow()) return;

    const bool aimDisableBuffered = ShouldDisableForAim();
    if (!WantLegendaryMovementForCurrentCamera(aimDisableBuffered))
        return;

    void* tps = preferredTPS ? preferredTPS : (IsTPSFresh() ? gLastTPS : nullptr);
    if (!tps) return;

    SetFreeRotEnabled(tps, true);
    if (gNeedRestoreSavedFreeRot)
    {
        RestoreSavedTPSFreeRot(tps);
        gNeedRestoreSavedFreeRot = false;
    }
    if (gNeedRestoreLMFreeRot)
        RestoreLMFreeRotSnapshot(tps, "POVRecovery");

    gPOVRecovering = false;
    if (gVerbose) Log("POV recovery finished; LM movement can resume");
}

// ---------------------------- Yaw core (TDM-style) ----------------------------
static DWORD gLastYawTickMs = 0;
static DWORD gLastSwimTickMs = 0;
static float gCurrentSwimmingPitch = 0.0f;
static float gDesiredSwimmingPitch = 0.0f;

static void ResetLegendaryMovementTemporalState()
{
    gLastYawTickMs = 0;
    gLastSwimTickMs = 0;
    gLastTPS = nullptr;
    gLastTPSSeenMs = 0;
}

static void SyncLegendaryMovementStateAfterToggle(bool logReason, const char* reason)
{
    UpdatePOVGateStateMachine();

    void* cam = GetPlayerCameraRaw();
    void* cur = cam ? GetCurrentCameraStateRaw(cam) : nullptr;
    const bool aimDisableBuffered = ShouldDisableForAim();
    const bool wantLM = WantLegendaryMovementForThirdPersonState(cur, aimDisableBuffered);

    if (logReason)
    {
        Log("Toggle sync: reason=%s curState=%s cur=%p LM=%d Sheathed=%d Unsheathed=%d wantLM=%d phase=%s transitionBuffered=%d archeryBuffered=%d POVHeld=%d Recovering=%d learnedSheathed=%p learnedUnsheathed=%p managerWasActive=%d",
            reason ? reason : "(null)",
            DescribeCameraState(cur),
            cur,
            gLMEnabled ? 1 : 0,
            gEnableSheathed ? 1 : 0,
            gEnableUnsheathed ? 1 : 0,
            wantLM ? 1 : 0,
            DescribeLMWeaponPhase(GetCurrentLMWeaponPhase()),
            ShouldDisableForWeaponTransition(nullptr) ? 1 : 0,
            aimDisableBuffered ? 1 : 0,
            gPOVHoldLatched ? 1 : 0,
            gPOVRecovering ? 1 : 0,
            gLearnedTPS_Sheathed,
            gLearnedTPS_Unsheathed,
            gManagerLMWasActive ? 1 : 0);
    }

    if (cur && IsThirdPersonNow())
    {
        if (wantLM)
        {
            // Important: do NOT mark LM as already active here.
            // We only arm the state and force the real TPS manager path
            // to execute its "wasLM == false" re-entry on the next call.
            SetFreeRotEnabled(cur, true);
            gNeedOneShotOriginalTPSRearm = true;
            gManagerLMWasActive = false;
        }
        else
        {
            const bool aimOwnershipBoundary = aimDisableBuffered;
            if (gManagerLMWasActive && !gPOVHoldLatched && !gPOVRecovering)
            {
                if (aimOwnershipBoundary && gAimReacquireFromCurrentCamera)
                {
                    gAimReacquirePending = true;
                    ClearLMFreeRotSnapshot("ToggleSyncAimOwnershipYield");
                }
                else
                    SaveLMFreeRotSnapshot(cur, reason ? reason : "ToggleSyncDisable");
            }

            SetFreeRotEnabled(cur, false);
            if (!gPOVHoldLatched && !aimOwnershipBoundary)
                ZeroFreeRotNow(cur);
            gNeedOneShotOriginalTPSRearm = true;
            gManagerLMWasActive = false;
        }
    }
    else
    {
        gManagerLMWasActive = false;
    }

    gLastYawTickMs = 0;
    gLastSwimTickMs = 0;
}

static void RearmLegendaryMovementForCurrentCamera()
{
    gManagerLMWasActive = false;
    gLastYawTickMs = 0;
    gLastSwimTickMs = 0;
}

static inline PlayerCharacter* GetPlayer()
{
    return (g_thePlayer) ? *g_thePlayer : nullptr;
}

// Exact LE reconstruction of TDM's modern IsPlayerAIDriven() engine-state test.
// SSE/TDM signal 1: PlayerCharacter::playerFlags.aiControlledPackage.
//   SkyrimSE 1.6.1179: Player + 0xBE2, bit 0x08 (SetAIDriven REL::ID 40586 / RVA 0x744FC0).
//   TESV 1.9.32:        Player + 0x726, bit 0x08 (SetPlayerAIDriven 0x0073E0C0).
// SSE/TDM signal 2: movementController && !movementController->playerControls.
//   SkyrimSE 1.6.1179: controller + 0x1C5.
//   TESV 1.9.32:        controller + 0xE9; Actor/Player movementController at +0xD0.
static bool IsPlayerAIDriven_TDM_LE()
{
    PlayerCharacter* pc = GetPlayer();
    if (!pc) return false;

    // PERF1: these offsets are the already-validated exact LE AI-control mapping.
    // PlayerCharacter is the engine singleton, so VirtualQuery here only adds
    // syscall overhead to every TPS manager tick.
    const UInt8 aiDrivenFlags = *(UInt8*)((uint8_t*)pc + 0x726);
    if ((aiDrivenFlags & 0x08u) != 0)
        return true;

    void* movementController = *(void**)((uint8_t*)pc + 0xD0);
    if (!movementController)
        return false;

    return *(UInt8*)((uint8_t*)movementController + 0xE9) == 0;
}

static inline float GetActorYaw(PlayerCharacter* pc)
{
    return pc ? *(float*)((uint8_t*)pc + 0x30) : 0.0f;
}

static inline void SetActorYaw(PlayerCharacter* pc, float yaw)
{
    if (pc) *(float*)((uint8_t*)pc + 0x30) = yaw;
}

static inline float GetActorPitch(PlayerCharacter* pc)
{
    return pc ? *(float*)((uint8_t*)pc + 0x28) : 0.0f;
}

static inline void SetActorPitch(PlayerCharacter* pc, float pitch)
{
    if (pc) *(float*)((uint8_t*)pc + 0x28) = pitch;
}

static inline float LerpFloat(float a, float b, float t)
{
    return a + (b - a) * t;
}

static inline float InterpTo(float current, float target, float dt, float speed)
{
    if (speed <= 0.0f) return target;
    float alpha = dt * speed;
    if (alpha < 0.0f) alpha = 0.0f;
    if (alpha > 1.0f) alpha = 1.0f;
    return LerpFloat(current, target, alpha);
}

static inline bool SetActorPitchAbsoluteLE(PlayerCharacter* pc, float desiredPitch)
{
    if (!pc || !IsFinite(desiredPitch)) return false;

    uintptr_t base = 0;
    if (!GetExeBase(base)) return false;

    using FnSetActorPitchAbs = void(__thiscall*)(PlayerCharacter*, float);
    auto fn = (FnSetActorPitchAbs)(base + gSetActorPitchAbsoluteRVA);
    if (fn)
    {
        fn(pc, desiredPitch);
        return true;
    }

    // Fallback: mirror what 0x006AE540 ultimately maintains for the player.
    // Actor::data.angle.x at +0x28, ActorProcessManager* at +0x88,
    // ActorProcessManager::middleProcess at +0x04, pitch backing field at +0x60.
    float* pPitch = (float*)((uint8_t*)pc + 0x28);
    if (IsReadablePtr(pPitch, sizeof(float)))
        *pPitch = desiredPitch;

    void** pProcMan = (void**)((uint8_t*)pc + 0x88);
    if (IsReadablePtr(pProcMan, sizeof(void*)) && *pProcMan)
    {
        void** pMiddle = (void**)((uint8_t*)(*pProcMan) + 0x04);
        if (IsReadablePtr(pMiddle, sizeof(void*)) && *pMiddle)
        {
            float* pStoredPitch = (float*)((uint8_t*)(*pMiddle) + 0x60);
            if (IsReadablePtr(pStoredPitch, sizeof(float)))
                *pStoredPitch = -desiredPitch; // matches 0x006AE540 -> 0x0071F260 path
        }
    }
    return true;
}

static inline float ClampFloat(float v, float lo, float hi)
{
    return (v < lo) ? lo : (v > hi ? hi : v);
}

static inline uint32_t GetActorStateFlags04(PlayerCharacter* pc)
{
    uint32_t* p = (uint32_t*)((uint8_t*)pc + kActorStateFlags04_Off);
    return IsReadablePtr(p, sizeof(uint32_t)) ? *p : 0u;
}

static inline uint32_t GetActorStateFlags08(PlayerCharacter* pc)
{
    uint32_t* p = (uint32_t*)((uint8_t*)pc + kActorStateFlags08_Off);
    return IsReadablePtr(p, sizeof(uint32_t)) ? *p : 0u;
}

static inline uint32_t GetActorWeaponState(PlayerCharacter* pc)
{
    return (GetActorStateFlags08(pc) >> 5) & 0x7u;
}

static inline uint32_t GetActorAttackState(PlayerCharacter* pc)
{
    return (GetActorStateFlags04(pc) >> 28) & 0xFu;
}

static inline bool IsWeaponSheathedNow(PlayerCharacter* pc)
{
    return GetActorWeaponState(pc) == 0u;
}

static inline void* GetEquippedRightObject(PlayerCharacter* pc)
{
    if (!pc) return nullptr;
    void** pProc = (void**)((uint8_t*)pc + kActorProcessManager_Off);
    if (!IsReadablePtr(pProc, sizeof(void*)) || !*pProc) return nullptr;
    void** pRight = (void**)((uint8_t*)(*pProc) + kActorProcessEquippedRight_Off);
    if (!IsReadablePtr(pRight, sizeof(void*))) return nullptr;
    return *pRight;
}

static inline void* GetEquippedLeftObject(PlayerCharacter* pc)
{
    if (!pc) return nullptr;
    void** pProc = (void**)((uint8_t*)pc + kActorProcessManager_Off);
    if (!IsReadablePtr(pProc, sizeof(void*)) || !*pProc) return nullptr;
    void** pLeft = (void**)((uint8_t*)(*pProc) + kActorProcessEquippedLeft_Off);
    if (!IsReadablePtr(pLeft, sizeof(void*))) return nullptr;
    return *pLeft;
}

static inline uint8_t GetFormTypeRaw(void* form)
{
    if (!form) return 0xFFu;
    uint8_t* p = (uint8_t*)((uint8_t*)form + kTESForm_FormType_Off);
    return IsReadablePtr(p, sizeof(uint8_t)) ? *p : 0xFFu;
}

static inline uint8_t GetWeaponTypeRaw(void* weaponForm)
{
    if (!weaponForm) return 0xFFu;
    uint8_t* p = (uint8_t*)((uint8_t*)weaponForm + kTESObjectWEAP_Type_Off);
    return IsReadablePtr(p, sizeof(uint8_t)) ? *p : 0xFFu;
}

static inline bool IsRightHandBowOrCrossbow(PlayerCharacter* pc)
{
    void* right = GetEquippedRightObject(pc);
    if (!right) return false;
    if (GetFormTypeRaw(right) != kFormType_Weapon) return false;

    uint8_t weaponType = GetWeaponTypeRaw(right);
    return weaponType == kWeaponType_Bow ||
           weaponType == kWeaponType_CrossBow ||
           weaponType == kWeaponType_Bow2 ||
           weaponType == kWeaponType_CBow;
}

struct AimStateSnapshot
{
    bool archeryAim;
    bool magicAim;
    UInt32 weaponState;

    AimStateSnapshot() : archeryAim(false), magicAim(false), weaponState(0u) {}
};

static void SampleAimStateHot(AimStateSnapshot& out)
{
    out = AimStateSnapshot();

    PlayerCharacter* pc = GetPlayer();
    if (!pc)
        return;

    // PERF2: one validated ActorState read covers both attack and weapon state.
    uint32_t* statePair = (uint32_t*)((uint8_t*)pc + kActorStateFlags04_Off);
    if (!IsReadablePtr(statePair, sizeof(uint32_t) * 2))
        return;
    const uint32_t flags04 = statePair[0];
    const uint32_t flags08 = statePair[1];
    out.weaponState = (flags08 >> 5) & 0x7u;

    // PERF2: process manager is resolved once; left/right equipped pointers are
    // contiguous in LE (+0x68/+0x6C), so validate/read them together.
    void** pProc = (void**)((uint8_t*)pc + kActorProcessManager_Off);
    if (!IsReadablePtr(pProc, sizeof(void*)) || !*pProc)
        return;

    void** equipped = (void**)((uint8_t*)(*pProc) + kActorProcessEquippedLeft_Off);
    if (!IsReadablePtr(equipped, sizeof(void*) * 2))
        return;

    void* left = equipped[0];
    void* right = equipped[1];
    const uint8_t leftType = GetFormTypeRaw(left);
    const uint8_t rightType = GetFormTypeRaw(right);

    if (right && rightType == kFormType_Weapon)
    {
        const uint8_t weaponType = GetWeaponTypeRaw(right);
        const bool bow =
            weaponType == kWeaponType_Bow ||
            weaponType == kWeaponType_CrossBow ||
            weaponType == kWeaponType_Bow2 ||
            weaponType == kWeaponType_CBow;
        if (bow)
        {
            const uint32_t attackState = (flags04 >> 28) & 0xFu;
            out.archeryAim =
                attackState == kAttackState_BowAttached ||
                (attackState >= kAttackState_BowDraw &&
                 attackState <= kAttackState_BowReleased);
        }
    }

    if (out.weaponState != 0u)
    {
        const bool leftMagic = leftType == kFormType_Spell || leftType == kFormType_Scroll;
        const bool rightMagic = rightType == kFormType_Spell || rightType == kFormType_Scroll;
        out.magicAim =
            (leftMagic && (gLeftAttackHeld || gDualAttackHeld)) ||
            (rightMagic && (gRightAttackHeld || gDualAttackHeld));
    }
}

static inline bool IsArcheryAimNow()
{
    PlayerCharacter* pc = GetPlayer();
    if (!pc) return false;
    if (!IsRightHandBowOrCrossbow(pc)) return false;

    uint32_t attackState = GetActorAttackState(pc);
    if (attackState == kAttackState_BowAttached)
        return true;

    return attackState >= kAttackState_BowDraw && attackState <= kAttackState_BowReleased;
}

static inline bool IsMagicAimNow()
{
    PlayerCharacter* pc = GetPlayer();
    if (!pc || IsWeaponSheathedNow(pc))
        return false;

    const uint8_t leftType = GetFormTypeRaw(GetEquippedLeftObject(pc));
    const uint8_t rightType = GetFormTypeRaw(GetEquippedRightObject(pc));
    const bool leftMagic = leftType == kFormType_Spell || leftType == kFormType_Scroll;
    const bool rightMagic = rightType == kFormType_Spell || rightType == kFormType_Scroll;

    // Equipping magic is not aim. Yield to vanilla only while the cast control
    // for the equipped magic hand is actually held, like bow draw aim.
    return (leftMagic && (gLeftAttackHeld || gDualAttackHeld)) ||
           (rightMagic && (gRightAttackHeld || gDualAttackHeld));
}

static inline UInt32 GetFormIdRaw(const void* form)
{
    if (!form) return 0;
    const UInt32* formId = (const UInt32*)((const uint8_t*)form + kTESForm_FormId_Off);
    return IsReadablePtr(formId, sizeof(UInt32)) ? *formId : 0;
}

static UInt32 ResolveLockOnTargetFormId(UInt32 handle)
{
    TESObjectREFR* refr = ResolveRefrHandle(handle);
    return GetFormIdRaw(refr);
}

static unsigned int BuildTheiaAimKind()
{
    if (IsArcheryAimNow())
        return THEIA_AIM_BOW;
    if (IsMagicAimNow())
        return THEIA_AIM_MAGIC;
    return THEIA_AIM_NONE;
}

static FARPROC ResolveCExport(HMODULE module, const char* name, const char* x86Decorated)
{
    if (!module)
        return nullptr;
    FARPROC proc = GetProcAddress(module, name);
    return proc ? proc : GetProcAddress(module, x86Decorated);
}

static bool TryBindTheiaBridge(bool forceProbe)
{
    if (!gTheiaBridgeEnabled)
        return false;

    if (gTheiaPushState)
        return true;

    const DWORD now = GetTickCount();
    if (!forceProbe && now < gTheiaNextProbeMs)
        return false;
    gTheiaNextProbeMs = now + 2000;

    gTheiaModule = GetModuleHandleA("TheiaLE.dll");
    if (!gTheiaModule)
        return false;

    gTheiaHandshake = (THEIA_BridgeHandshakeFn)ResolveCExport(
        gTheiaModule, "THEIA_BridgeHandshake", "_THEIA_BridgeHandshake");
    gTheiaPushState = (THEIA_PushStateFn)ResolveCExport(
        gTheiaModule, "THEIA_PushState", "_THEIA_PushState");

    unsigned int abi = 0;
    gTheiaBridgeConnected =
        gTheiaPushState &&
        (!gTheiaHandshake ||
         (gTheiaHandshake(&abi) != 0 && abi == THEIA_BRIDGE_ABI_VERSION));

    if (!gTheiaBridgeConnected)
        gTheiaPushState = nullptr;

    Log("THEIA BRIDGE: module=%p handshake=%p push=%p abi=%u connected=%d",
        gTheiaModule, gTheiaHandshake, gTheiaPushState, abi,
        gTheiaBridgeConnected ? 1 : 0);
    return gTheiaBridgeConnected;
}

static void BuildTheiaCameraState(TheiaExternalCameraState& state)
{
    memset(&state, 0, sizeof(state));
    state.abiVersion = THEIA_BRIDGE_ABI_VERSION;
    state.structSize = sizeof(state);

    const bool externalLockOnActive = IsExternalLockOnActive();
    const bool lockOnActive = gLockOnActive || externalLockOnActive;
    const UInt32 lockOnHandle =
        gLockOnActive && gLockOnTargetHandle
            ? gLockOnTargetHandle
            : (externalLockOnActive ? GetExternalLockOnTargetHandle() : 0);
    state.lockOnActive = lockOnActive ? 1 : 0;
    state.lockOnTargetFormId =
        lockOnActive ? ResolveLockOnTargetFormId(lockOnHandle) : 0;

    PlayerCharacter* pc = GetPlayer();
    state.weaponDrawnKnown = pc ? 1 : 0;
    state.weaponDrawn = (pc && !IsWeaponSheathedNow(pc)) ? 1 : 0;
    state.aimKind = BuildTheiaAimKind();

    // Build 33: exact LE race-form mapping. This remains a state report only;
    // Theia decides its own camera/FOV ownership policy.
    state.beastFormKnown = pc ? 1 : 0;
    state.beastForm = (pc && GetPlayerBeastFormLE(nullptr)) ? 1 : 0;
}

static void UpdateTheiaBridge(bool forceProbe)
{
    if (!gTheiaBridgeEnabled)
    {
        gTheiaBridgeConnected = false;
        gTheiaPushState = nullptr;
        gTheiaLastStateValid = false;
        gTheiaStateDirty = true;
        gTheiaNextStateSampleMs = 0;
        return;
    }

    if (!TryBindTheiaBridge(forceProbe))
        return;

    const DWORD now = GetTickCount();
    if (!forceProbe &&
        gTheiaLastStateValid &&
        !gTheiaStateDirty &&
        now < gTheiaNextStateSampleMs)
        return;

    gTheiaNextStateSampleMs = now + kTheiaStateSampleIntervalMs;

    TheiaExternalCameraState state{};
    BuildTheiaCameraState(state);
    if (!forceProbe &&
        gTheiaLastStateValid &&
        memcmp(&state, &gTheiaLastState, sizeof(state)) == 0)
    {
        gTheiaStateDirty = false;
        return;
    }

    __try
    {
        gTheiaPushState(&state);
        gTheiaLastState = state;
        gTheiaLastStateValid = true;
        gTheiaStateDirty = false;
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        gTheiaPushState = nullptr;
        gTheiaBridgeConnected = false;
        gTheiaLastStateValid = false;
        gTheiaStateDirty = true;
        gTheiaNextStateSampleMs = 0;
        gTheiaNextProbeMs = GetTickCount() + 2000;
    }
}

static inline bool ShouldDisableForAimSampled(bool archeryAimNow, bool magicAimNow, bool horseCameraNow)
{
    // PERF2: same proven Build 27/33 aim semantics, but callers that already
    // sampled bow/magic/camera state can reuse that sample instead of walking
    // equipped objects and camera state again in the same hot path.
    const UInt32 now = GetTickCount();
    bool archeryBlocked = false;
    bool magicBlocked = false;

    const bool archeryVanilla = horseCameraNow ? gDisableOnHorseArcheryAim : true;
    if (archeryVanilla && archeryAimNow)
    {
        gArcheryAimDisableUntilMs = now + gArcheryAimReleaseMs;
        archeryBlocked = true;
    }
    else
    {
        archeryBlocked = archeryVanilla && now < gArcheryAimDisableUntilMs;
        if (!archeryVanilla)
            gArcheryAimDisableUntilMs = 0;
    }

    if (gMagicAimVanillaMode && magicAimNow)
    {
        gMagicAimDisableUntilMs = now + gMagicAimReleaseMs;
        magicBlocked = true;
    }
    else
    {
        magicBlocked = gMagicAimVanillaMode && now < gMagicAimDisableUntilMs;
        if (!gMagicAimVanillaMode)
            gMagicAimDisableUntilMs = 0;
    }

    return archeryBlocked || magicBlocked;
}

static inline bool ShouldDisableForAim()
{
    CameraStateSnapshot camera;
    const bool haveCamera = SampleCameraStateSnapshot(camera);
    return ShouldDisableForAimSampled(
        IsArcheryAimNow(),
        IsMagicAimNow(),
        haveCamera && camera.horse);
}

static inline bool IsVanillaAimNowSampled(bool archeryAimNow, bool magicAimNow, bool horseCameraNow)
{
    if (horseCameraNow)
        return archeryAimNow && gDisableOnHorseArcheryAim;

    return archeryAimNow || (gMagicAimVanillaMode && magicAimNow);
}

static inline bool IsVanillaAimNow(bool archeryAimNow, bool magicAimNow)
{
    CameraStateSnapshot camera;
    const bool haveCamera = SampleCameraStateSnapshot(camera);
    return IsVanillaAimNowSampled(archeryAimNow, magicAimNow, haveCamera && camera.horse);
}

static inline bool ShouldCharacterFollowCameraForVanillaAim(bool archeryAimNow, bool magicAimNow)
{
    if (IsHorseCameraNow())
        return false;

    if (archeryAimNow && gArcheryAimFollowMode == kAimFollow_CharacterFollowsCamera)
        return true;

    if (gMagicAimVanillaMode && magicAimNow &&
        gMagicAimFollowMode == kAimFollow_CharacterFollowsCamera)
        return true;

    return false;
}

static void ApplyVanillaAimEntryFollowPolicy(void* tps, bool archeryAimNow, bool magicAimNow)
{
    if (!tps || !gEnableYaw || !ShouldCharacterFollowCameraForVanillaAim(archeryAimNow, magicAimNow))
        return;

    PlayerCharacter* pc = GetPlayer();
    if (!pc || !EnsureTPSPointersReadable(tps))
        return;

    float* frx = TPS_FreeRotX(tps);
    const float freeRotX = *frx;
    if (!IsFinite(freeRotX))
        return;

    // Vanilla mode removes directional movement. For "Character follows camera"
    // preserve the current camera world heading at the ownership boundary by
    // rotating the body into the current freeRotation offset before vanilla TPS
    // takes over. The equal/opposite freeRotation compensation prevents a camera
    // snap. "Camera follows character" deliberately skips this and lets vanilla
    // recenter behind the actor.
    const float delta = WrapPi(freeRotX);
    if (fabsf(delta) < 0.0001f)
        return;

    float actorYaw = GetActorYaw(pc);
    if (!IsFinite(actorYaw))
        actorYaw = 0.0f;

    SetActorYaw(pc, WrapTwoPi(actorYaw + delta));
    *frx = WrapPi(freeRotX - delta);
    gLastYawTickMs = 0;

    if (gVerbose)
        Log("Aim vanilla entry: character follows camera delta=%.4f", delta);
}

static inline bool IsPlayerSwimming(PlayerCharacter* pc)
{
    if (!pc) return false;
    // PERF1: PlayerCharacter singleton + validated ActorState offset; avoid a
    // VirtualQuery syscall in the swimming hot path.
    const UInt32 flags04 = *(UInt32*)((uint8_t*)pc + 0x68);
    return ((flags04 & 0x400u) != 0); // ActorState::kState_Swimming
}

static void ApplySwimmingDive(void* tps)
{
    if (!gEnableSwimDive || !tps) return;

    PlayerCharacter* pc = GetPlayer();
    if (!pc) return;

    // PERF2: the overwhelmingly common path is "not swimming". Test the exact
    // PlayerCharacter swimming flag first so normal third-person locomotion pays
    // no camera-state VirtualQuery chain for a feature that cannot run.
    if (!IsPlayerSwimming(pc))
    {
        gLastSwimTickMs = 0;
        gDesiredSwimmingPitch = 0.0f;
        gCurrentSwimmingPitch = 0.0f;
        return;
    }

    CameraStateSnapshot camera;
    if (!SampleCameraStateSnapshot(camera) || camera.firstPerson || !camera.thirdPerson)
        return;

    float* frx = TPS_FreeRotX(tps);
    float* fry = TPS_FreeRotY(tps);
    if (!EnsureTPSPointersReadable(tps)) return;
    if (!IsFinite(*frx) || !IsFinite(*fry)) return;

    float currentPitch = GetActorPitch(pc);
    if (!IsFinite(currentPitch)) return;

    float inX = 0.0f, inY = 0.0f;
    BuildCurrentMoveInput(inX, inY);
    float moveMag = sqrtf(inX * inX + inY * inY);
    bool hasMovement = IsFinite(moveMag) && moveMag >= gSwimMoveDeadZone;

    const float kPi = 3.14159265358979323846f;
    const float movePitch = gSwimMovePitchDeg * (kPi / 180.0f);
    const float idlePitch = gSwimIdlePitchDeg * (kPi / 180.0f);

    bool upHeld = gSwimUseJumpUp && gJumpHeld;
    bool downHeld = gSwimUseSneakDown && gSneakHeld;
    if (upHeld && downHeld) {
        upHeld = false;
        downHeld = false;
    }

    if (upHeld || downHeld)
    {
        gDesiredSwimmingPitch = upHeld
            ? (hasMovement ? -movePitch : -idlePitch)
            : (hasMovement ? movePitch : idlePitch);

        if (gSwimForceForwardOnVertical && gLastMoveData)
        {
            float* mvx = (float*)((uintptr_t)gLastMoveData + gMoveVecX);
            float* mvy = (float*)((uintptr_t)gLastMoveData + gMoveVecY);
            if (IsReadablePtr(mvx, sizeof(float)) && IsReadablePtr(mvy, sizeof(float)))
            {
                *mvx = 0.0f;
                *mvy = 1.0f;
            }
        }
    }
    else if (hasMovement)
    {
        gDesiredSwimmingPitch = (currentPitch - *fry) * cosf(fabsf(*frx));
    }
    else
    {
        gDesiredSwimmingPitch = 0.0f;
    }

    gDesiredSwimmingPitch = ClampFloat(gDesiredSwimmingPitch, -idlePitch, idlePitch);

    DWORD now = GetTickCount();
    float dt = 0.016f;
    if (gLastSwimTickMs != 0)
    {
        DWORD dms = now - gLastSwimTickMs;
        if (dms < 250)
            dt = (float)dms / 1000.0f;
    }
    gLastSwimTickMs = now;

    gCurrentSwimmingPitch = InterpTo(gCurrentSwimmingPitch, gDesiredSwimmingPitch, dt, gSwimPitchInterpSpeed);
    float desiredPitch = gCurrentSwimmingPitch;

    float pitchDelta = desiredPitch - currentPitch;
    if (!IsFinite(pitchDelta) || fabsf(pitchDelta) < 0.0001f) return;

    if (!SetActorPitchAbsoluteLE(pc, desiredPitch))
        return;

    *fry += pitchDelta;

    if (gVerbose)
    {
        Log("SwimDive: up=%d down=%d move=(%.2f,%.2f) mag=%.2f cur=%.3f want=%.3f new=%.3f d=%.3f fr=(%.3f,%.3f)",
            upHeld ? 1 : 0, downHeld ? 1 : 0, inX, inY, moveMag,
            currentPitch, gDesiredSwimmingPitch, desiredPitch, pitchDelta, *frx, *fry);
    }
}

static void ApplyTDMYawFromInput(void* tps, float inX, float inY)
{
    if (!gEnableYaw || DU_TargetOwnsRotation()) return;
    if (ShouldYieldCameraCompatibility("Yaw")) return;
    if (!tps) return;

    PlayerCharacter* pc = GetPlayer();
    if (!pc) return;

    float* frxPtr = TPS_FreeRotX(tps);
    if (!EnsureTPSPointersReadable(tps)) return;

    float freeRotX = *frxPtr;
    if (!IsFinite(freeRotX)) return;

    float len = sqrtf(inX * inX + inY * inY);
    if (!IsFinite(len) || len < gYawDeadZone) return;

    DWORD now = GetTickCount();
    float dt = 0.016f;
    if (gLastYawTickMs != 0)
    {
        DWORD dms = now - gLastYawTickMs;
        if (dms < 250) dt = (float)dms / 1000.0f;
    }
    gLastYawTickMs = now;

    float cx = inX;
    float cy = inY;
    Rotate2D(cx, cy, -freeRotX);

    float rel = atan2f(cx, cy);
    float actorYaw = GetActorYaw(pc);
    if (!IsFinite(actorYaw)) actorYaw = 0.0f;

    float desired = WrapTwoPi(actorYaw + rel);
    float delta = WrapPi(desired - actorYaw);

    float maxRadPerSec = (gYawMaxDegPerSec * 3.14159265358979323846f) / 180.0f;
    float maxStep = maxRadPerSec * dt;
    if (delta > maxStep) delta = maxStep;
    if (delta < -maxStep) delta = -maxStep;

    float newYaw = WrapTwoPi(actorYaw + delta);
    SetActorYaw(pc, newYaw);

    if (gYawCompensateFreeRot)
    {
        float newFRX = WrapPi(freeRotX - delta);
        *frxPtr = newFRX;
    }

    if (gVerbose)
    {
        Log("Yaw: in=(%.3f,%.3f) len=%.3f frx=%.3f rel=%.3f yaw=%.3f->%.3f delta=%.3f",
            inX, inY, len, freeRotX, rel, actorYaw, newYaw, delta);
    }
}

// ---------------------------- LegendaryMovement movement gate ----------------------------
static bool gRuntimeDisableLM = false;

static bool ShouldDisableLegendaryMovementMovement(void* data, CameraStateSnapshot* cameraOut)
{
    (void)data;
    if (cameraOut)
        *cameraOut = CameraStateSnapshot();

    // TDM: AI-driven => directional movement is false and vanilla movement wins.
    if (IsPlayerAIDriven_TDM_LE())
        return true;

    if (ShouldYieldCameraCompatibility("MoveGate"))
        return true;

    UpdatePOVGateStateMachine();
    TryFinishPOVRecovery(nullptr);

    // PERF2: one validated camera sample replaces the separate FP/TP/transition
    // queries plus the later horse check in RewriteMoveVecAndYaw.
    CameraStateSnapshot camera;
    if (!SampleCameraStateSnapshot(camera))
        return true;
    if (cameraOut)
        *cameraOut = camera;

    if (camera.firstPerson || !camera.thirdPerson || camera.transition)
        return true;

    if (IsPOVGateHeldNow())
        return true;

    if (gPOVRecovering)
        return true;

    // While external Lock On is active, Coeus releases LM movement/yaw ownership.
    if (ShouldExternalLockOnDisableLM("MoveGate"))
        return true;

    AimStateSnapshot aim;
    SampleAimStateHot(aim);
    const bool archeryDisableBuffered =
        ShouldDisableForAimSampled(aim.archeryAim, aim.magicAim, camera.horse);
    const LMWeaponPhase weaponPhase = LMWeaponPhaseFromState(aim.weaponState);
    if (!WantLegendaryMovementForThirdPersonStateSampled(
            camera.current, archeryDisableBuffered, weaponPhase))
        return true;

    return false;
}

static inline bool IsLegendaryMovementMoveActiveNow(void* data, CameraStateSnapshot* cameraOut)
{
    gRuntimeDisableLM = ShouldDisableLegendaryMovementMovement(data, cameraOut);
    return gLMEnabled && DU_CoeusAllowed() && !gForceDisableLM && !gRuntimeDisableLM;
}

static volatile LONG gMoveCalls = 0, gMoveAllowed = 0, gMoveYaw = 0, gMoveGate = 0;
extern "C" void __cdecl DU_CoeusMoveStats(LONG* calls, LONG* allowed, LONG* yaw, LONG* gate)
{
    *calls = InterlockedCompareExchange(&gMoveCalls, 0, 0);
    *allowed = InterlockedCompareExchange(&gMoveAllowed, 0, 0);
    *yaw = InterlockedCompareExchange(&gMoveYaw, 0, 0);
    *gate = InterlockedCompareExchange(&gMoveGate, 0, 0);
}
static void RewriteMoveVecAndYaw(void* data)
{
    InterlockedIncrement(&gMoveCalls);
    if (!data) { InterlockedExchange(&gMoveGate, 1); return; }
    if (DU_TargetOwnsRotation()) { InterlockedExchange(&gMoveGate, 2); return; }
    CameraStateSnapshot camera;
    if (!IsLegendaryMovementMoveActiveNow(data, &camera)) { InterlockedExchange(&gMoveGate, 3); return; }
    if (camera.horse) { InterlockedExchange(&gMoveGate, 4); return; }
    InterlockedIncrement(&gMoveAllowed);
    float* x = (float*)((uintptr_t)data + gMoveVecX);
    float* y = (float*)((uintptr_t)data + gMoveVecY);
    if (!IsReadablePtr(x, sizeof(float) * 2) || !IsFinite(*x) || !IsFinite(*y))
    { InterlockedExchange(&gMoveGate, 5); return; }
    void* tps = IsTPSFresh() ? gLastTPS : nullptr;
    if (tps && gDecoupleCam && gEnableYaw)
    {
        InterlockedIncrement(&gMoveYaw);
        ApplyTDMYawFromInput(tps, *x, *y);
        InterlockedExchange(&gMoveGate, 6);
    }
    else InterlockedExchange(&gMoveGate, 7);
    if (gAlwaysForward)
    {
        float magnitude = sqrtf(*x * *x + *y * *y);
        if (IsFinite(magnitude)) { *x = 0.0f; *y = magnitude > 1.0f ? 1.0f : magnitude; }
    }
}
// ---------------------------- Movement hook ----------------------------
using FnMoveProc = void(__thiscall*)(void*, void*, void*);

static void* gMoveOrig2 = nullptr;
static void* gMoveOrig4 = nullptr;

static void __fastcall Hook_MoveThumb(void* self, void*, void* ev, void* data)
{
    auto orig = (FnMoveProc)gMoveOrig2;
    if (orig) orig(self, ev, data);
    RewriteMoveVecAndYaw(data);
}

static void __fastcall Hook_MoveButton(void* self, void*, void* ev, void* data)
{
    auto orig = (FnMoveProc)gMoveOrig4;
    if (orig) orig(self, ev, data);
    RewriteMoveVecAndYaw(data);
}

static bool HookMovement()
{
    uintptr_t base = 0;
    if (!GetExeBase(base)) return false;

    void** mvV = (void**)(base + gMovementVtblRVA);
    Log("Movement vtable=%p (RVA=0x%08X)", mvV, gMovementVtblRVA);
    if (!IsReadablePtr(mvV, sizeof(void*) * 8)) return false;

    if (!PatchVFunc(mvV, 2, (void*)&Hook_MoveThumb, &gMoveOrig2)) return false;
    if (!PatchVFunc(mvV, 4, (void*)&Hook_MoveButton, &gMoveOrig4))
    {
        PatchVFunc(mvV, 2, gMoveOrig2, nullptr);
        return false;
    }

    Log("Movement hooks OK: orig2=%p orig4=%p", gMoveOrig2, gMoveOrig4);
    return true;
}

// ---------------------------- ThirdPersonState manager hook ----------------------------
using FnTPSBool = void(__thiscall*)(void*, bool);
static void* gTPS_OrigManager = nullptr;

static void CallOriginalTPSManagerIfAvailable(void* tps, bool weaponSheathed)
{
    auto orig = (FnTPSBool)gTPS_OrigManager;
    if (orig)
        orig(tps, weaponSheathed);
}

static void __fastcall Hook_TPS_Manager(void* tps, void*, bool weaponSheathed)
{
    // Third-person camera manager remains free of TK Dodge polling in Build 37.
    // Dodge admission is owned by Coeus' cooldown/input state and the graph event result.


    auto orig = (FnTPSBool)gTPS_OrigManager;

    // TDM: IsFreeCamera() is false while AI-driven, so ThirdPersonState delegates to vanilla.
    // Do this before any Coeus freeRotation / soft-look / manager ownership writes.
    if (!DU_CoeusAllowed() && !gManagerLMWasActive) { if (orig) orig(tps, weaponSheathed); return; }
    if (IsPlayerAIDriven_TDM_LE())
    {
        if (orig)
            orig(tps, weaponSheathed);
        return;
    }

    if (weaponSheathed)
        gLearnedTPS_Sheathed = tps;
    else
        gLearnedTPS_Unsheathed = tps;

    gLastTPS = tps;
    gLastTPSSeenMs = GetTickCount();
    gLastTPSWasSheathed = weaponSheathed;

    UpdatePOVGateStateMachine();

    CameraStateSnapshot tpsCamera;
    const bool haveTPSCamera = SampleCameraStateSnapshot(tpsCamera);
    AimStateSnapshot tpsAim;
    SampleAimStateHot(tpsAim);
    const bool isArcheryAimNow = tpsAim.archeryAim;
    const bool isMagicAimNow = tpsAim.magicAim;
    const bool vanillaAimNow = IsVanillaAimNowSampled(
        isArcheryAimNow, isMagicAimNow, haveTPSCamera && tpsCamera.horse);
    const bool aimDisableBuffered = ShouldDisableForAimSampled(
        isArcheryAimNow, isMagicAimNow, haveTPSCamera && tpsCamera.horse);
    const bool weaponStateChanged = (gLastWeaponWasSheathedForSave != weaponSheathed);
    const bool archeryStateChanged = (gWasArcheryAimLastFrame != isArcheryAimNow);
    const bool magicStateChanged = (gWasMagicAimLastFrame != isMagicAimNow);
    const bool vanillaAimEntered = vanillaAimNow && !gWasVanillaAimLastFrame;

    if (gVerbose && (weaponStateChanged || archeryStateChanged || magicStateChanged))
    {
        float rx = 0.0f, ry = 0.0f;
        float* x = TPS_FreeRotX(tps);
        float* y = TPS_FreeRotY(tps);
        if (IsReadablePtr(x, sizeof(float))) rx = *x;
        if (IsReadablePtr(y, sizeof(float))) ry = *y;
        const LMWeaponPhase logPhase = LMWeaponPhaseFromState(tpsAim.weaponState);
        Log("TPS transition: weaponChange=%d archeryChange=%d magicChange=%d aimBuffered=%d transitionBuffered=%d phase=%s freeRotNow=(%.3f, %.3f)",
            weaponStateChanged ? 1 : 0, archeryStateChanged ? 1 : 0, magicStateChanged ? 1 : 0, aimDisableBuffered ? 1 : 0, ShouldDisableForWeaponTransitionSampled(logPhase) ? 1 : 0, DescribeLMWeaponPhase(logPhase), rx, ry);
    }

    gLastWeaponWasSheathedForSave = weaponSheathed;

    const LMWeaponPhase weaponPhase = LMWeaponPhaseFromState(tpsAim.weaponState);
    const bool transitionDisableBuffered = ShouldDisableForWeaponTransitionSampled(weaponPhase);
    const bool stateEnabled = IsThirdPersonModeEnabledForPhase(weaponPhase);
    const bool externalLockOnActive = ShouldExternalLockOnDisableLM("TPSManager");
    const bool cameraCompatYield = ShouldYieldCameraCompatibility("TPSManager");
    const bool wantLM = gLMEnabled && DU_CoeusAllowed() && !gForceDisableLM && gDecoupleCam && stateEnabled &&
        !aimDisableBuffered && !transitionDisableBuffered && !externalLockOnActive && !cameraCompatYield;
    const bool wasLM = gManagerLMWasActive;

    if (wasLM && vanillaAimEntered)
        ApplyVanillaAimEntryFollowPolicy(tps, isArcheryAimNow, isMagicAimNow);

    gWasArcheryAimLastFrame = isArcheryAimNow;
    gWasMagicAimLastFrame = isMagicAimNow;
    gWasVanillaAimLastFrame = vanillaAimNow;

    if (!wantLM)
    {
        const bool aimDisable = gAimReacquireFromCurrentCamera &&
            (vanillaAimNow || aimDisableBuffered);
        // External camera owners must always resume from the camera they leave on
        // screen. Reuse the proven AimReacquirePending re-entry path rather than
        // restoring/zeroing a pre-dialogue or pre-Enhanced-Camera snapshot.
        const bool externalCameraDisable = cameraCompatYield;
        const bool reacquireFromCurrentCamera = aimDisable || externalCameraDisable;

        if (wasLM && !gPOVHoldLatched && !gPOVRecovering)
        {
            if (reacquireFromCurrentCamera)
            {
                gAimReacquirePending = true;
                ClearLMFreeRotSnapshot(externalCameraDisable ? "ExternalCameraOwnershipYield" : "AimCameraOwnershipYield");
            }
            else
            {
                SaveLMFreeRotSnapshot(tps, "TPSManagerDisable");
            }
        }

        SetFreeRotEnabled(tps, false);
        if (wasLM && !gPOVHoldLatched)
        {
            if (!reacquireFromCurrentCamera)
                ZeroFreeRotNow(tps);
            gLastYawTickMs = 0;
            gLastSwimTickMs = 0;
        }

        gNeedOneShotOriginalTPSRearm = true;
        gManagerLMWasActive = false;

        if (orig)
            orig(tps, weaponSheathed);
        return;
    }

    bool didOneShotOrigRearm = false;
    if (!wasLM && gNeedOneShotOriginalTPSRearm && orig)
    {
        orig(tps, weaponSheathed);
        didOneShotOrigRearm = true;
    }

    SetFreeRotEnabled(tps, true);
    if (!wasLM && !gPOVHoldLatched && !gPOVRecovering)
    {
        if (gAimReacquirePending)
        {
            // Aim/external camera ownership moves the camera intentionally. Never
            // restore the old freeRot snapshot; adopt the visible camera as baseline.
            ClearLMFreeRotSnapshot("CameraReacquireCurrent");
            gAimReacquirePending = false;
        }
        else if (gNeedRestoreLMFreeRot)
            RestoreLMFreeRotSnapshot(tps, "TPSManagerEnable");
        else if (gZeroFreeRotOnEnable)
            ZeroFreeRotNow(tps);

        gLastYawTickMs = 0;
        gLastSwimTickMs = 0;

        if (gVerbose)
            Log("TPS re-entry: LM rearmed by manager; restorePending=%d aimReacquire=%d oneShotOrig=%d phase=%s transitionBuffered=%d",
                gNeedRestoreLMFreeRot ? 1 : 0, gAimReacquirePending ? 1 : 0, didOneShotOrigRearm ? 1 : 0, DescribeLMWeaponPhase(weaponPhase), transitionDisableBuffered ? 1 : 0);
    }

    gNeedOneShotOriginalTPSRearm = false;
    gManagerLMWasActive = true;

    TryFinishPOVRecovery(tps);


    if (!gPOVHoldLatched && !gPOVRecovering)
        ; // O alvo e controlado pelo Dragonborn Unleashed.

    if (gVerbose)
    {
        float frx = 0.f, fry = 0.f;
        float* x = TPS_FreeRotX(tps);
        float* y = TPS_FreeRotY(tps);
        if (IsReadablePtr(x, sizeof(float))) frx = *x;
        if (IsReadablePtr(y, sizeof(float))) fry = *y;

        uint32_t flags = 0;
        uint32_t* pFlags = (uint32_t*)((uint8_t*)tps + 0x7C);
        if (IsReadablePtr(pFlags, sizeof(uint32_t))) flags = *pFlags;
        int freeRotBool = -1;
        bool* pFreeRotBool = TPS_FreeRotEnabledBool(tps);
        if (IsReadablePtr(pFreeRotBool, sizeof(bool))) freeRotBool = *pFreeRotBool ? 1 : 0;

        Log("TPS OVERRIDE: tps=%p sheathedParam=%d phase=%s wantLM=%d wasLM=%d freeRot(%.3f,%.3f) flags@+0x7C=0x%08X freeRotEnabled@+0x%X=%d archeryAim=%d archeryBuffered=%d transitionBuffered=%d enabled=%d learnedSheathed=%p learnedUnsheathed=%p",
            tps, weaponSheathed ? 1 : 0, DescribeLMWeaponPhase(weaponPhase), wantLM ? 1 : 0, wasLM ? 1 : 0, frx, fry, flags, gTPS_FreeRotEnabled_Off, freeRotBool,
            isArcheryAimNow ? 1 : 0, aimDisableBuffered ? 1 : 0, transitionDisableBuffered ? 1 : 0,
            stateEnabled ? 1 : 0,
            gLearnedTPS_Sheathed,
            gLearnedTPS_Unsheathed);
    }

    if (gSkipManagerOriginal)
        return;

    if (orig)
        orig(tps, weaponSheathed);
}

static bool HookThirdPerson()
{
    uintptr_t base = 0;
    if (!GetExeBase(base)) return false;

    void** tpV = (void**)(base + gThirdPersonVtblRVA);
    Log("ThirdPersonState vtable=%p (RVA=0x%08X)", tpV, gThirdPersonVtblRVA);
    if (!IsReadablePtr(tpV, sizeof(void*) * 24)) return false;

    if (!PatchVFunc(tpV, gThirdPersonManagerIndex, (void*)&Hook_TPS_Manager, &gTPS_OrigManager))
        return false;

    Log("ThirdPerson manager hook OK: vfunc[%d] orig=%p", gThirdPersonManagerIndex, gTPS_OrigManager);
    return true;
}


// ---------------------------- Horse camera core (LE) ----------------------------
using FnHorseVoid = void(__thiscall*)(void*);
using FnHorseLook = void(__thiscall*)(void*, NiPoint2*);
using FnSetEulerRotation = void(__thiscall*)(void*, float, float, float);

static void* gHorseOrigOnEnter = nullptr;
static void* gHorseOrigOnExit = nullptr;
static void* gHorseOrigUpdateRot = nullptr;
static void* gHorseOrigHandleLook = nullptr;

static bool  gHaveSavedHorseCamera = false;
static float gSavedHorseAbsYaw = 0.0f;
static float gSavedHorsePitch = 0.0f;

static inline float* Horse_FreeRotX(void* s) { return (float*)((uint8_t*)s + gHorseFreeRotXOff); }
static inline float* Horse_FreeRotY(void* s) { return (float*)((uint8_t*)s + gHorseFreeRotYOff); }
static inline uint8_t* Horse_FreeRotEnabled(void* s) { return (uint8_t*)((uint8_t*)s + gHorseFreeRotEnabledOff); }
static inline float* Horse_CurrentDirection(void* s) { return (float*)((uint8_t*)s + gHorseCurrentDirectionOff); }
static inline void* Horse_RotationObj(void* s) { return (void*)((uint8_t*)s + gHorseRotObjOff); }

static void* gValidatedHorseState = nullptr;

static inline bool HorsePointersReadableRaw(void* s)
{
    return s &&
        IsReadablePtr(Horse_FreeRotX(s), sizeof(float)) &&
        IsReadablePtr(Horse_FreeRotY(s), sizeof(float)) &&
        IsReadablePtr(Horse_FreeRotEnabled(s), sizeof(uint8_t)) &&
        IsReadablePtr(Horse_CurrentDirection(s), sizeof(float)) &&
        IsReadablePtr(Horse_RotationObj(s), 0x18);
}

static inline bool EnsureHorsePointersReadable(void* s)
{
    // PERF1: HorseCameraState is persistent for the mounted camera lifetime.
    // Validate a new state once, then trust the same engine-owned object until
    // OnExit clears it instead of doing five VirtualQuery calls every update.
    if (!s) return false;
    if (s == gValidatedHorseState) return true;
    if (!HorsePointersReadableRaw(s)) return false;
    gValidatedHorseState = s;
    return true;
}

static inline void ClearValidatedHorseState(void* s)
{
    if (!s || s == gValidatedHorseState)
        gValidatedHorseState = nullptr;
}

static inline FnSetEulerRotation GetSetEulerRotation()
{
    static FnSetEulerRotation sFn = nullptr;
    if (!sFn)
    {
        uintptr_t base = 0;
        if (!GetExeBase(base)) return nullptr;
        sFn = (FnSetEulerRotation)(base + gSetEulerRotationRVA);
    }
    return sFn;
}

static void RebuildHorseRotation(void* horseState, float heading)
{
    FnSetEulerRotation fn = GetSetEulerRotation();
    if (!fn || !EnsureHorsePointersReadable(horseState)) return;

    float* frx = Horse_FreeRotX(horseState);
    float* fry = Horse_FreeRotY(horseState);
    if (!IsFinite(*frx) || !IsFinite(*fry) || !IsFinite(heading)) return;

    fn(Horse_RotationObj(horseState), -*fry, 0.0f, WrapTwoPi(heading + *frx));
}

static inline bool IsHorseAimBypassRuntimeReady()
{
    void* cam = GetPlayerCameraRaw();
    if (!cam)
        return false;

    void* cur = GetCurrentCameraStateRaw(cam);
    if (!cur)
        return false;

    PlayerCharacter* pc = GetPlayer();
    if (!pc)
        return false;

    return true;
}

static inline bool ShouldBypassHorseDirectionalForVanillaAim()
{
    // External LockOn owns HorseCamera while mounted lock is active. Do not hand
    // HorseCamera back to vanilla aim in the middle of that ownership window.
    if (IsExternalLockOnActive())
        return false;

    if (!IsHorseAimBypassRuntimeReady())
        return false;

    if (!IsHorseCameraNow())
        return false;

    if (!gEnableHorseDirectional || !gLMEnabled || gForceDisableLM || !gDecoupleCam)
        return false;

    return ShouldDisableForAim();
}

static void __fastcall Hook_Horse_OnEnter(void* horseState, void*)
{
    auto orig = (FnHorseVoid)gHorseOrigOnEnter;
    if (orig) orig(horseState);

    // Mounted lock-on owns this window. Leave HorseCamera in vanilla state;
    // use the same LM release gate as on-foot (including the short release block).
    if (ShouldExternalLockOnDisableLM("HorseEnter"))
        return;

    if (!horseState || !gEnableHorseDirectional || !gLMEnabled || gForceDisableLM || !gDecoupleCam)
        return;

    if (!EnsureHorsePointersReadable(horseState))
        return;

    uint8_t* enabled = Horse_FreeRotEnabled(horseState);
    float* frx = Horse_FreeRotX(horseState);
    float* fry = Horse_FreeRotY(horseState);
    float* dir = Horse_CurrentDirection(horseState);

    *enabled = 1;

    float heading = 0.0f;
    PlayerCharacter* pc = GetPlayer();
    if (pc) {
        heading = GetActorYaw(pc);
        if (!IsFinite(heading))
            heading = 0.0f;
    }

    *dir = heading;

    if (gHaveSavedHorseCamera) {
        *frx = WrapPi(gSavedHorseAbsYaw - heading);
        if (IsFinite(gSavedHorsePitch))
            *fry = gSavedHorsePitch;
        RebuildHorseRotation(horseState, heading);
    }

    if (gVerbose) {
        Log("Horse OnEnter: state=%p heading=%.3f saved=%d freeRot=(%.3f,%.3f)",
            horseState, heading, gHaveSavedHorseCamera ? 1 : 0, *frx, *fry);
    }
}

static void __fastcall Hook_Horse_OnExit(void* horseState, void*)
{
    if (horseState && EnsureHorsePointersReadable(horseState)) {
        float* frx = Horse_FreeRotX(horseState);
        float* fry = Horse_FreeRotY(horseState);
        float* dir = Horse_CurrentDirection(horseState);

        if (IsFinite(*frx) && IsFinite(*fry) && IsFinite(*dir)) {
            gSavedHorseAbsYaw = WrapTwoPi(*dir + *frx);
            gSavedHorsePitch = *fry;
            gHaveSavedHorseCamera = true;

            if (gVerbose) {
                Log("Horse OnExit save: dir=%.3f frx=%.3f absYaw=%.3f fry=%.3f",
                    *dir, *frx, gSavedHorseAbsYaw, gSavedHorsePitch);
            }
        }
    }

    auto orig = (FnHorseVoid)gHorseOrigOnExit;
    if (orig) orig(horseState);
    ClearValidatedHorseState(horseState);
}

static void __fastcall Hook_Horse_UpdateRotation(void* horseState, void*)
{
    auto orig = (FnHorseVoid)gHorseOrigUpdateRot;
    if (!orig) return;

    // Same ownership rule as on-foot LM: active external lock-on disables the
    // Coeus directional layer. Run vanilla HorseCamera update once and do not
    // restore/compensate Coeus freeRotation afterward.
    const bool externalLockActive = IsExternalLockOnActive();
    static bool sHorseLockOwnerLast = false;
    if (externalLockActive != sHorseLockOwnerLast)
    {
        Log("HORSE LOCKON OWNER: external=%d target=0x%08X -> CoeusHorseDirectional=%s",
            externalLockActive ? 1 : 0,
            externalLockActive ? GetExternalLockOnTargetHandle() : 0,
            externalLockActive ? "OFF" : "ON");
        sHorseLockOwnerLast = externalLockActive;
    }

    if (ShouldExternalLockOnDisableLM("HorseUpdate"))
    {
        orig(horseState);
        return;
    }

    if (!horseState || !gEnableHorseDirectional || !gLMEnabled || gForceDisableLM || !gDecoupleCam || IsFirstPersonNow()) {
        orig(horseState);
        return;
    }

    if (ShouldBypassHorseDirectionalForVanillaAim()) {
        if (gVerbose)
            Log("Horse UpdateRot: vanilla aim bypass");
        orig(horseState);
        return;
    }

    if (!EnsureHorsePointersReadable(horseState)) {
        orig(horseState);
        return;
    }

    float* frx = Horse_FreeRotX(horseState);
    float* fry = Horse_FreeRotY(horseState);
    uint8_t* enabled = Horse_FreeRotEnabled(horseState);
    float* dir = Horse_CurrentDirection(horseState);

    float savedDir = IsFinite(*dir) ? *dir : 0.0f;
    float savedFrx = IsFinite(*frx) ? *frx : 0.0f;

    *enabled = 1;

    orig(horseState);

    float newDir = IsFinite(*dir) ? *dir : savedDir;
    float pitch = IsFinite(*fry) ? *fry : 0.0f;

    *dir = savedDir;
    *frx = savedFrx;

    float delta = WrapPi(savedDir - newDir);
    *frx = WrapPi(savedFrx + delta);
    *dir = newDir;
    *enabled = 1;

    if (IsFinite(pitch)) {
        RebuildHorseRotation(horseState, newDir);
    }

    if (gVerbose) {
        Log("Horse UpdateRot: savedDir=%.3f newDir=%.3f delta=%.3f frx=%.3f fry=%.3f",
            savedDir, newDir, delta, *frx, pitch);
    }
}

static void __fastcall Hook_Horse_HandleLook(void* horseState, void*, NiPoint2* input)
{
    auto orig = (FnHorseLook)gHorseOrigHandleLook;
    if (!orig) return;

    // Match TDM mounted target-lock ownership: while external LockOn is active,
    // manual HorseCamera look input must not compete with target tracking.
    if (IsExternalLockOnActive())
        return;

    if (ShouldBypassHorseDirectionalForVanillaAim()) {
        if (gVerbose)
            Log("Horse HandleLook: vanilla aim bypass");
        orig(horseState, input);
        return;
    }

    if (horseState && gEnableHorseDirectional && gLMEnabled && DU_CoeusAllowed() && !gForceDisableLM && gDecoupleCam && EnsureHorsePointersReadable(horseState)) {
        *Horse_FreeRotEnabled(horseState) = 1;
    }

    orig(horseState, input);
}

static bool HookHorseCamera()
{
    uintptr_t base = 0;
    if (!GetExeBase(base)) return false;

    void** horseV = (void**)(base + gHorseVtblRVA);
    Log("HorseState vtable=%p (RVA=0x%08X)", horseV, gHorseVtblRVA);
    if (!IsReadablePtr(horseV, sizeof(void*) * 16)) return false;

    bool ok = true;
    ok &= PatchVFunc(horseV, gHorseOnEnterIndex, (void*)&Hook_Horse_OnEnter, &gHorseOrigOnEnter);
    ok &= PatchVFunc(horseV, gHorseOnExitIndex, (void*)&Hook_Horse_OnExit, &gHorseOrigOnExit);
    ok &= PatchVFunc(horseV, gHorseUpdateRotIndex, (void*)&Hook_Horse_UpdateRotation, &gHorseOrigUpdateRot);
    ok &= PatchVFunc(horseV, gHorseHandleLookIndex, (void*)&Hook_Horse_HandleLook, &gHorseOrigHandleLook);

    Log("Horse hooks OK=%d enter=%p exit=%p upd=%p look=%p",
        ok ? 1 : 0, gHorseOrigOnEnter, gHorseOrigOnExit, gHorseOrigUpdateRot, gHorseOrigHandleLook);
    return ok;
}



// ---------------------------- Coeus standalone ImGui / runtime panel ----------------------------
// Temporary standalone menu.  Later KHA-OS can disable this hotkey and call
// Coeus_DrawImGuiPanel() from its central menu host.

static void WriteIniBool(const char* section, const char* key, bool value)
{
    WritePrivateProfileStringA(section, key, value ? "1" : "0", kIniPath);
}

static void WriteIniUInt(const char* section, const char* key, UInt32 value)
{
    char buf[64];
    snprintf(buf, sizeof(buf), "%u", (unsigned)value);
    WritePrivateProfileStringA(section, key, buf, kIniPath);
}

static void WriteIniFloat(const char* section, const char* key, float value)
{
    char buf[64];
    snprintf(buf, sizeof(buf), "%.6f", value);
    WritePrivateProfileStringA(section, key, buf, kIniPath);
}

static void CoeusImGui_SaveRuntimeIni()
{
    WriteIniBool("General", "LMEnabled", gLMEnabled);
    WriteIniBool("General", "ForceDisableLM", gForceDisableLM);
    WriteIniBool("General", "AlwaysForward", gAlwaysForward);
    WriteIniBool("General", "DecoupleCam", gDecoupleCam);
    WriteIniBool("General", "EnableYaw", gEnableYaw);
    WriteIniBool("General", "Verbose", gVerbose);
    WriteIniBool("Logging", "Enabled", gLoggingEnabled);
    WriteIniBool("TheiaBridge", "Enabled", gTheiaBridgeEnabled);
    WriteIniBool("CameraCompatibility", "Enabled", gCameraCompatEnabled);
    WriteIniBool("CameraCompatibility", "ConversationCameras", gConversationCameraCompatEnabled);
    WriteIniBool("CameraCompatibility", "YieldAnyDialogue", gConversationCameraYieldAnyDialogue);
    WriteIniUInt("CameraCompatibility", "DialogueReleaseMs", gConversationCameraReleaseMs);
    WriteIniBool("CameraCompatibility", "EnhancedCamera", gEnhancedCameraCompatEnabled);
    WriteIniBool("CameraCompatibility", "EnhancedCameraBeastFormYield", gEnhancedCameraBeastFormYield);
    WriteIniBool("CameraCompatibility", "Verbose", gCameraCompatVerbose);

    WriteIniBool("ImGui", "Enable", gCoeusImGuiEnable);
    WriteIniBool("ImGui", "BlockGameInput", gCoeusImGuiBlockGameInput);
    WriteIniUInt("ImGui", "ToggleKey", gCoeusImGuiToggleKey);

    WriteIniBool("ThirdPerson", "EnableSheathed", gEnableSheathed);
    WriteIniBool("ThirdPerson", "EnableUnsheathed", gEnableUnsheathed);

    gDisableOnArcheryAim = true;
    WriteIniBool("ThirdPerson", "DisableOnArcheryAim", true);
    WriteIniUInt("ThirdPerson", "ArcheryAimFollowMode", (UInt32)gArcheryAimFollowMode);

    WriteIniBool("ThirdPerson", "MagicAimVanillaMode", gMagicAimVanillaMode);
    // Keep Build 26 / legacy mirrors synchronized for downgrade compatibility.
    WriteIniBool("ThirdPerson", "EnableDirectionalOnMagicAim", !gMagicAimVanillaMode);
    gDisableOnMagicAim = gMagicAimVanillaMode;
    WriteIniBool("ThirdPerson", "DisableOnMagicAim", gDisableOnMagicAim);
    WriteIniUInt("ThirdPerson", "MagicAimFollowMode", (UInt32)gMagicAimFollowMode);

    WriteIniUInt("ThirdPerson", "ArcheryAimReleaseMs", gArcheryAimReleaseMs);
    WriteIniUInt("ThirdPerson", "MagicAimReleaseMs", gMagicAimReleaseMs);
    WriteIniBool("ThirdPerson", "AimReacquireFromCurrentCamera", gAimReacquireFromCurrentCamera);
    WriteIniUInt("ThirdPerson", "WeaponTransitionReleaseMs", gWeaponTransitionReleaseMs);

    WriteIniFloat("Yaw", "MaxDegPerSec", gYawMaxDegPerSec);
    WriteIniFloat("Yaw", "DeadZone", gYawDeadZone);
    WriteIniBool("Yaw", "CompensateFreeRot", gYawCompensateFreeRot);

    WriteIniBool("TKDodgeCompat", "Enabled", gTKDodgeCompatEnabled);
    WriteIniBool("TKDodgeCompat", "NativeRuntime", gTKDodgeNativeRuntime);
    WriteIniBool("TKDodgeCompat", "BlockWhenESPActive", gTKDodgeBlockWhenEspActive);
    WriteIniBool("TKDodgeCompat", "NativeSnapToMovement", gTKDodgeNativeSnapToMovement);
    WriteIniBool("TKDodgeCompat", "DirectionalFollow", gTKDodgeDirectionalFollow);
    WriteIniBool("TKDodgeCompat", "DirectionalIgnoreWeaponState", false);
    WriteIniBool("TKDodgeCompat", "EnableStaminaCost", gTKDodgeEnableStaminaCost);
    WriteIniFloat("TKDodgeCompat", "StaminaCost", gTKDodgeStaminaCost);
    WriteIniBool("TKDodgeCompat", "StepDodge", gTKDodgeStepDodge);
    WriteIniBool("TKDodgeCompat", "EnableSneakDodge", gTKDodgeEnableSneakDodge);
    WriteIniBool("TKDodgeCompat", "EnableAttackCancel", gTKDodgeEnableAttackCancel);
    WriteIniBool("TKDodgeCompat", "AllowNoMove", gTKDodgeAllowNoMove);
    WriteIniBool("TKDodgeCompat", "OnlyWithTKPlugin", gTKDodgeOnlyWithModule);
    WriteIniBool("TKDodgeCompat", "DisableWhenLockOn", false);
    WriteIniBool("TKDodgeCompat", "RequireThirdPerson", gTKDodgeRequireThirdPerson);
    WriteIniUInt("TKDodgeCompat", "KeyboardDodgeKey", gTKDodgeKeyboardKey);
    WriteIniUInt("TKDodgeCompat", "GamepadDodgeKey", gTKDodgeGamepadKey);
    WriteIniBool("TKDodgeCompat", "UseSprintControlForGamepad", gTKDodgeUseSprintControlForGamepad);
    WriteIniFloat("TKDodgeCompat", "SprintDodgePressDuration", gTKDodgeSprintPressDurationSec);
    WriteIniBool("TKDodgeCompat", "ForwardSpoofEnabled", gTKDodgeForwardSpoofEnabled);
    WriteIniBool("TKDodgeCompat", "ForceForwardMoveDuringAssist", gTKDodgeForceForwardMoveDuringAssist);
    WriteIniBool("TKDodgeCompat", "PatchTKPluginSampler", gTKDodgePatchTKPluginSampler);
    WriteIniBool("TKDodgeCompat", "PatchTKPluginDirection", gTKDodgePatchTKPluginDirection);
    WriteIniBool("TKDodgeCompat", "PatchTKPluginAxes", gTKDodgePatchTKPluginAxes);
    WriteIniBool("TKDodgeCompat", "PatchTKPluginAxesOnButton", gTKDodgePatchTKPluginAxesOnButton);
    WriteIniUInt("TKDodgeCompat", "AxisPatchMs", gTKDodgeAxisPatchMs);
    WriteIniBool("TKDodgeCompat", "PatchTKPluginOnlyWhenLMActive", gTKDodgePatchTKPluginOnlyWhenLMActive);
    WriteIniUInt("TKDodgeCompat", "ForwardSpoofMs", gTKDodgeForwardSpoofMs);
    WriteIniUInt("TKDodgeCompat", "AssistDurationMs", gTKDodgeAssistDurationMs);
    WriteIniFloat("TKDodgeCompat", "DeadZone", gTKDodgeDeadZone);
    WriteIniFloat("TKDodgeCompat", "YawDegPerSec", gTKDodgeYawDegPerSec);
    WriteIniBool("TKDodgeCompat", "SnapYawOnPress", gTKDodgeSnapYawOnPress);
    WriteIniBool("TKDodgeCompat", "KeepYawDuringAssist", gTKDodgeKeepYawDuringAssist);
    WriteIniBool("TKDodgeCompat", "CompensateFreeRot", gTKDodgeCompensateFreeRot);
    WriteIniBool("TKDodgeCompat", "Verbose", gTKDodgeVerbose);

    WriteIniBool("ExternalLockOnCompat", "Enabled", gExternalLockOnCompatEnabled);
    WriteIniBool("ExternalLockOnCompat", "DisableLMWhenActive", gExternalLockOnDisableLMWhenActive);
    WriteIniBool("ExternalLockOnCompat", "DisableTKDodgeCompatWhenActive", false);
    WriteIniBool("ExternalLockOnCompat", "ClearTKDodgeAssistOnActive", gExternalLockOnClearTKDodgeAssistOnActive);
    WriteIniUInt("ExternalLockOnCompat", "ReleaseBlockMs", gExternalLockOnReleaseBlockMs);
    WriteIniBool("ExternalLockOnCompat", "Verbose", gExternalLockOnVerbose);

    Log("IMGUI: runtime settings saved to %s", kIniPath);
}

static bool IsImGuiInputMessage(UINT msg)
{
    switch (msg)
    {
    case WM_INPUT:
    case WM_MOUSEMOVE:
    case WM_NCMOUSEMOVE:
    case WM_LBUTTONDOWN:
    case WM_LBUTTONUP:
    case WM_LBUTTONDBLCLK:
    case WM_RBUTTONDOWN:
    case WM_RBUTTONUP:
    case WM_RBUTTONDBLCLK:
    case WM_MBUTTONDOWN:
    case WM_MBUTTONUP:
    case WM_MBUTTONDBLCLK:
    case WM_MOUSEWHEEL:
    case WM_MOUSEHWHEEL:
    case WM_XBUTTONDOWN:
    case WM_XBUTTONUP:
    case WM_XBUTTONDBLCLK:
    case WM_KEYDOWN:
    case WM_KEYUP:
    case WM_SYSKEYDOWN:
    case WM_SYSKEYUP:
    case WM_CHAR:
    case WM_SYSCHAR:
        return true;
    default:
        return false;
    }
}

static void CoeusImGui_FlushPendingInputMessages()
{
    if (!gCoeusImGuiHwnd)
        return;

    MSG msg;
    while (PeekMessageA(&msg, gCoeusImGuiHwnd, WM_MOUSEFIRST, WM_MOUSELAST, PM_REMOVE)) {}
    while (PeekMessageA(&msg, gCoeusImGuiHwnd, WM_NCMOUSEMOVE, WM_NCMBUTTONDBLCLK, PM_REMOVE)) {}
    while (PeekMessageA(&msg, gCoeusImGuiHwnd, WM_KEYFIRST, WM_KEYLAST, PM_REMOVE)) {}
    while (PeekMessageA(&msg, gCoeusImGuiHwnd, WM_INPUT, WM_INPUT, PM_REMOVE)) {}
}

static LRESULT CALLBACK CoeusImGui_WndProc(HWND hWnd, UINT msg, WPARAM wParam, LPARAM lParam)
{
    // Aether/Theia-style: this WndProc is installed only while menu is open.
    if (gCoeusImGuiInitialized && gCoeusImGuiMenuOpen && IsImGuiInputMessage(msg))
    {
        ImGui_ImplWin32_WndProcHandler(hWnd, msg, wParam, lParam);

        if (msg == WM_KEYDOWN && (wParam == VK_ESCAPE || (!gCoeusKhaosHosted && wParam == gCoeusImGuiToggleKey)))
        {
            gCoeusImGuiMenuOpen = false;
            return TRUE;
        }

        if (gCoeusImGuiBlockGameInput)
            return TRUE;
    }

    return gCoeusImGuiOrigWndProc ? CallWindowProcA(gCoeusImGuiOrigWndProc, hWnd, msg, wParam, lParam) : DefWindowProcA(hWnd, msg, wParam, lParam);
}

static void CoeusImGui_InstallWindowProc()
{
    if (gCoeusImGuiHwnd && !gCoeusImGuiOrigWndProc)
    {
        gCoeusImGuiOrigWndProc = (WNDPROC)SetWindowLongPtrA(gCoeusImGuiHwnd, GWLP_WNDPROC, (LONG_PTR)CoeusImGui_WndProc);
        CoeusImGui_FlushPendingInputMessages();
        ShowCursor(TRUE);
        Log("[IMGUI] WndProc installed; input gated by menu");
    }
}

static void CoeusImGui_RestoreWindowProc()
{
    if (gCoeusImGuiHwnd && gCoeusImGuiOrigWndProc)
    {
        SetWindowLongPtrA(gCoeusImGuiHwnd, GWLP_WNDPROC, (LONG_PTR)gCoeusImGuiOrigWndProc);
        gCoeusImGuiOrigWndProc = nullptr;
        ShowCursor(FALSE);
        Log("[IMGUI] WndProc restored; input returned to game");
    }
}

static void CoeusImGui_SetOpen(bool open)
{
    if (open == gCoeusImGuiMenuOpen)
        return;

    gCoeusImGuiMenuOpen = open;
    if (gCoeusImGuiMenuOpen)
    {
        CoeusImGui_ClearTrackedInputState();
        CoeusImGui_InstallWindowProc();
    }
    else
    {
        CoeusImGui_ClearTrackedInputState();
        CoeusImGui_RestoreWindowProc();
    }
}


// ---------------------------- KHA-OS Theme API v1 / Obsidian fallback ----------------------------
// Coeus owns its own ImGui context. Only the POD theme snapshot crosses the DLL
// boundary; no ImGuiStyle*, ImGuiContext* or ImGui enum value is shared.
static HMODULE gCoeusKhaosThemeModule = nullptr;
static KHAOS_UI_GetThemeSnapshotFn gCoeusKhaosGetThemeSnapshot = nullptr;
static KHAOS_UI_GetScaleFn gCoeusKhaosGetScale = nullptr;
static KHAOS_UI_GetThemeGenerationFn gCoeusKhaosGetThemeGeneration = nullptr;
static UInt32 gCoeusKhaosThemeGeneration = 0;
static float gCoeusKhaosThemeScale = 1.0f;
static bool gCoeusKhaosThemeConnected = false;
static bool gCoeusObsidianFallbackApplied = false;
static char gCoeusKhaosThemeName[64] = "KHA-OS Obsidian (fallback)";

static ImVec4 CoeusImGui_Rgba(UInt32 rgba)
{
    return ImVec4(
        ((rgba >> 24) & 0xFF) / 255.0f,
        ((rgba >> 16) & 0xFF) / 255.0f,
        ((rgba >> 8) & 0xFF) / 255.0f,
        (rgba & 0xFF) / 255.0f);
}

static void CoeusImGui_ApplyObsidianFallback()
{
    ImGuiStyle& style = ImGui::GetStyle();
    ImGui::StyleColorsDark(&style);
    style.WindowRounding = 6.0f;
    style.WindowBorderSize = 1.0f;
    style.ChildRounding = 5.0f;
    style.ChildBorderSize = 1.0f;
    style.PopupRounding = 5.0f;
    style.PopupBorderSize = 1.0f;
    style.FramePadding = ImVec2(10.0f, 5.0f);
    style.FrameRounding = 5.0f;
    style.FrameBorderSize = 1.0f;
    style.ItemSpacing = ImVec2(10.0f, 9.0f);
    style.ItemInnerSpacing = ImVec2(8.0f, 5.0f);
    style.ScrollbarRounding = 6.0f;
    style.GrabRounding = 5.0f;
    style.TabRounding = 5.0f;
    style.TabBorderSize = 1.0f;
    style.TabBarBorderSize = 1.0f;

    struct ColorDef { ImGuiCol idx; UInt32 rgba; };
    static const ColorDef colors[] = {
        { ImGuiCol_Text, 0xEAF6FFFFu }, { ImGuiCol_TextDisabled, 0x6E7B8CFFu },
        { ImGuiCol_WindowBg, 0x0B0F14F2u }, { ImGuiCol_ChildBg, 0x101720EFu },
        { ImGuiCol_PopupBg, 0x0D131BF7u }, { ImGuiCol_Border, 0x2B445C99u },
        { ImGuiCol_BorderShadow, 0x00000000u }, { ImGuiCol_FrameBg, 0x16212CFFu },
        { ImGuiCol_FrameBgHovered, 0x1D3446FFu }, { ImGuiCol_FrameBgActive, 0x144F63FFu },
        { ImGuiCol_TitleBg, 0x080C11FFu }, { ImGuiCol_TitleBgActive, 0x111C27FFu },
        { ImGuiCol_TitleBgCollapsed, 0x080C11BFu }, { ImGuiCol_MenuBarBg, 0x090E14FFu },
        { ImGuiCol_ScrollbarBg, 0x070A0FA6u }, { ImGuiCol_ScrollbarGrab, 0x1B2A38CCu },
        { ImGuiCol_ScrollbarGrabHovered, 0x24516ACCu }, { ImGuiCol_ScrollbarGrabActive, 0x20C7E8FFu },
        { ImGuiCol_CheckMark, 0x35E6C2FFu }, { ImGuiCol_SliderGrab, 0x1FA9C4CCu },
        { ImGuiCol_SliderGrabActive, 0x35E6C2FFu }, { ImGuiCol_Button, 0x16212CFFu },
        { ImGuiCol_ButtonHovered, 0x1E3C50FFu }, { ImGuiCol_ButtonActive, 0x1687A0FFu },
        { ImGuiCol_Header, 0x14202AFFu }, { ImGuiCol_HeaderHovered, 0x1C3E50FFu },
        { ImGuiCol_HeaderActive, 0x1687A0FFu }, { ImGuiCol_Separator, 0x29485C99u },
        { ImGuiCol_SeparatorHovered, 0x20C7E8BFu }, { ImGuiCol_SeparatorActive, 0x35E6C2FFu },
        { ImGuiCol_ResizeGrip, 0x29485C80u }, { ImGuiCol_ResizeGripHovered, 0x20C7E8BFu },
        { ImGuiCol_ResizeGripActive, 0x35E6C2FFu }, { ImGuiCol_Tab, 0x0D141CFFu },
        { ImGuiCol_TabHovered, 0x1E4055FFu }, { ImGuiCol_TabSelected, 0x153442FFu },
        { ImGuiCol_TabDimmed, 0x0B1118FFu }, { ImGuiCol_TabDimmedSelected, 0x13222DFFu },
        { ImGuiCol_PlotLines, 0x20C7E8FFu }, { ImGuiCol_PlotLinesHovered, 0x35E6C2FFu },
        { ImGuiCol_PlotHistogram, 0x9B7BFFFFu }, { ImGuiCol_PlotHistogramHovered, 0xC09CFFFFu },
        { ImGuiCol_TextSelectedBg, 0x20C7E866u }, { ImGuiCol_DragDropTarget, 0x35E6C2E6u },
        { ImGuiCol_NavCursor, 0x20C7E8FFu }, { ImGuiCol_NavWindowingHighlight, 0xEAF6FFB3u },
        { ImGuiCol_NavWindowingDimBg, 0x00000070u }, { ImGuiCol_ModalWindowDimBg, 0x000000A0u },
        { ImGuiCol_TableHeaderBg, 0x15232EFFu }, { ImGuiCol_TableBorderStrong, 0x2B4B60FFu },
        { ImGuiCol_TableBorderLight, 0x1A2C38FFu }, { ImGuiCol_TableRowBg, 0x00000000u },
        { ImGuiCol_TableRowBgAlt, 0x14304435u }
    };
    for (const auto& c : colors)
        style.Colors[c.idx] = CoeusImGui_Rgba(c.rgba);

    ImGui::GetIO().FontGlobalScale = 1.0f;
    gCoeusKhaosThemeGeneration = 0;
    gCoeusKhaosThemeScale = 1.0f;
    snprintf(gCoeusKhaosThemeName, sizeof(gCoeusKhaosThemeName), "%s", "KHA-OS Obsidian (fallback)");
    gCoeusObsidianFallbackApplied = true;
}

static ImGuiCol CoeusImGui_MapKhaosColor(UInt32 id)
{
    switch (id)
    {
    case KHAOS_UI_COLOR_TEXT: return ImGuiCol_Text;
    case KHAOS_UI_COLOR_TEXT_DISABLED: return ImGuiCol_TextDisabled;
    case KHAOS_UI_COLOR_WINDOW_BG: return ImGuiCol_WindowBg;
    case KHAOS_UI_COLOR_CHILD_BG: return ImGuiCol_ChildBg;
    case KHAOS_UI_COLOR_POPUP_BG: return ImGuiCol_PopupBg;
    case KHAOS_UI_COLOR_BORDER: return ImGuiCol_Border;
    case KHAOS_UI_COLOR_BORDER_SHADOW: return ImGuiCol_BorderShadow;
    case KHAOS_UI_COLOR_FRAME_BG: return ImGuiCol_FrameBg;
    case KHAOS_UI_COLOR_FRAME_BG_HOVERED: return ImGuiCol_FrameBgHovered;
    case KHAOS_UI_COLOR_FRAME_BG_ACTIVE: return ImGuiCol_FrameBgActive;
    case KHAOS_UI_COLOR_TITLE_BG: return ImGuiCol_TitleBg;
    case KHAOS_UI_COLOR_TITLE_BG_ACTIVE: return ImGuiCol_TitleBgActive;
    case KHAOS_UI_COLOR_TITLE_BG_COLLAPSED: return ImGuiCol_TitleBgCollapsed;
    case KHAOS_UI_COLOR_MENU_BAR_BG: return ImGuiCol_MenuBarBg;
    case KHAOS_UI_COLOR_SCROLLBAR_BG: return ImGuiCol_ScrollbarBg;
    case KHAOS_UI_COLOR_SCROLLBAR_GRAB: return ImGuiCol_ScrollbarGrab;
    case KHAOS_UI_COLOR_SCROLLBAR_GRAB_HOVERED: return ImGuiCol_ScrollbarGrabHovered;
    case KHAOS_UI_COLOR_SCROLLBAR_GRAB_ACTIVE: return ImGuiCol_ScrollbarGrabActive;
    case KHAOS_UI_COLOR_CHECK_MARK: return ImGuiCol_CheckMark;
    case KHAOS_UI_COLOR_SLIDER_GRAB: return ImGuiCol_SliderGrab;
    case KHAOS_UI_COLOR_SLIDER_GRAB_ACTIVE: return ImGuiCol_SliderGrabActive;
    case KHAOS_UI_COLOR_BUTTON: return ImGuiCol_Button;
    case KHAOS_UI_COLOR_BUTTON_HOVERED: return ImGuiCol_ButtonHovered;
    case KHAOS_UI_COLOR_BUTTON_ACTIVE: return ImGuiCol_ButtonActive;
    case KHAOS_UI_COLOR_HEADER: return ImGuiCol_Header;
    case KHAOS_UI_COLOR_HEADER_HOVERED: return ImGuiCol_HeaderHovered;
    case KHAOS_UI_COLOR_HEADER_ACTIVE: return ImGuiCol_HeaderActive;
    case KHAOS_UI_COLOR_SEPARATOR: return ImGuiCol_Separator;
    case KHAOS_UI_COLOR_SEPARATOR_HOVERED: return ImGuiCol_SeparatorHovered;
    case KHAOS_UI_COLOR_SEPARATOR_ACTIVE: return ImGuiCol_SeparatorActive;
    case KHAOS_UI_COLOR_RESIZE_GRIP: return ImGuiCol_ResizeGrip;
    case KHAOS_UI_COLOR_RESIZE_GRIP_HOVERED: return ImGuiCol_ResizeGripHovered;
    case KHAOS_UI_COLOR_RESIZE_GRIP_ACTIVE: return ImGuiCol_ResizeGripActive;
    case KHAOS_UI_COLOR_TAB: return ImGuiCol_Tab;
    case KHAOS_UI_COLOR_TAB_HOVERED: return ImGuiCol_TabHovered;
    case KHAOS_UI_COLOR_TAB_ACTIVE: return ImGuiCol_TabSelected;
    case KHAOS_UI_COLOR_TAB_UNFOCUSED: return ImGuiCol_TabDimmed;
    case KHAOS_UI_COLOR_TAB_UNFOCUSED_ACTIVE: return ImGuiCol_TabDimmedSelected;
    case KHAOS_UI_COLOR_PLOT_LINES: return ImGuiCol_PlotLines;
    case KHAOS_UI_COLOR_PLOT_LINES_HOVERED: return ImGuiCol_PlotLinesHovered;
    case KHAOS_UI_COLOR_PLOT_HISTOGRAM: return ImGuiCol_PlotHistogram;
    case KHAOS_UI_COLOR_PLOT_HISTOGRAM_HOVERED: return ImGuiCol_PlotHistogramHovered;
    case KHAOS_UI_COLOR_TEXT_SELECTED_BG: return ImGuiCol_TextSelectedBg;
    case KHAOS_UI_COLOR_DRAG_DROP_TARGET: return ImGuiCol_DragDropTarget;
    case KHAOS_UI_COLOR_NAV_HIGHLIGHT: return ImGuiCol_NavCursor;
    case KHAOS_UI_COLOR_NAV_WINDOWING_HIGHLIGHT: return ImGuiCol_NavWindowingHighlight;
    case KHAOS_UI_COLOR_NAV_WINDOWING_DIM_BG: return ImGuiCol_NavWindowingDimBg;
    case KHAOS_UI_COLOR_MODAL_WINDOW_DIM_BG: return ImGuiCol_ModalWindowDimBg;
    case KHAOS_UI_COLOR_TABLE_HEADER_BG: return ImGuiCol_TableHeaderBg;
    case KHAOS_UI_COLOR_TABLE_BORDER_STRONG: return ImGuiCol_TableBorderStrong;
    case KHAOS_UI_COLOR_TABLE_BORDER_LIGHT: return ImGuiCol_TableBorderLight;
    case KHAOS_UI_COLOR_TABLE_ROW_BG: return ImGuiCol_TableRowBg;
    case KHAOS_UI_COLOR_TABLE_ROW_BG_ALT: return ImGuiCol_TableRowBgAlt;
    default: return ImGuiCol_COUNT;
    }
}

static bool CoeusKhaosTheme_Resolve()
{
    HMODULE module = GetModuleHandleA("KHAOS.dll");
    if (!module)
    {
        gCoeusKhaosThemeConnected = false;
        return false;
    }

    if (module != gCoeusKhaosThemeModule || !gCoeusKhaosGetThemeSnapshot || !gCoeusKhaosGetThemeGeneration)
    {
        gCoeusKhaosThemeModule = module;
        gCoeusKhaosGetThemeSnapshot = reinterpret_cast<KHAOS_UI_GetThemeSnapshotFn>(
            GetProcAddress(module, "KHAOS_UI_GetThemeSnapshot"));
        gCoeusKhaosGetScale = reinterpret_cast<KHAOS_UI_GetScaleFn>(
            GetProcAddress(module, "KHAOS_UI_GetScale"));
        gCoeusKhaosGetThemeGeneration = reinterpret_cast<KHAOS_UI_GetThemeGenerationFn>(
            GetProcAddress(module, "KHAOS_UI_GetThemeGeneration"));
        gCoeusKhaosThemeConnected = gCoeusKhaosGetThemeSnapshot && gCoeusKhaosGetThemeGeneration;
        Log("[KHAOS THEME] resolve module=%p snapshot=%p scale=%p generation=%p connected=%d",
            module, gCoeusKhaosGetThemeSnapshot, gCoeusKhaosGetScale, gCoeusKhaosGetThemeGeneration,
            gCoeusKhaosThemeConnected ? 1 : 0);
    }
    return gCoeusKhaosThemeConnected;
}

static void CoeusKhaosTheme_ApplyIfChanged(bool force)
{
    if (!ImGui::GetCurrentContext())
        return;

    if (!CoeusKhaosTheme_Resolve())
    {
        if (!gCoeusObsidianFallbackApplied)
        {
            CoeusImGui_ApplyObsidianFallback();
            Log("[KHAOS THEME] Theme API unavailable; Obsidian fallback applied");
        }
        return;
    }

    const UInt32 generation = gCoeusKhaosGetThemeGeneration ? gCoeusKhaosGetThemeGeneration() : 0;
    if (!force && generation != 0 && generation == gCoeusKhaosThemeGeneration)
        return;

    KHAOS_UI_ThemeSnapshot snapshot{};
    snapshot.apiVersion = KHAOS_UI_THEME_API_VERSION;
    snapshot.structSize = sizeof(snapshot);
    if (!gCoeusKhaosGetThemeSnapshot || !gCoeusKhaosGetThemeSnapshot(&snapshot))
        return;
    if (snapshot.apiVersion != KHAOS_UI_THEME_API_VERSION || snapshot.structSize < sizeof(KHAOS_UI_ThemeSnapshot))
    {
        Log("[KHAOS THEME] incompatible snapshot abi=%u size=%u expectedAbi=%u expectedSize=%u",
            snapshot.apiVersion, snapshot.structSize, (unsigned)KHAOS_UI_THEME_API_VERSION,
            (unsigned)sizeof(KHAOS_UI_ThemeSnapshot));
        return;
    }

    ImGuiStyle& style = ImGui::GetStyle();
    style.Alpha = snapshot.alpha;
    style.DisabledAlpha = snapshot.disabledAlpha;
    style.WindowPadding = ImVec2(snapshot.windowPadding[0], snapshot.windowPadding[1]);
    style.WindowRounding = snapshot.windowRounding;
    style.WindowBorderSize = snapshot.windowBorderSize;
    style.WindowMinSize = ImVec2(snapshot.windowMinSize[0], snapshot.windowMinSize[1]);
    style.WindowTitleAlign = ImVec2(snapshot.windowTitleAlign[0], snapshot.windowTitleAlign[1]);
    style.ChildRounding = snapshot.childRounding;
    style.ChildBorderSize = snapshot.childBorderSize;
    style.PopupRounding = snapshot.popupRounding;
    style.PopupBorderSize = snapshot.popupBorderSize;
    style.FramePadding = ImVec2(snapshot.framePadding[0], snapshot.framePadding[1]);
    style.FrameRounding = snapshot.frameRounding;
    style.FrameBorderSize = snapshot.frameBorderSize;
    style.ItemSpacing = ImVec2(snapshot.itemSpacing[0], snapshot.itemSpacing[1]);
    style.ItemInnerSpacing = ImVec2(snapshot.itemInnerSpacing[0], snapshot.itemInnerSpacing[1]);
    style.IndentSpacing = snapshot.indentSpacing;
    style.ScrollbarSize = snapshot.scrollbarSize;
    style.ScrollbarRounding = snapshot.scrollbarRounding;
    style.GrabMinSize = snapshot.grabMinSize;
    style.GrabRounding = snapshot.grabRounding;
    style.TabRounding = snapshot.tabRounding;
    style.TabBorderSize = snapshot.tabBorderSize;
    style.TabBarBorderSize = snapshot.tabBarBorderSize;

    const UInt32 n = snapshot.colorCount < KHAOS_UI_THEME_MAX_COLORS ? snapshot.colorCount : KHAOS_UI_THEME_MAX_COLORS;
    for (UInt32 i = 0; i < n; ++i)
    {
        const ImGuiCol target = CoeusImGui_MapKhaosColor(i);
        if (target == ImGuiCol_COUNT)
            continue;
        style.Colors[target] = ImVec4(snapshot.colors[i][0], snapshot.colors[i][1], snapshot.colors[i][2], snapshot.colors[i][3]);
    }

    ImGui::GetIO().FontGlobalScale = (snapshot.uiScale > 0.25f && snapshot.uiScale < 4.0f) ? snapshot.uiScale : 1.0f;
    gCoeusKhaosThemeGeneration = snapshot.generation;
    gCoeusKhaosThemeScale = snapshot.uiScale;
    snprintf(gCoeusKhaosThemeName, sizeof(gCoeusKhaosThemeName), "%s", snapshot.themeName[0] ? snapshot.themeName : "KHA-OS Theme");
    gCoeusObsidianFallbackApplied = false;

    Log("[KHAOS THEME] applied name='%s' generation=%u scale=%.3f",
        gCoeusKhaosThemeName, gCoeusKhaosThemeGeneration, gCoeusKhaosThemeScale);
}

static bool CoeusImGui_Init(IDirect3DDevice9* device)
{
    if (gCoeusImGuiInitialized)
        return true;
    if (!gCoeusImGuiEnable || !device)
        return false;

    D3DDEVICE_CREATION_PARAMETERS cp{};
    if (FAILED(device->GetCreationParameters(&cp)) || !cp.hFocusWindow)
        return false;

    gCoeusImGuiHwnd = cp.hFocusWindow;

    IMGUI_CHECKVERSION();
    ImGui::CreateContext();
    ImGuiIO& io = ImGui::GetIO();
    io.ConfigFlags &= ~ImGuiConfigFlags_NavEnableKeyboard;
    io.MouseDrawCursor = true;
    io.IniFilename = "Data\\SKSE\\Plugins\\Coeus.imgui.ini";

    CoeusKhaosTheme_ApplyIfChanged(true);

    if (!ImGui_ImplWin32_Init(gCoeusImGuiHwnd))
    {
        ImGui::DestroyContext();
        gCoeusImGuiHwnd = nullptr;
        return false;
    }
    if (!ImGui_ImplDX9_Init(device))
    {
        ImGui_ImplWin32_Shutdown();
        ImGui::DestroyContext();
        gCoeusImGuiHwnd = nullptr;
        return false;
    }

    gCoeusImGuiInitialized = true;
    Log("[IMGUI] initialized with real Skyrim D3D9 device hwnd=%p device=%p", gCoeusImGuiHwnd, device);
    return true;
}

static void CoeusImGui_HandleToggle()
{
    if (!gCoeusImGuiEnable)
        return;

    // When KHA-OS hosts Coeus, the standalone menu hotkey is disabled.
    // KHA-OS will open/close this existing ImGui window by calling
    // KHAOS_ToggleMenu() instead. This preserves standalone behavior when
    // KHA-OS is not installed or Coeus is not hosted.
    if (gCoeusKhaosHosted)
    {
        gCoeusImGuiLastToggleDown = false;
        return;
    }

    SHORT state = GetAsyncKeyState((int)gCoeusImGuiToggleKey);
    bool down = (state & 0x8000) != 0;
    if (down && !gCoeusImGuiLastToggleDown)
        CoeusImGui_SetOpen(!gCoeusImGuiMenuOpen);
    gCoeusImGuiLastToggleDown = down;
}

static void CoeusImGui_ClampRuntimeValues()
{
    if (!IsFinite(gYawMaxDegPerSec) || gYawMaxDegPerSec < 0.0f) gYawMaxDegPerSec = 720.0f;
    if (!IsFinite(gYawDeadZone) || gYawDeadZone < 0.0f) gYawDeadZone = 0.08f;
    if (!IsFinite(gTKDodgeDeadZone) || gTKDodgeDeadZone < 0.0f) gTKDodgeDeadZone = 0.08f;
    if (!IsFinite(gTKDodgeYawDegPerSec) || gTKDodgeYawDegPerSec < 0.0f) gTKDodgeYawDegPerSec = 99999.0f;
    if (gCoeusImGuiToggleKey == 0 || gCoeusImGuiToggleKey >= 0xFF) gCoeusImGuiToggleKey = VK_HOME;
}

static void CoeusRuntimeLogState(const char* reason)
{
    Log("IMGUI STATE [%s]: LM=%d ForceDisable=%d AlwaysForward=%d Decouple=%d Yaw=%d TK=%d TKSampler=%d TKDir=%d TKAxes=%d TKAppliedSampler=%d TKAppliedDir=%d TKAppliedAxes=%d Assist=%d ExternalLockOn=%d target=0x%08X InternalLockOn=%d internalTarget=0x%08X",
        reason ? reason : "?",
        gLMEnabled ? 1 : 0,
        gForceDisableLM ? 1 : 0,
        gAlwaysForward ? 1 : 0,
        gDecoupleCam ? 1 : 0,
        gEnableYaw ? 1 : 0,
        gTKDodgeCompatEnabled ? 1 : 0,
        gTKDodgePatchTKPluginSampler ? 1 : 0,
        gTKDodgePatchTKPluginDirection ? 1 : 0,
        gTKDodgePatchTKPluginAxes ? 1 : 0,
        gTKPluginSamplerPatchApplied ? 1 : 0,
        gTKPluginDirectionPatchApplied ? 1 : 0,
        gTKPluginAxisNativePatchApplied ? 1 : 0,
        gTKDodgeAssistActive ? 1 : 0,
        IsExternalLockOnActive() ? 1 : 0,
        GetExternalLockOnTargetHandle(),
        gLockOnActive ? 1 : 0,
        gLockOnTargetHandle);
}

extern "C" __declspec(dllexport) void Coeus_LogRuntimeState()
{
    CoeusRuntimeLogState("external");
}

extern "C" __declspec(dllexport) void Coeus_SetTKDodgeSamplerPatch(bool enabled)
{
    gTKDodgePatchTKPluginSampler = enabled;
    PatchTKPluginSamplerAxis0B(enabled && gTKDodgeCompatEnabled);
    CoeusRuntimeLogState(enabled ? "SetTKDodgeSamplerPatch=1" : "SetTKDodgeSamplerPatch=0");
}

extern "C" __declspec(dllexport) void Coeus_SetTKDodgeAxesPatch(bool enabled)
{
    gTKDodgePatchTKPluginAxes = enabled;
    if (!enabled)
    {
        gTKDodgeAxisPatchUntilMs = 0;
        // Axis is now independently restored by SetTKPluginForceForwardDirectionPatch on the next tick.
    }
    CoeusRuntimeLogState(enabled ? "SetTKDodgeAxesPatch=1" : "SetTKDodgeAxesPatch=0");
}

extern "C" __declspec(dllexport) void Coeus_SetTKDodgeDirectionPatch(bool enabled)
{
    gTKDodgePatchTKPluginDirection = enabled;
    if (!enabled)
        SetTKPluginForceForwardDirectionPatch(false);
    CoeusRuntimeLogState(enabled ? "SetTKDodgeDirectionPatch=1" : "SetTKDodgeDirectionPatch=0");
}

extern "C" __declspec(dllexport) bool Coeus_IsDirectionalMovementActive()
{
    // Preserve the established Build 27 public ABI semantics for external consumers
    // such as LockOn.dll. Live per-state ownership is an internal TK Dodge decision.
    return gLMEnabled && DU_CoeusAllowed() && !gForceDisableLM && gAlwaysForward && gDecoupleCam && gEnableYaw;
}

extern "C" __declspec(dllexport) bool Coeus_IsTKDodgeInstalled()
{
    TKDodge_RefreshNativeStatus(false);
    return gTKDodgeInstallDetected;
}

extern "C" __declspec(dllexport) bool Coeus_IsTKDodgeEspActive()
{
    TKDodge_RefreshNativeStatus(false);
    return gTKDodgeEspActive;
}

extern "C" __declspec(dllexport) bool Coeus_IsTKDodgeNativeReady()
{
    TKDodge_RefreshNativeStatus(false);
    return gTKDodgeNativeReady;
}

extern "C" __declspec(dllexport) bool Coeus_IsTKDodgeSamplerPatchApplied()
{
    return gTKPluginSamplerPatchApplied;
}

extern "C" __declspec(dllexport) bool Coeus_IsTKDodgeAxisPatchApplied()
{
    return gTKPluginAxisNativePatchApplied;
}

extern "C" __declspec(dllexport) bool Coeus_IsTKDodgeDirectionPatchApplied()
{
    return gTKPluginDirectionPatchApplied;
}

extern "C" __declspec(dllexport) bool Coeus_IsMountedContext()
{
    // Authoritative mounted context for companion DLLs. Coeus already owns the
    // validated LE HorseCameraState path, so external LockOn should consume this
    // instead of trying to infer mounted state from PlayerCharacter::IsOnMount().
    return IsHorseCameraNow();
}

extern "C" __declspec(dllexport) bool Coeus_IsHorseCameraActive()
{
    return IsHorseCameraNow();
}

extern "C" __declspec(dllexport) bool Coeus_OwnsLockOnPOVGateway()
{
    // This build routes TogglePOV short taps through Coeus and then calls
    // LockOn_ToggleFromPOV(). LockOn uses this marker to avoid double-toggle
    // from its own raw R3 button-down sink.
    return true;
}

extern "C" __declspec(dllexport) void Coeus_NotifyExternalLockOnState(bool active, UInt32 targetHandle)
{
    const UInt32 normalizedHandle = active ? targetHandle : 0;
    const bool stateChanged =
        (gExternalLockOnPushedActive != active) ||
        (gExternalLockOnPushedTargetHandle != normalizedHandle);

    gExternalLockOnPushedActive = active;
    gExternalLockOnPushedTargetHandle = normalizedHandle;
    gExternalLockOnPushUntilMs = active ? (GetTickCount() + kExternalLockOnPushTtlMs) : 0;

    // PERF1: lock changes should reach Theia immediately; unchanged heartbeat
    // refreshes only extend the TTL and are coalesced by UpdateTheiaBridge().
    if (stateChanged)
        gTheiaStateDirty = true;

}

extern "C" __declspec(dllexport) void Coeus_SetExternalLockOnActive(bool active, UInt32 targetHandle)
{
    Coeus_NotifyExternalLockOnState(active, targetHandle);
}

extern "C" __declspec(dllexport) bool Coeus_IsExternalLockOnActive()
{
    return IsExternalLockOnActive();
}

extern "C" __declspec(dllexport) UInt32 Coeus_GetExternalLockOnTargetHandle()
{
    return GetExternalLockOnTargetHandle();
}

// Compatibility exports for future Theia/KHA-OS bridges.
extern "C" __declspec(dllexport) bool Coeus_IsLegendaryMovementActive()
{
    return Coeus_IsDirectionalMovementActive();
}

extern "C" __declspec(dllexport) bool Coeus_IsLockOnActive()
{
    return gLockOnActive || IsExternalLockOnActive();
}

extern "C" __declspec(dllexport) UInt32 Coeus_GetLockOnTargetHandle()
{
    if (gLockOnActive && gLockOnTargetHandle)
        return gLockOnTargetHandle;
    return GetExternalLockOnTargetHandle();
}

// Legacy aliases kept for older helper DLLs/tools.
extern "C" __declspec(dllexport) bool Coeus_IsSimpleLockOnActive()
{
    return Coeus_IsLockOnActive();
}

extern "C" __declspec(dllexport) UInt32 Coeus_GetSimpleLockOnTargetHandle()
{
    return Coeus_GetLockOnTargetHandle();
}

extern "C" __declspec(dllexport) int __cdecl Coeus_QueryCameraState(TheiaExternalCameraState* out)
{
    if (!gTheiaBridgeEnabled ||
        !out ||
        out->abiVersion != THEIA_BRIDGE_ABI_VERSION ||
        out->structSize < sizeof(TheiaExternalCameraState))
        return 0;

    BuildTheiaCameraState(*out);
    return 1;
}

#if defined(_M_IX86)
#pragma comment(linker, "/EXPORT:Coeus_QueryCameraState=_Coeus_QueryCameraState")
#endif

extern "C" __declspec(dllexport) void Coeus_ReloadIni()
{
    LoadIni();
    CoeusRuntimeLogState("ReloadIni");
}

extern "C" __declspec(dllexport) void Coeus_DrawImGuiPanel()
{
    if (!ImGui::Begin("Coeus", nullptr, ImGuiWindowFlags_NoCollapse))
    {
        ImGui::End();
        return;
    }

    TKDodge_RefreshNativeStatus(false);

    ImGui::TextUnformatted("Coeus LE build 38");
    ImGui::SameLine();
    ImGui::TextDisabled("Toggle 0x%02X / ESC closes", (unsigned)gCoeusImGuiToggleKey);
    ImGui::TextDisabled("%s  |  KHA-OS %s", gCoeusKhaosThemeName,
        gCoeusKhaosThemeConnected ? "connected" : "fallback");
    ImGui::Separator();

    ImGui::Text("Directional Movement: %s", BoolText(Coeus_IsDirectionalMovementActive()));
    ImGui::Text("Lock-On: %s", IsExternalLockOnActive() ? "ACTIVE" : "off");
    if (gTKDodgeNativeReady)
        ImGui::Text("TK Dodge: READY");
    else if (gTKDodgeEspActive)
        ImGui::TextColored(ImVec4(1.0f, 0.30f, 0.25f, 1.0f), "TK Dodge: disable TKDodge.esp");
    else if (gTKDodgeInstallDetected)
        ImGui::Text("TK Dodge: detected / not ready");
    else
        ImGui::TextDisabled("TK Dodge: not installed");

    ImGui::Spacing();
    if (ImGui::CollapsingHeader("Movement", ImGuiTreeNodeFlags_DefaultOpen))
    {
        bool directionalEnabled = gLMEnabled && DU_CoeusAllowed() && !gForceDisableLM;
        if (ImGui::Checkbox("Enable Directional Movement", &directionalEnabled))
        {
            // Keep the core hook lifecycle untouched; this is the proven safe runtime override.
            gForceDisableLM = !directionalEnabled;
            SyncLegendaryMovementStateAfterToggle(true, directionalEnabled ? "UserDirectionalOn" : "UserDirectionalOff");
        }
        ImGui::Checkbox("Directional while sheathed", &gEnableSheathed);
        ImGui::Checkbox("Directional while unsheathed", &gEnableUnsheathed);
        ImGui::Checkbox("Directional while mounted", &gEnableHorseDirectional);
        ImGui::TextDisabled("Core yaw/free-rotation settings are automatic. Advanced overrides remain INI-only.");
    }

    if (ImGui::CollapsingHeader("Aim / Camera", ImGuiTreeNodeFlags_DefaultOpen))
    {
        ImGui::TextUnformatted("Bow Aim");
        ImGui::TextDisabled("Bow aim always uses vanilla movement.");
        ImGui::Indent();
        static const char* kBowAimFollowItems[] = { "Character follows camera", "Camera follows character" };
        if (ImGui::Combo("Camera behavior##ArcheryAim", &gArcheryAimFollowMode, kBowAimFollowItems, 2))
        {
            gArcheryAimDisableUntilMs = 0;
            SyncLegendaryMovementStateAfterToggle(true, "ArcheryAimFollowModeChanged");
        }
        ImGui::Unindent();

        ImGui::Spacing();
        ImGui::TextUnformatted("Magic Aim");
        if (ImGui::Checkbox("Magic Aim Vanilla Mode", &gMagicAimVanillaMode))
        {
            gDisableOnMagicAim = gMagicAimVanillaMode;
            gMagicAimDisableUntilMs = 0;
            gWasVanillaAimLastFrame = false;
            SyncLegendaryMovementStateAfterToggle(true, "MagicAimVanillaModeChanged");
        }
        if (gMagicAimVanillaMode)
        {
            ImGui::Indent();
            static const char* kMagicAimFollowItems[] = { "Character follows camera", "Camera follows character" };
            if (ImGui::Combo("Camera behavior##MagicAim", &gMagicAimFollowMode, kMagicAimFollowItems, 2))
                SyncLegendaryMovementStateAfterToggle(true, "MagicAimFollowModeChanged");
            ImGui::Unindent();
        }
        else
            ImGui::TextDisabled("Default: magic stays directional while casting.");

        ImGui::Spacing();
        ImGui::SeparatorText("Compatibility");
        RefreshCameraCompatibilityModules(false);
        ImGui::Checkbox("Camera ownership compatibility", &gCameraCompatEnabled);
        if (gCameraCompatEnabled)
        {
            ImGui::Indent();
            ImGui::Checkbox("Conversation cameras (Face to Face / Alternate)", &gConversationCameraCompatEnabled);
            ImGui::Checkbox("Enhanced Camera beast-form first person", &gEnhancedCameraCompatEnabled);
            ImGui::TextDisabled("Detected: Enhanced Camera %s%s | Alternate Conversation %s | Face to Face %s",
                gEnhancedCameraPresent ? "YES" : "no",
                gEnhancedCameraPresent ? (gEnhancedCameraV14StateMapped ? " (1.4 POV)" : " (generic)") : "",
                gAlternateConversationCameraPresent ? "YES" : "no",
                gFaceToFaceConversationPresent ? "YES" : "no");
            CameraCompatYieldReason uiReason = GetCameraCompatibilityYieldReason();
            ImGui::TextDisabled("Camera owner: %s", CameraCompatReasonName(uiReason));
            ImGui::Unindent();
        }
    }

    if (gTKDodgeInstallDetected && ImGui::CollapsingHeader("TK Dodge"))
    {
        if (gTKDodgeEspActive)
        {
            ImGui::TextColored(ImVec4(1.0f, 0.30f, 0.25f, 1.0f),
                "Disable TKDodge.esp and restart. Keep TKPlugin + behavior/animations installed.");
        }
        else
        {
            ImGui::TextDisabled("Native Coeus integration: TK Dodge RE-style graph dispatch in drawn and sheathed locomotion.");
        }
        ImGui::TextDisabled("TK changes are live immediately. Use 'Save Coeus settings' below to persist them.");

        static const char* kTKDodgeTypeItems[] = { "Roll", "Step" };
        int dodgeType = gTKDodgeStepDodge ? 1 : 0;
        if (ImGui::Combo("Dodge type", &dodgeType, kTKDodgeTypeItems, 2))
            gTKDodgeStepDodge = (dodgeType == 1);

        ImGui::Checkbox("Use stamina", &gTKDodgeEnableStaminaCost);
        ImGui::TextDisabled("Stamina is charged only after the active behavior graph accepts the dodge event.");
        if (gTKDodgeEnableStaminaCost)
        {
            ImGui::Indent();
            ImGui::DragFloat("Stamina cost", &gTKDodgeStaminaCost, 0.5f, 0.0f, 1000.0f, "%.1f");
            ImGui::Unindent();
        }
        ImGui::Checkbox("Allow dodge while sneaking", &gTKDodgeEnableSneakDodge);
        ImGui::Checkbox("Allow dodge to cancel attacks", &gTKDodgeEnableAttackCancel);
        ImGui::Checkbox("Allow dodge without movement", &gTKDodgeAllowNoMove);

        ImGui::SeparatorText("Dodge key");
        char kbName[64] = {};
        char gpName[64] = {};
        SLO_KeyCodeDisplayName(gTKDodgeKeyboardKey, kbName, sizeof(kbName));
        SLO_KeyCodeDisplayName(gTKDodgeGamepadKey, gpName, sizeof(gpName));
        ImGui::Text("Keyboard / mouse: %u (%s)", gTKDodgeKeyboardKey, kbName);
        ImGui::SameLine();
        if (ImGui::Button("Set Keyboard / Mouse##TKDodge"))
        {
            gTKDodgeKeyCaptureTarget = kTKCapture_KeyboardOrMouse;
            gTKDodgeKeyCaptureArmAtMs = GetTickCount() + 250;
        }

        ImGui::Text("Gamepad: %u (%s)", gTKDodgeGamepadKey, gpName);
        ImGui::SameLine();
        if (ImGui::Button("Set Gamepad##TKDodge"))
        {
            gTKDodgeKeyCaptureTarget = kTKCapture_Gamepad;
            gTKDodgeKeyCaptureArmAtMs = GetTickCount() + 250;
        }
        if (gTKDodgeKeyCaptureTarget != kTKCapture_None)
            ImGui::TextDisabled("Press the new dodge key/button. Close the menu before gameplay testing.");

        if (ImGui::Checkbox("Enable Sprint key dodge (gamepad)", &gTKDodgeUseSprintControlForGamepad))
            gTKDodgeSprintStoppingSprint = false;
        if (gTKDodgeUseSprintControlForGamepad)
        {
            ImGui::TextDisabled("TK Dodge RE timing: tap < %.3f s = dodge; hold >= %.3f s = vanilla Sprint.",
                gTKDodgeSprintPressDurationSec, gTKDodgeSprintPressDurationSec);
            ImGui::TextDisabled("Same timing while sheathed and unsheathed. Pressing Sprint while already sprinting stops Sprint.");
        }
        else
        {
            ImGui::TextDisabled("OFF: gamepad uses the dedicated dodge key. A dedicated key mapped to Sprint is left vanilla.");
        }
    }

    if (ImGui::CollapsingHeader("Lock-On", ImGuiTreeNodeFlags_DefaultOpen))
    {
        if (!gSLOConfigLoaded)
            LoadSLOConfigFromDisk();
        TryBindSLOConfigAPI(false);

        if (ImGui::Button("Reload Lock-On settings"))
            LoadSLOConfigFromDisk();
        ImGui::SameLine();
        if (ImGui::Button("Save Lock-On settings"))
        {
            SaveSLOConfigToDisk();
            PushSLOConfigToRuntime();
        }

        char lockLabel[64];
        char switchLabel[64];
        SLO_KeyCodeDisplayName(gSLOIni_LockOnKeyCode, lockLabel, sizeof(lockLabel));
        SLO_KeyCodeDisplayName(gSLOIni_SwitchTargetKeyCode, switchLabel, sizeof(switchLabel));

        ImGui::Text("Lock-On key: %u (%s)", gSLOIni_LockOnKeyCode, lockLabel);
        ImGui::SameLine();
        if (gSLOKeyCaptureTarget == kSLOCapture_LockOn)
        {
            ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.20f, 1.0f), "press key/button...");
            ImGui::SameLine();
            if (ImGui::Button("Cancel##SLOLockKeyCapture"))
            {
                gSLOKeyCaptureTarget = kSLOCapture_None;
                gSLOKeyCaptureArmAtMs = 0;
            }
        }
        else if (ImGui::Button("Set Lock-On Key"))
        {
            gSLOKeyCaptureTarget = kSLOCapture_LockOn;
            gSLOKeyCaptureArmAtMs = GetTickCount() + 250;
        }

        ImGui::Text("Switch target key: %u (%s)", gSLOIni_SwitchTargetKeyCode, switchLabel);
        ImGui::SameLine();
        if (gSLOKeyCaptureTarget == kSLOCapture_SwitchTarget)
        {
            ImGui::TextColored(ImVec4(1.0f, 0.85f, 0.20f, 1.0f), "press key/button...");
            ImGui::SameLine();
            if (ImGui::Button("Cancel##SLOSwitchKeyCapture"))
            {
                gSLOKeyCaptureTarget = kSLOCapture_None;
                gSLOKeyCaptureArmAtMs = 0;
            }
        }
        else if (ImGui::Button("Set Switch Target Key"))
        {
            gSLOKeyCaptureTarget = kSLOCapture_SwitchTarget;
            gSLOKeyCaptureArmAtMs = GetTickCount() + 250;
        }

        int camSpeed = (int)gSLOIni_CameraSpeed;
        if (ImGui::SliderInt("Camera speed", &camSpeed, 50, 2000))
        {
            gSLOIni_CameraSpeed = camSpeed < 50 ? 50u : (UInt32)camSpeed;
            gSLOConfigDirty = true;
        }
        int maxDist = (int)gSLOIni_MaxDistance;
        if (ImGui::InputInt("Max target distance", &maxDist))
        {
            gSLOIni_MaxDistance = maxDist < 0 ? 0u : (UInt32)maxDist;
            gSLOConfigDirty = true;
        }
        const bool sloLiveV3 = TryBindSLOConfigAPI(false);
        ImGui::TextDisabled("Lock-On runtime config: %s", sloLiveV3 ? "API v3 connected" : "API v3 required - rebuild LockOn.dll");

        if (ImGui::Checkbox("Hostile targets only", &gSLOIni_OnlyHostile))
        {
            gSLOConfigDirty = true;
            SaveSLOConfigToDisk();
            PushSLOConfigToRuntime();
        }
        if (ImGui::Checkbox("Ignore essential actors", &gSLOIni_IgnoreEssentialActor))
        {
            gSLOConfigDirty = true;
            SaveSLOConfigToDisk();
            PushSLOConfigToRuntime();
        }
    }

    if (ImGui::CollapsingHeader("Advanced / Debug"))
    {
        ImGui::TextDisabled("Low-level LM, yaw, freeRotation, TK compatibility and bridge settings are INI-only.");
        if (ImGui::Checkbox("Logging enabled", &gLoggingEnabled))
        {
            if (gLoggingEnabled) OpenLog();
            else
            {
                gVerbose = false;
                gExternalLockOnVerbose = false;
                gTKDodgeVerbose = false;
                gCameraCompatVerbose = false;
            }
        }
        ImGui::Checkbox("Block game input while menu is open", &gCoeusImGuiBlockGameInput);
        ImGui::Checkbox("Show ImGui demo", &gCoeusImGuiShowDemo);
        ImGui::Text("Theme: %s | scale %.2f | generation %u",
            gCoeusKhaosThemeName, gCoeusKhaosThemeScale, gCoeusKhaosThemeGeneration);
    }

    CoeusImGui_ClampRuntimeValues();

    ImGui::Separator();
    if (ImGui::Button("Save Coeus settings"))
        CoeusImGui_SaveRuntimeIni();
    ImGui::SameLine();
    if (ImGui::Button("Reload Coeus.ini"))
        Coeus_ReloadIni();

    ImGui::End();

    if (gCoeusImGuiShowDemo)
        ImGui::ShowDemoWindow(&gCoeusImGuiShowDemo);
}

static void CoeusImGui_FeedManualMouseFallback()
{
    if (!gCoeusImGuiHwnd)
        return;

    ImGuiIO& io = ImGui::GetIO();
    POINT pt;
    if (GetCursorPos(&pt) && ScreenToClient(gCoeusImGuiHwnd, &pt))
        io.AddMousePosEvent((float)pt.x, (float)pt.y);

    io.AddMouseButtonEvent(0, (GetAsyncKeyState(VK_LBUTTON) & 0x8000) != 0);
    io.AddMouseButtonEvent(1, (GetAsyncKeyState(VK_RBUTTON) & 0x8000) != 0);
    io.AddMouseButtonEvent(2, (GetAsyncKeyState(VK_MBUTTON) & 0x8000) != 0);
}

static void CoeusImGui_RenderFrame(IDirect3DDevice9* device)
{
    if (!gCoeusImGuiEnable || !device)
        return;

    if (!CoeusImGui_Init(device))
        return;

    CoeusImGui_HandleToggle();

    if (!gCoeusImGuiMenuOpen)
    {
        CoeusImGui_RestoreWindowProc();
        return;
    }

    CoeusImGui_InstallWindowProc();
    CoeusKhaosTheme_ApplyIfChanged(false);

    D3DVIEWPORT9 vp{};
    if (SUCCEEDED(device->GetViewport(&vp)))
    {
        ImGuiIO& io = ImGui::GetIO();
        io.MouseDrawCursor = true;
        io.DisplaySize = ImVec2((float)vp.Width, (float)vp.Height);
    }

    ImGui_ImplDX9_NewFrame();
    ImGui_ImplWin32_NewFrame();
    CoeusImGui_FeedManualMouseFallback();
    ImGui::NewFrame();

    Coeus_DrawImGuiPanel();

    ImGui::Render();
    ImGui_ImplDX9_RenderDrawData(ImGui::GetDrawData());
}

static const UInt32 kCoeusInitializeRenderer = 0x00691030;
static const UInt32 kCoeusRenderInterfaceMethod = 0x00A623F0;

using FnCoeusRenderInterfaceMethod = void(__cdecl*)();
static FnCoeusRenderInterfaceMethod gOrigCoeusRenderInterfaceMethod = (FnCoeusRenderInterfaceMethod)kCoeusRenderInterfaceMethod;

using FnCoeusInitializeRenderer = void* (__thiscall*)(void* self);
static FnCoeusInitializeRenderer gOrigCoeusInitializeRenderer = (FnCoeusInitializeRenderer)kCoeusInitializeRenderer;

static void* __fastcall Hook_CoeusInitializeRenderer(void* self, void*)
{
    void* renderer = gOrigCoeusInitializeRenderer ? gOrigCoeusInitializeRenderer(self) : nullptr;
    gCoeusRenderer = renderer;
    gCoeusDevice = nullptr;

    __try
    {
        if (renderer)
            gCoeusDevice = *(IDirect3DDevice9**)((UInt8*)renderer + 0x38); // NiDX9Renderer::device in Skyrim LE
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        gCoeusDevice = nullptr;
    }

    Log("[IMGUI] InitializeRenderer captured renderer=%p device=%p", gCoeusRenderer, gCoeusDevice);
    return renderer;
}

static void __cdecl CoeusImGui_RenderInterfaceFrame()
{
    if (!gCoeusImGuiEnable)
        return;

    IDirect3DDevice9* device = gCoeusDevice;

    __try
    {
        if (!device && gCoeusRenderer)
        {
            device = *(IDirect3DDevice9**)((UInt8*)gCoeusRenderer + 0x38);
            gCoeusDevice = device;
        }
    }
    __except (EXCEPTION_EXECUTE_HANDLER)
    {
        device = nullptr;
    }

    CoeusImGui_RenderFrame(device);
}

static void __cdecl Hook_CoeusRenderInterfaceMethod()
{
    if (gOrigCoeusRenderInterfaceMethod)
        gOrigCoeusRenderInterfaceMethod();


    CoeusImGui_RenderInterfaceFrame();
}

static bool CoeusImGui_InstallAetherStyleHooks()
{
    if (!gCoeusImGuiEnable)
        return false;
    if (gCoeusImGuiHooksInstalled)
        return true;

    bool initDetourOk = false;
    bool renderMethodDetourOk = false;

    DetourTransactionBegin();
    DetourUpdateThread(GetCurrentThread());

    if (DetourAttach(&(PVOID&)gOrigCoeusInitializeRenderer, (PVOID)Hook_CoeusInitializeRenderer) == NO_ERROR)
        initDetourOk = true;

    if (DetourAttach(&(PVOID&)gOrigCoeusRenderInterfaceMethod, (PVOID)Hook_CoeusRenderInterfaceMethod) == NO_ERROR)
        renderMethodDetourOk = true;

    LONG commit = DetourTransactionCommit();

    gCoeusImGuiHooksInstalled = initDetourOk && renderMethodDetourOk && (commit == NO_ERROR);
    gCoeusImGuiHookInstallRequested = true;
    gCoeusImGuiHookInstallFailed = !gCoeusImGuiHooksInstalled;

    Log("[IMGUI] render-method detour initDetour=%d renderMethod=%d commit=%ld installed=%d sharedRenderInterfaceUntouched=1 toggle=0x%02X",
        initDetourOk ? 1 : 0, renderMethodDetourOk ? 1 : 0, (long)commit,
        gCoeusImGuiHooksInstalled ? 1 : 0, (unsigned)gCoeusImGuiToggleKey);

    return gCoeusImGuiHooksInstalled;
}



extern "C" bool __cdecl DU_CoeusProfileEnabled()
{
    bool enabled = false;
    __try
    {
        enabled = gLMEnabled && !gForceDisableLM &&
            IsThirdPersonModeEnabledForPhase(GetCurrentLMWeaponPhase());
    }
    __except(EXCEPTION_EXECUTE_HANDLER) { enabled = false; }
    return enabled;
}

extern "C" bool __cdecl DU_StartCoeus()
{
    static bool attempted = false;
    static bool active = false;
    if (attempted) return active;
    attempted = true;
    if (GetModuleHandleA("Coeus.dll")) return false;
    gTKDodgeCompatEnabled = false;
    gTKDodgeNativeRuntime = false;
    gCoeusImGuiEnable = false;
    gTheiaBridgeEnabled = false;
    if (!HookMovement()) return false;
    if (!HookThirdPerson())
    {
        uintptr_t base = 0;
        if (GetExeBase(base))
        {
            auto table = (void**)(base + gMovementVtblRVA);
            PatchVFunc(table, 2, gMoveOrig2, nullptr);
            PatchVFunc(table, 4, gMoveOrig4, nullptr);
        }
        return false;
    }
    HookHorseCamera();
    HookTogglePOVHandler();
    HookPOVStateProcessButtons();
    active = true;
    return true;
}
