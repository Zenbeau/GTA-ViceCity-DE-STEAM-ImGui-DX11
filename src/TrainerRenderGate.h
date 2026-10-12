#pragma once
#include <windows.h>
#include <cstdint>
#include <cstring>

// RTSS follows jumps and can hook the trainer detour itself. Give it a real
// call/return function outside the unloadable DLL. Retiring the gate changes
// only its dispatch pointer; an overlay may still own its function prologue.
namespace TrainerRenderGate
{
    struct Gate
    {
        BYTE* page;
        void* original;
        void* volatile* dispatch;
        volatile LONG* active;
    };
    struct Registry { Gate gates[8]{}; unsigned count = 0; };
    inline Registry& Get() { static Registry registry; return registry; }

    inline void* Create(void* original, void* detour, unsigned arguments)
    {
        auto& registry = Get();
        if (!original || !detour || registry.count == 8 || arguments > 6) return nullptr;
        BYTE* page = static_cast<BYTE*>(VirtualAlloc(nullptr, 4096,
            MEM_COMMIT | MEM_RESERVE, PAGE_READWRITE));
        if (!page) return nullptr;
        BYTE* cursor = page;
        auto byte = [&](BYTE value) { *cursor++ = value; };
        auto dword = [&](DWORD value) { memcpy(cursor, &value, 4); cursor += 4; };
        auto relative = [&](BYTE* address) {
            dword(static_cast<DWORD>(address - (cursor + 4)));
        };
        auto* dispatch = reinterpret_cast<void* volatile*>(page + 256);
        auto* active = reinterpret_cast<volatile LONG*>(page + 272);
        *dispatch = detour;
#ifdef _WIN64
        // Win64: preserve register arguments and copy the two stack arguments
        // used by ResizeBuffers. The call site has 32 bytes of shadow space.
        byte(0x48); byte(0x83); byte(0xEC); byte(0x38); // sub rsp, 56
        byte(0xF0); byte(0xFF); byte(0x05); relative(page + 272);
        if (arguments > 4) {
            byte(0x48); byte(0x8B); byte(0x44); byte(0x24); byte(0x60);
            byte(0x48); byte(0x89); byte(0x44); byte(0x24); byte(0x20);
        }
        if (arguments > 5) {
            byte(0x48); byte(0x8B); byte(0x44); byte(0x24); byte(0x68);
            byte(0x48); byte(0x89); byte(0x44); byte(0x24); byte(0x28);
        }
        byte(0x48); byte(0x8B); byte(0x05); relative(page + 256);
        byte(0xFF); byte(0xD0); // call rax (rather than a followable tail jump)
        byte(0xF0); byte(0xFF); byte(0x0D); relative(page + 272);
        byte(0x48); byte(0x83); byte(0xC4); byte(0x38); byte(0xC3);
        // Unwinding must work through this non-leaf function as well.
        const BYTE unwind[] = { 1, 4, 1, 0, 4, 0x62, 0, 0 };
        memcpy(page + 288, unwind, sizeof(unwind));
        auto* function = reinterpret_cast<RUNTIME_FUNCTION*>(page + 304);
        function->BeginAddress = 0;
        function->EndAddress = static_cast<DWORD>(cursor - page);
        function->UnwindData = 288;
        if (!RtlAddFunctionTable(function, 1, reinterpret_cast<DWORD64>(page))) {
            VirtualFree(page, 0, MEM_RELEASE); return nullptr;
        }
#else
        // D3D9/OpenGL hooks use stdcall: copy arguments, let the callee remove
        // the copies, then remove the original caller's arguments on return.
        byte(0xF0); byte(0xFF); byte(0x05); dword(reinterpret_cast<DWORD>(active));
        for (unsigned i = 0; i < arguments; ++i) {
            byte(0xFF); byte(0x74); byte(0x24); byte(static_cast<BYTE>(arguments * 4));
        }
        byte(0xA1); dword(reinterpret_cast<DWORD>(dispatch)); byte(0xFF); byte(0xD0);
        byte(0xF0); byte(0xFF); byte(0x0D); dword(reinterpret_cast<DWORD>(active));
        byte(0xC2); byte(static_cast<BYTE>(arguments * 4)); byte(0);
#endif
        DWORD oldProtection;
        if (!VirtualProtect(page, 4096, PAGE_EXECUTE_READWRITE, &oldProtection)) {
#ifdef _WIN64
            RtlDeleteFunctionTable(reinterpret_cast<RUNTIME_FUNCTION*>(page + 304));
#endif
            VirtualFree(page, 0, MEM_RELEASE); return nullptr;
        }
        FlushInstructionCache(GetCurrentProcess(), page, cursor - page);
        registry.gates[registry.count++] = { page, original, dispatch, active };
        return page;
    }

    // Call only after disabling the trainer's rendering hooks. The fallback
    // is the restored API entry, never a MinHook trampoline about to be freed.
    inline void RetireAll()
    {
        auto& registry = Get();
        for (unsigned i = 0; i < registry.count; ++i)
            InterlockedExchangePointer(registry.gates[i].dispatch, registry.gates[i].original);
    }
    inline void WaitForCalls()
    {
        auto& registry = Get();
        for (unsigned i = 0; i < registry.count; ++i)
            while (InterlockedCompareExchange(registry.gates[i].active, 0, 0)) Sleep(1);
    }
    inline void* Caller(void* returnSlot, unsigned arguments)
    {
        const auto returnAddress = *static_cast<void**>(returnSlot);
        auto& registry = Get();
        for (unsigned i = 0; i < registry.count; ++i) {
            const auto address = reinterpret_cast<uintptr_t>(returnAddress);
            const auto page = reinterpret_cast<uintptr_t>(registry.gates[i].page);
            if (address >= page && address < page + 128) {
#ifdef _WIN64
                return *reinterpret_cast<void**>(static_cast<BYTE*>(returnSlot) + 64);
#else
                return *reinterpret_cast<void**>(static_cast<BYTE*>(returnSlot) + 4 * (arguments + 1));
#endif
            }
        }
        return returnAddress;
    }
    // Pages and unwind tables deliberately live until process exit: RTSS can
    // still have callbacks to them. Each retired page calls only the renderer.
}
