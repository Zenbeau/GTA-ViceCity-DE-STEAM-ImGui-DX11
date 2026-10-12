#pragma once
#include <Windows.h>
#include <atomic>

// One readiness flag per trainer DLL, shared by rendering and window input.
namespace TrainerMenuInput
{
#ifdef TRAINER_MENU_INPUT_IMPLEMENTATION
    std::atomic<bool> ready{ false };
#else
    extern std::atomic<bool> ready;
#endif
    inline bool Ready() { return ready.load(std::memory_order_acquire); }
    inline void SetReady(bool value) { ready.store(value, std::memory_order_release); }
    inline bool Pressed()
    {
        static bool armed = false;
        static bool wasDown = false;
        if (!Ready()) { armed = wasDown = false; return false; }
        const bool down = (GetAsyncKeyState(VK_INSERT) & 0x8000) != 0;
        // A key held/spammed during startup must be released after readiness.
        if (!down) { armed = true; wasDown = false; return false; }
        if (!armed || wasDown) return false;
        wasDown = true;
        return true;
    }
}
