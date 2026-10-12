#pragma once
#ifndef DIRECTINPUT_VERSION
#define DIRECTINPUT_VERSION 0x0800
#endif
#include <windows.h>
#include <dinput.h>
#include <xinput.h>
#include <intrin.h>
#include <atomic>
#include <cstdint>
#include <cstdio>
#include <cstdarg>
#include "../ext/MinHook/MinHook.h"
#include "TrainerLog.h"
#pragma comment(lib, "dxguid.lib")

// Include from the menu's translation unit only. All hooks belong to this DLL,
// and real input remains available to ImGui and trainer hotkeys in that DLL.
namespace TrainerInputCapture
{
    namespace
    {
        static std::atomic<bool> menuOpen{ false };
        static std::atomic<bool> shuttingDown{ false };
        static std::atomic<unsigned> callbacks{ 0 };
        static thread_local unsigned bypassDepth = 0;
        static uintptr_t trainerBegin = 0, trainerEnd = 0;
        static bool attempted = false, installed = false, fullCapture = true, ownsMinHookInitialization = false;
        static HWND gameWindow = nullptr;
        static RECT savedClip{};
        static bool savedClipValid = false;
        static std::atomic<LONG> frozenCursorX{ 0 }, frozenCursorY{ 0 };
        static SRWLOCK deviceLock = SRWLOCK_INIT;
        static IDirectInputDevice8W* releasedDevices[32]{};
        static unsigned releasedDeviceCount = 0;
        static void* targets[64]{};
        static unsigned targetCount = 0;
        static HMODULE ownedModules[8]{};
        static unsigned ownedModuleCount = 0;
        enum Route { Keyboard, Mouse, RawInput, DirectInput, Controller, WindowMessage, RouteCount };
        static std::atomic<unsigned long> blocked[RouteCount]{};

        struct HookCall
        {
            HookCall() { callbacks.fetch_add(1, std::memory_order_acq_rel); }
            ~HookCall() { callbacks.fetch_sub(1, std::memory_order_acq_rel); }
        };
        struct Bypass
        {
            Bypass() { ++bypassDepth; }
            ~Bypass() { --bypassDepth; }
        };

        static bool ShouldBlock(const void* caller)
        {
            const uintptr_t address = reinterpret_cast<uintptr_t>(caller);
            return !shuttingDown.load(std::memory_order_acquire) &&
                menuOpen.load(std::memory_order_acquire) && !bypassDepth &&
                !(address >= trainerBegin && address < trainerEnd);
        }

        static void Log(const char* format, ...)
        {
            TrainerLog::PreserveLastError preserve;
            char message[768]{};
            va_list args;
            va_start(args, format);
            vsnprintf(message, sizeof(message), format, args);
            va_end(args);
            TrainerLog::Write("Input: %s", message);
            TrainerLog::Flush();
            OutputDebugStringA(message);
        }

        static bool HasTarget(void* target)
        {
            for (unsigned i = 0; i < targetCount; ++i)
                if (targets[i] == target) return true;
            return false;
        }

        static bool AddHook(const char* name, void* target, void* detour, void** original)
        {
            if (!target) return true; // Optional export/library is unavailable.
            if (HasTarget(target)) return true; // A/W interfaces and forwarded exports can share code.
            const MH_STATUS create = MH_CreateHook(target, detour, original);
            if (create != MH_OK) { Log("Hook %s: create failed (%d)", name, int(create)); return false; }
            targets[targetCount++] = target;
            const MH_STATUS enable = MH_EnableHook(target);
            Log("Hook %s: %s (%d)", name, enable == MH_OK ? "enabled" : "enable failed", int(enable));
            return enable == MH_OK;
        }

        static HMODULE LoadSystemModule(const wchar_t* name)
        {
            // Hold a reference until all detours/trampolines have been removed.
            HMODULE module = LoadLibraryExW(name, nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
            if (module) ownedModules[ownedModuleCount++] = module;
            return module;
        }

        using StateFn = DWORD(WINAPI*)(DWORD, XINPUT_STATE*);
        using StrokeFn = DWORD(WINAPI*)(DWORD, DWORD, XINPUT_KEYSTROKE*);
        static StateFn originalState[13]{};
        static StrokeFn originalStroke[6]{};

        template<unsigned Slot> static DWORD WINAPI State(DWORD user, XINPUT_STATE* state)
        {
            HookCall scope;
            const bool capture = ShouldBlock(_ReturnAddress());
            Bypass bypass; // Preserve input through nested/forwarded XInput implementations.
            const DWORD result = originalState[Slot](user, state);
            if (capture && result == ERROR_SUCCESS && state)
            {
                ZeroMemory(&state->Gamepad, sizeof(state->Gamepad));
                // Change the packet on capture transitions so game caches see release/resume.
                state->dwPacketNumber ^= 0x80000000u;
                blocked[Controller].fetch_add(1, std::memory_order_relaxed);
            }
            return result;
        }

        template<unsigned Slot> static DWORD WINAPI Stroke(DWORD user, DWORD reserved, XINPUT_KEYSTROKE* stroke)
        {
            HookCall scope;
            const bool capture = ShouldBlock(_ReturnAddress());
            Bypass bypass;
            const DWORD result = originalStroke[Slot](user, reserved, stroke);
            if (capture && result == ERROR_SUCCESS && stroke)
            {
                ZeroMemory(stroke, sizeof(*stroke));
                blocked[Controller].fetch_add(1, std::memory_order_relaxed);
                return ERROR_EMPTY;
            }
            return result;
        }

        static decltype(&GetAsyncKeyState) originalAsyncKey = nullptr;
        static decltype(&GetKeyState) originalKey = nullptr;
        static decltype(&GetKeyboardState) originalKeyboard = nullptr;
        static decltype(&GetCursorPos) originalCursor = nullptr;
        static decltype(&SetCursorPos) originalSetCursor = nullptr;
        static decltype(&ClipCursor) originalClip = nullptr;
        static decltype(&GetRawInputData) originalRawData = nullptr;
        static decltype(&GetRawInputBuffer) originalRawBuffer = nullptr;

        static SHORT WINAPI AsyncKey(int key)
        {
            HookCall scope;
            if (ShouldBlock(_ReturnAddress())) { blocked[Keyboard].fetch_add(1); return 0; }
            Bypass bypass;
            return originalAsyncKey(key);
        }
        static SHORT WINAPI Key(int key)
        {
            HookCall scope;
            if (ShouldBlock(_ReturnAddress())) { blocked[Keyboard].fetch_add(1); return 0; }
            Bypass bypass;
            return originalKey(key);
        }
        static BOOL WINAPI KeyboardState(PBYTE keys)
        {
            HookCall scope;
            const bool capture = ShouldBlock(_ReturnAddress());
            Bypass bypass;
            const BOOL result = originalKeyboard(keys);
            if (capture && result && keys) { ZeroMemory(keys, 256); blocked[Keyboard].fetch_add(1); }
            return result;
        }
        static BOOL WINAPI Cursor(LPPOINT point)
        {
            HookCall scope;
            if (ShouldBlock(_ReturnAddress()) && point)
            {
                point->x = frozenCursorX.load(); point->y = frozenCursorY.load();
                blocked[Mouse].fetch_add(1);
                return TRUE;
            }
            Bypass bypass;
            return originalCursor(point);
        }
        static BOOL WINAPI SetCursor(int x, int y)
        {
            HookCall scope;
            if (ShouldBlock(_ReturnAddress())) { blocked[Mouse].fetch_add(1); return TRUE; }
            Bypass bypass;
            return originalSetCursor(x, y);
        }
        static BOOL WINAPI Clip(const RECT* rect)
        {
            HookCall scope;
            if (ShouldBlock(_ReturnAddress())) { blocked[Mouse].fetch_add(1); return TRUE; }
            Bypass bypass;
            return originalClip(rect);
        }
        static UINT WINAPI RawData(HRAWINPUT input, UINT command, LPVOID data, PUINT size, UINT headerSize)
        {
            HookCall scope;
            const bool capture = ShouldBlock(_ReturnAddress());
            Bypass bypass;
            const UINT result = originalRawData(input, command, data, size, headerSize);
            if (capture && command == RID_INPUT && result != UINT(-1) && size)
            {
                if (data && result) ZeroMemory(data, result);
                *size = 0;
                blocked[RawInput].fetch_add(1);
                return 0;
            }
            return result;
        }
        static UINT WINAPI RawBuffer(PRAWINPUT data, PUINT size, UINT headerSize)
        {
            HookCall scope;
            const bool capture = ShouldBlock(_ReturnAddress());
            Bypass bypass;
            // Drain real records, then report no records to the game.
            const UINT result = originalRawBuffer(data, size, headerSize);
            if (capture && result != UINT(-1) && size)
            {
                *size = 0;
                blocked[RawInput].fetch_add(1);
                return 0;
            }
            return result;
        }

        using AcquireFn = HRESULT(STDMETHODCALLTYPE*)(IDirectInputDevice8W*);
        using DeviceStateFn = HRESULT(STDMETHODCALLTYPE*)(IDirectInputDevice8W*, DWORD, LPVOID);
        using DeviceDataFn = HRESULT(STDMETHODCALLTYPE*)(IDirectInputDevice8W*, DWORD, LPDIDEVICEOBJECTDATA, LPDWORD, DWORD);
        static AcquireFn originalAcquire[4]{};
        static DeviceStateFn originalDeviceState[4]{};
        static DeviceDataFn originalDeviceData[4]{};

        static bool IsKeyboardOrMouse(IDirectInputDevice8W* device)
        {
            DIDEVCAPS caps{}; caps.dwSize = sizeof(caps);
            if (FAILED(device->GetCapabilities(&caps))) return false;
            const DWORD type = GET_DIDEVICE_TYPE(caps.dwDevType);
            return type == DI8DEVTYPE_KEYBOARD || type == DI8DEVTYPE_MOUSE;
        }
        static void SuspendDevice(IDirectInputDevice8W* device)
        {
            device->Unacquire();
            AcquireSRWLockExclusive(&deviceLock);
            bool known = false;
            for (unsigned i = 0; i < releasedDeviceCount; ++i) known |= releasedDevices[i] == device;
            if (!known && releasedDeviceCount < 32)
            {
                device->AddRef();
                releasedDevices[releasedDeviceCount++] = device;
            }
            ReleaseSRWLockExclusive(&deviceLock);
        }
        static void ResumeDevices()
        {
            Bypass bypass;
            AcquireSRWLockExclusive(&deviceLock);
            for (unsigned i = 0; i < releasedDeviceCount; ++i)
            {
                releasedDevices[i]->Acquire();
                releasedDevices[i]->Release();
            }
            releasedDeviceCount = 0;
            ReleaseSRWLockExclusive(&deviceLock);
        }
        template<unsigned Slot> static HRESULT STDMETHODCALLTYPE Acquire(IDirectInputDevice8W* device)
        {
            HookCall scope;
            if (ShouldBlock(_ReturnAddress()) && IsKeyboardOrMouse(device))
            {
                SuspendDevice(device); blocked[DirectInput].fetch_add(1); return DI_OK;
            }
            Bypass bypass;
            return originalAcquire[Slot](device);
        }
        template<unsigned Slot> static HRESULT STDMETHODCALLTYPE DeviceState(IDirectInputDevice8W* device, DWORD size, LPVOID data)
        {
            HookCall scope;
            if (ShouldBlock(_ReturnAddress()) && data && IsKeyboardOrMouse(device))
            {
                SuspendDevice(device); ZeroMemory(data, size); blocked[DirectInput].fetch_add(1); return DI_OK;
            }
            Bypass bypass;
            return originalDeviceState[Slot](device, size, data);
        }
        template<unsigned Slot> static HRESULT STDMETHODCALLTYPE DeviceData(IDirectInputDevice8W* device, DWORD size, LPDIDEVICEOBJECTDATA data, LPDWORD count, DWORD flags)
        {
            HookCall scope;
            if (ShouldBlock(_ReturnAddress()) && count && IsKeyboardOrMouse(device))
            {
                SuspendDevice(device); *count = 0; blocked[DirectInput].fetch_add(1); return DI_OK;
            }
            Bypass bypass;
            return originalDeviceData[Slot](device, size, data, count, flags);
        }

        static bool InstallControllerHooks()
        {
            static const wchar_t* modules[] = { L"xinput1_4.dll", L"xinput1_3.dll", L"xinput9_1_0.dll", L"xinput1_2.dll", L"xinput1_1.dll", L"xinputuap.dll" };
            static StateFn detours[] = { State<0>, State<1>, State<2>, State<3>, State<4>, State<5>, State<6>, State<7>, State<8>, State<9>, State<10>, State<11> };
            static StrokeFn strokeDetours[] = { Stroke<0>, Stroke<1>, Stroke<2>, Stroke<3>, Stroke<4>, Stroke<5> };
            bool ok = true, found = false;
            for (unsigned i = 0; i < 6; ++i)
            {
                HMODULE module = LoadSystemModule(modules[i]);
                if (!module) continue;
                char label[96];
                snprintf(label, sizeof(label), "%ls!XInputGetState", modules[i]);
                void* state = reinterpret_cast<void*>(GetProcAddress(module, "XInputGetState"));
                found |= state != nullptr;
                ok &= AddHook(label, state, reinterpret_cast<void*>(detours[2 * i]), reinterpret_cast<void**>(&originalState[2 * i]));
                snprintf(label, sizeof(label), "%ls!ordinal100 (extended state)", modules[i]);
                ok &= AddHook(label, reinterpret_cast<void*>(GetProcAddress(module, MAKEINTRESOURCEA(100))), reinterpret_cast<void*>(detours[2 * i + 1]), reinterpret_cast<void**>(&originalState[2 * i + 1]));
                snprintf(label, sizeof(label), "%ls!XInputGetKeystroke", modules[i]);
                ok &= AddHook(label, reinterpret_cast<void*>(GetProcAddress(module, "XInputGetKeystroke")), reinterpret_cast<void*>(strokeDetours[i]), reinterpret_cast<void**>(&originalStroke[i]));
            }
            return ok && found;
        }

        static bool InstallDirectInputHooks(HMODULE owner)
        {
            HMODULE module = LoadSystemModule(L"dinput8.dll");
            if (!module) return false;
            using CreateFn = HRESULT(WINAPI*)(HINSTANCE, DWORD, REFIID, LPVOID*, LPUNKNOWN);
            auto create = reinterpret_cast<CreateFn>(GetProcAddress(module, "DirectInput8Create"));
            if (!create) return false;
            static AcquireFn acquireDetours[] = { Acquire<0>, Acquire<1>, Acquire<2>, Acquire<3> };
            static DeviceStateFn stateDetours[] = { DeviceState<0>, DeviceState<1>, DeviceState<2>, DeviceState<3> };
            static DeviceDataFn dataDetours[] = { DeviceData<0>, DeviceData<1>, DeviceData<2>, DeviceData<3> };
            bool ok = true;
            for (unsigned unicode = 0; unicode < 2; ++unicode)
            {
                IDirectInput8W* input = nullptr;
                if (FAILED(create(owner, DIRECTINPUT_VERSION, unicode ? IID_IDirectInput8W : IID_IDirectInput8A, reinterpret_cast<void**>(&input), nullptr))) { ok = false; continue; }
                for (unsigned mouse = 0; mouse < 2; ++mouse)
                {
                    IDirectInputDevice8W* device = nullptr;
                    if (FAILED(input->CreateDevice(mouse ? GUID_SysMouse : GUID_SysKeyboard, &device, nullptr))) { ok = false; continue; }
                    void** table = *reinterpret_cast<void***>(device);
                    const unsigned slot = 2 * unicode + mouse;
                    ok &= AddHook("dinput8!keyboard/mouse Acquire", table[7], reinterpret_cast<void*>(acquireDetours[slot]), reinterpret_cast<void**>(&originalAcquire[slot]));
                    ok &= AddHook("dinput8!keyboard/mouse GetDeviceState", table[9], reinterpret_cast<void*>(stateDetours[slot]), reinterpret_cast<void**>(&originalDeviceState[slot]));
                    ok &= AddHook("dinput8!keyboard/mouse GetDeviceData", table[10], reinterpret_cast<void*>(dataDetours[slot]), reinterpret_cast<void**>(&originalDeviceData[slot]));
                    device->Release();
                }
                input->Release();
            }
            return ok;
        }

        static void RemoveHooks()
        {
            for (unsigned i = 0; i < targetCount; ++i) MH_DisableHook(targets[i]);
            while (callbacks.load(std::memory_order_acquire)) Sleep(1);
            for (unsigned i = 0; i < targetCount; ++i) MH_RemoveHook(targets[i]);
            targetCount = 0;
            for (unsigned i = 0; i < ownedModuleCount; ++i) FreeLibrary(ownedModules[i]);
            ownedModuleCount = 0;
            installed = false;
        }
    }

    // Read unfiltered controller input even when game input is captured for the menu.
    static bool ReadControllerState(XINPUT_STATE& state)
    {
        ZeroMemory(&state, sizeof(state));
        for (unsigned i = 0; i < 12; i += 2)
        {
            if (!originalState[i]) continue;
            Bypass bypass;
            if (originalState[i](0, &state) == ERROR_SUCCESS) return true;
        }
        return false;
    }

    static void EnsureInstalled(bool captureKeyboardMouse)
    {
        if (attempted || shuttingDown.load(std::memory_order_acquire)) return;
        attempted = true;
        fullCapture = captureKeyboardMouse;
        HMODULE owner = nullptr;
        if (!GetModuleHandleExW(GET_MODULE_HANDLE_EX_FLAG_FROM_ADDRESS | GET_MODULE_HANDLE_EX_FLAG_UNCHANGED_REFCOUNT,
            reinterpret_cast<LPCWSTR>(&EnsureInstalled), &owner)) return;
        trainerBegin = reinterpret_cast<uintptr_t>(owner);
        const auto* dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(owner);
        const auto* nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(trainerBegin + dos->e_lfanew);
        trainerEnd = trainerBegin + nt->OptionalHeader.SizeOfImage;
        const MH_STATUS status = MH_Initialize();
        if (status != MH_OK && status != MH_ERROR_ALREADY_INITIALIZED) { Log("Input capture: MinHook initialize failed (%d)", int(status)); return; }
        ownsMinHookInitialization = status == MH_OK;
        bool ok = InstallControllerHooks();
        if (fullCapture)
        {
#define INPUT_HOOK(API, DETOUR, ORIGINAL) ok &= AddHook("user32!" #API, reinterpret_cast<void*>(&API), reinterpret_cast<void*>(&DETOUR), reinterpret_cast<void**>(&ORIGINAL))
            INPUT_HOOK(GetAsyncKeyState, AsyncKey, originalAsyncKey);
            INPUT_HOOK(GetKeyState, Key, originalKey);
            INPUT_HOOK(GetKeyboardState, KeyboardState, originalKeyboard);
            INPUT_HOOK(GetCursorPos, Cursor, originalCursor);
            INPUT_HOOK(SetCursorPos, SetCursor, originalSetCursor);
            INPUT_HOOK(ClipCursor, Clip, originalClip);
            INPUT_HOOK(GetRawInputData, RawData, originalRawData);
            INPUT_HOOK(GetRawInputBuffer, RawBuffer, originalRawBuffer);
#undef INPUT_HOOK
            ok &= InstallDirectInputHooks(owner);
        }
        installed = ok;
        if (!ok)
        {
            RemoveHooks();
            if (ownsMinHookInitialization) { MH_Uninitialize(); ownsMinHookInitialization = false; }
        }
        Log("Input capture setup: %s (%s)", ok ? "ready" : "FAILED; hooks rolled back", fullCapture ? "keyboard/mouse/controller" : "controller only");
    }

    static void Update(bool open, HWND window)
    {
        if (shuttingDown.load(std::memory_order_acquire)) open = false;
        gameWindow = window;
        if (!installed) return;
        const bool previous = menuOpen.load(std::memory_order_acquire);
        if (previous == open) return;
        Bypass bypass;
        if (open)
        {
            for (auto& count : blocked) count.store(0);
            if (fullCapture)
            {
                POINT cursor{}; GetCursorPos(&cursor);
                frozenCursorX.store(cursor.x); frozenCursorY.store(cursor.y);
                savedClipValid = GetForegroundWindow() == window && GetClipCursor(&savedClip) != FALSE;
                if (GetForegroundWindow() == window)
                {
                    ClipCursor(nullptr);
                    ReleaseCapture();
                }
            }
            menuOpen.store(true, std::memory_order_release);
            Log("Menu open: game input capture enabled; trainer input preserved.");
        }
        else
        {
            menuOpen.store(false, std::memory_order_release);
            ResumeDevices();
            if (fullCapture && savedClipValid && GetForegroundWindow() == window) ClipCursor(&savedClip);
            savedClipValid = false;
            Log("Menu closed: input restored. Blocked calls: keyboard=%lu mouse=%lu raw=%lu directinput=%lu controller=%lu window=%lu",
                blocked[Keyboard].load(), blocked[Mouse].load(), blocked[RawInput].load(), blocked[DirectInput].load(), blocked[Controller].load(), blocked[WindowMessage].load());
        }
    }

    static bool FilterWindowMessage(bool open, HWND window, UINT message, WPARAM wParam, LPARAM lParam, LRESULT& result)
    {
        if (shuttingDown.load(std::memory_order_acquire)) return false;
        Update(open, window);
        if (!open) return false;
        if ((message >= WM_KEYFIRST && message <= WM_KEYLAST) || message == WM_UNICHAR ||
            (message >= WM_MOUSEFIRST && message <= WM_MOUSELAST) || message == WM_INPUT || message == WM_APPCOMMAND)
        {
            blocked[WindowMessage].fetch_add(1);
            result = (message == WM_XBUTTONDOWN || message == WM_XBUTTONUP || message == WM_XBUTTONDBLCLK || message == WM_APPCOMMAND) ? TRUE : 0;
            if (message == WM_INPUT)
                result = IsWindowUnicode(window) ? DefWindowProcW(window, message, wParam, lParam) : DefWindowProcA(window, message, wParam, lParam);
            return true;
        }
        return false;
    }

    static void Shutdown()
    {
        if (shuttingDown.exchange(true, std::memory_order_acq_rel)) return;
        Update(false, gameWindow);
        RemoveHooks();
        // A callback already in flight can suspend a device after Update
        // resumed it. Restore again after RemoveHooks drains all callbacks.
        ResumeDevices();
        if (ownsMinHookInitialization) { MH_Uninitialize(); ownsMinHookInitialization = false; }
        TrainerLog::Flush();
    }
}
