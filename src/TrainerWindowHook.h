#pragma once
#include <Windows.h>
#include <CommCtrl.h>
#include <atomic>
#pragma comment(lib, "Comctl32.lib")

// Managed subclasses allow overlays above or below us to keep their callbacks.
// The bootstrap hook schedules installation on the window's owning thread.
namespace TrainerWindowHook
{
    static std::atomic<int> phase{ 0 }; // 0=new, 1=installing, 2=ready, 3=failed, 4=removed
    static std::atomic<unsigned> callbacks{ 0 };
    static HWND gameWindow = nullptr;
    static SUBCLASSPROC trainerCallback = nullptr;
    static HHOOK bootstrap = nullptr;
    static std::atomic<bool> removalRequested{ false };
    struct CallScope
    {
        CallScope() { callbacks.fetch_add(1); }
        ~CallScope() { callbacks.fetch_sub(1); }
    };
    static UINT InstallMessage()
    {
        static const UINT message = RegisterWindowMessageW(L"Zenbeau.Trainer.InstallWindowSubclass");
        return message;
    }
    static UINT RemoveMessage()
    {
        static const UINT message = RegisterWindowMessageW(L"Zenbeau.Trainer.RemoveWindowSubclass");
        return message;
    }
    static LRESULT CALLBACK Dispatch(HWND window, UINT message, WPARAM wParam, LPARAM lParam,
        UINT_PTR id, DWORD_PTR data)
    {
        CallScope scope;
        if (message == RemoveMessage())
        {
            if (RemoveWindowSubclass(window, Dispatch, id)) phase.store(4);
            else removalRequested.store(false); // Permit another request if removal failed.
            return DefSubclassProc(window, message, wParam, lParam);
        }
        return trainerCallback(window, message, wParam, lParam, id, data);
    }
    static LRESULT CALLBACK Bootstrap(int code, WPARAM wParam, LPARAM lParam)
    {
        CallScope scope;
        if (code >= 0 && wParam == PM_REMOVE)
        {
            const auto* message = reinterpret_cast<const MSG*>(lParam);
            if (message->hwnd == gameWindow && message->message == InstallMessage() && phase.load() == 1)
            {
                const bool installed = SetWindowSubclass(gameWindow, Dispatch,
                    reinterpret_cast<UINT_PTR>(&Dispatch), 0) != FALSE;
                UnhookWindowsHookEx(bootstrap);
                bootstrap = nullptr;
                phase.store(installed ? 2 : 3);
            }
        }
        return CallNextHookEx(nullptr, code, wParam, lParam);
    }
    static bool Install(HWND window, HMODULE module, SUBCLASSPROC callback)
    {
        if (phase.load() == 2) return true;
        int expected = 0;
        if (!phase.compare_exchange_strong(expected, 1)) return false;
        gameWindow = window;
        trainerCallback = callback;
        const DWORD thread = GetWindowThreadProcessId(window, nullptr);
        if (thread == GetCurrentThreadId())
        {
            phase.store(SetWindowSubclass(window, Dispatch, reinterpret_cast<UINT_PTR>(&Dispatch), 0) ? 2 : 3);
            return phase.load() == 2;
        }
        const UINT message = InstallMessage();
        bootstrap = thread && message ? SetWindowsHookExW(WH_GETMESSAGE, Bootstrap, module, thread) : nullptr;
        if (!bootstrap || !PostMessageW(window, message, 0, 0))
        {
            if (bootstrap) UnhookWindowsHookEx(bootstrap);
            bootstrap = nullptr;
            phase.store(3);
        }
        return false;
    }
    static bool Remove()
    {
        if (phase.load() == 4) return true;
        if (phase.load() != 2) return false;
        if (!IsWindow(gameWindow)) { phase.store(4); return true; }
        const UINT message = RemoveMessage();
        if (GetWindowThreadProcessId(gameWindow, nullptr) == GetCurrentThreadId())
        {
            if (RemoveWindowSubclass(gameWindow, Dispatch, reinterpret_cast<UINT_PTR>(&Dispatch))) phase.store(4);
            return phase.load() == 4;
        }
        if (!removalRequested.exchange(true) && (!message || !PostMessageW(gameWindow, message, 0, 0)))
            removalRequested.store(false);
        return false;
    }
    static void WaitForCallbacks()
    {
        while (callbacks.load()) Sleep(1);
    }
}
