#define TRAINER_LOG_NAME "GTA-ViceCity-DE-STEAM-ImGui-DX11"
#define TRAINER_LOG_FILENAME L"GTA-ViceCity-DE-STEAM-ImGui-DX11.log"
#pragma once

#include <Windows.h>
#include <atomic>
#include <cstdarg>
#include <cstdio>
#include <cwchar>
#include <cstring>

// Only fixed diagnostic labels and numeric status data belong in this log.
// Never pass user text, paths, exception messages, addresses, or key input.
namespace TrainerLog
{
    struct PreserveLastError
    {
        DWORD value = GetLastError();
        ~PreserveLastError() { SetLastError(value); }
    };

    struct State
    {
        SRWLOCK lock = SRWLOCK_INIT;
        HANDLE file = INVALID_HANDLE_VALUE;
        ULONGLONG started = 0;
        DWORD bytes = 0;
        std::atomic<ULONGLONG> callbacks{ 0 }, submitted{ 0 }, menuFrames{ 0 }, nextStatus{ 0 };
        std::atomic<int> menu{ -1 }, width{ 0 }, height{ 0 }, vertices{ 0 }, indices{ 0 };
        std::atomic<bool> ready{ false };
        std::atomic<HWND> window{ nullptr };
    };

    inline State& Data() noexcept { static State state; return state; }

    inline void Write(const char* format, ...) noexcept
    {
        PreserveLastError preserve;
        State& state = Data();
        char line[1024];
        int prefix = _snprintf_s(line, sizeof(line), _TRUNCATE, "[+%llums] ",
            GetTickCount64() - state.started);
        if (prefix < 0) return;
        va_list args;
        va_start(args, format);
        _vsnprintf_s(line + prefix, sizeof(line) - prefix - 3, _TRUNCATE, format, args);
        va_end(args);
        size_t length = std::strlen(line);
        line[length++] = '\r'; line[length++] = '\n';
        AcquireSRWLockExclusive(&state.lock);
        if (state.file != INVALID_HANDLE_VALUE)
        {
            constexpr DWORD limit = 2 * 1024 * 1024;
            DWORD written = 0;
            if (state.bytes + length <= limit - 128)
            {
                if (WriteFile(state.file, line, static_cast<DWORD>(length), &written, nullptr))
                    state.bytes += written;
            }
            else
            {
                const char marker[] = "Log size limit reached (2 MiB); further records suppressed.\r\n";
                WriteFile(state.file, marker, sizeof(marker) - 1, &written, nullptr);
                FlushFileBuffers(state.file);
                CloseHandle(state.file);
                state.file = INVALID_HANDLE_VALUE;
            }
        }
        ReleaseSRWLockExclusive(&state.lock);
    }

    inline void Flush() noexcept
    {
        PreserveLastError preserve;
        State& state = Data();
        AcquireSRWLockExclusive(&state.lock);
        if (state.file != INVALID_HANDLE_VALUE) FlushFileBuffers(state.file);
        ReleaseSRWLockExclusive(&state.lock);
    }

    inline void Open(HMODULE module, const char* renderer) noexcept
    {
        PreserveLastError preserve;
        State& state = Data();
        state.started = GetTickCount64();
        state.nextStatus.store(state.started + 30000);
        wchar_t path[32768]{};
        const wchar_t* location = L"module folder";
        DWORD folderError = 0;
        DWORD length = GetModuleFileNameW(module, path, 32768);
        wchar_t* separator = length && length < 32768 ? std::wcsrchr(path, L'\\') : nullptr;
        if (separator && static_cast<size_t>(separator - path) + 1 + std::wcslen(TRAINER_LOG_FILENAME) < 32768)
        {
            wcscpy_s(separator + 1, 32768 - (separator + 1 - path), TRAINER_LOG_FILENAME);
            state.file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            if (state.file == INVALID_HANDLE_VALUE) folderError = GetLastError();
        }
        else folderError = length ? ERROR_FILENAME_EXCED_RANGE : GetLastError();
        if (state.file == INVALID_HANDLE_VALUE)
        {
            location = L"temporary folder";
            length = GetTempPathW(32768, path);
            if (length && length + std::wcslen(TRAINER_LOG_FILENAME) < 32768)
            {
                wcscpy_s(path + length, 32768 - length, TRAINER_LOG_FILENAME);
                state.file = CreateFileW(path, GENERIC_WRITE, FILE_SHARE_READ, nullptr,
                    CREATE_ALWAYS, FILE_ATTRIBUTE_NORMAL, nullptr);
            }
        }
        if (state.file == INVALID_HANDLE_VALUE)
        {
            OutputDebugStringA("Trainer diagnostic log could not be opened.\n");
            return;
        }
        Write("Trainer=%s; log schema=1; build=%s %s; architecture=%u-bit; renderer=%s",
            TRAINER_LOG_NAME, __DATE__, __TIME__, static_cast<unsigned>(sizeof(void*) * 8), renderer);
        Write("Privacy: no paths, usernames, machine identifiers, raw input, or memory dumps.");
        Write("Location=%ls; module-folder error=%lu; new session overwrites previous log.", location, folderError);
        HMODULE ntdll = GetModuleHandleW(L"ntdll.dll");
        Write("Wine/Proton detected=%s", ntdll && GetProcAddress(ntdll, "wine_get_version") ? "yes" : "no");
        // PE build identifiers describe the game binary, never the user's installation.
        const auto game = reinterpret_cast<const BYTE*>(GetModuleHandleW(nullptr));
        const auto dos = reinterpret_cast<const IMAGE_DOS_HEADER*>(game);
        if (dos && dos->e_magic == IMAGE_DOS_SIGNATURE)
        {
            const auto nt = reinterpret_cast<const IMAGE_NT_HEADERS*>(game + dos->e_lfanew);
            if (nt->Signature == IMAGE_NT_SIGNATURE)
                Write("Game image: PE timestamp=0x%08lX; image size=%lu; machine=0x%04X.",
                    nt->FileHeader.TimeDateStamp, nt->OptionalHeader.SizeOfImage, nt->FileHeader.Machine);
        }
        Write("Startup worker entered.");
        Flush();
    }

    struct ResultSite
    {
        std::atomic<long long> previous{ 0x7fffffffffffffffLL };
        std::atomic<ULONGLONG> next{ 0 };
    };

    inline void Record(ResultSite& site, const char* stage, long long code,
        bool failed, DWORD error, bool win32) noexcept
    {
        PreserveLastError preserve;
        const long long previous = site.previous.exchange(code, std::memory_order_relaxed);
        bool report = previous != code;
        if (!report && failed)
        {
            const ULONGLONG now = GetTickCount64();
            ULONGLONG next = site.next.load(std::memory_order_relaxed);
            report = now >= next && site.next.compare_exchange_strong(next, now + 30000);
        }
        if (!report) return;
        site.next.store(GetTickCount64() + 30000, std::memory_order_relaxed);
        if (win32 && failed)
            Write("%s: result=%lld (0x%08lX); Win32 error=%lu", stage, code,
                static_cast<unsigned long>(code), error);
        else
            Write("%s: result=%lld (0x%08lX)", stage, code, static_cast<unsigned long>(code));
        if (failed) Flush();
    }

    inline void Callback() noexcept
    {
        PreserveLastError preserve;
        if (Data().callbacks.fetch_add(1, std::memory_order_relaxed) == 0)
        {
            Write("First rendering callback reached.");
            Flush();
        }
    }

    inline void Menu(bool open) noexcept
    {
        PreserveLastError preserve;
        if (Data().menu.exchange(open ? 1 : 0, std::memory_order_relaxed) != (open ? 1 : 0))
            Write("Menu=%s", open ? "OPEN" : "CLOSED");
    }

    inline void Window(HWND window, const char* stage = "Game window", bool track = true) noexcept
    {
        PreserveLastError preserve;
        if (track) Data().window.store(window, std::memory_order_relaxed);
        RECT client{};
        DWORD owner = 0;
        if (window) GetWindowThreadProcessId(window, &owner);
        const BOOL valid = IsWindow(window);
        if (valid) GetClientRect(window, &client);
        Write("%s: valid=%s; owned=%s; visible=%s; minimized=%s; foreground=%s; client=%ldx%ld.",
            stage, valid ? "yes" : "no", owner == GetCurrentProcessId() ? "yes" : "no",
            IsWindowVisible(window) ? "yes" : "no", IsIconic(window) ? "yes" : "no",
            window && GetForegroundWindow() == window ? "yes" : "no", client.right, client.bottom);
    }

    inline void Submitted(bool open, int width, int height, int vertices, int indices) noexcept
    {
        PreserveLastError preserve;
        State& state = Data();
        Menu(open);
        state.width.store(width, std::memory_order_relaxed);
        state.height.store(height, std::memory_order_relaxed);
        state.vertices.store(vertices, std::memory_order_relaxed);
        state.indices.store(indices, std::memory_order_relaxed);
        if (state.submitted.fetch_add(1, std::memory_order_relaxed) == 0)
        {
            Write("First ImGui frame submitted; display=%dx%d; vertices=%d; indices=%d.", width, height, vertices, indices);
            Flush();
        }
        if (open && state.menuFrames.fetch_add(1, std::memory_order_relaxed) == 0)
        {
            Write("First visible menu frame submitted; display=%dx%d; vertices=%d; indices=%d.", width, height, vertices, indices);
            Flush();
        }
    }

    inline void Heartbeat() noexcept
    {
        PreserveLastError preserve;
        State& state = Data();
        const ULONGLONG now = GetTickCount64();
        ULONGLONG next = state.nextStatus.load(std::memory_order_relaxed);
        if (now < next || !state.nextStatus.compare_exchange_strong(next, now + 30000)) return;
        const ULONGLONG callbacks = state.callbacks.load(std::memory_order_relaxed);
        const ULONGLONG frames = state.submitted.load(std::memory_order_relaxed);
        Write("Status: callbacks=%llu; submitted=%llu; menu=%s; display=%dx%d; vertices=%d; indices=%d.",
            callbacks, frames, state.menu.load() == 1 ? "OPEN" : "CLOSED",
            state.width.load(), state.height.load(), state.vertices.load(), state.indices.load());
        if (!callbacks) Write("WARNING: hooks installed but no rendering callback observed yet.");
        else if (!frames) Write("WARNING: callbacks reached but no ImGui frame submitted yet (menu may be closed).");
        const HWND window = state.window.load(std::memory_order_relaxed);
        if (window) Window(window);
        Flush();
    }

    inline void Ready() noexcept
    {
        PreserveLastError preserve;
        Data().ready.store(true);
        Write("Rendering hooks enabled; waiting for game frames.");
        Flush();
    }

    inline void Close() noexcept
    {
        PreserveLastError preserve;
        Write("Diagnostic session closed.");
        State& state = Data();
        AcquireSRWLockExclusive(&state.lock);
        if (state.file != INVALID_HANDLE_VALUE)
        {
            FlushFileBuffers(state.file);
            CloseHandle(state.file);
            state.file = INVALID_HANDLE_VALUE;
        }
        ReleaseSRWLockExclusive(&state.lock);
    }

    struct WorkerSession
    {
        WorkerSession(HMODULE module, const char* renderer) noexcept { Open(module, renderer); }
        ~WorkerSession()
        {
            if (!Data().ready.load())
            {
                Write("STARTUP FAILED: rendering hooks were not enabled; see preceding stage/results.");
                Close();
            }
            else { Write("Startup worker exited."); Flush(); }
        }
    };
}

// Evaluate each existing API exactly once, preserve its result and LastError.
// Each call site logs its first result, changes, and throttled repeat failures.
#define TRAINER_LOG_STATUS(stage, expression) ([&]() { \
    auto value = (expression); const DWORD error = GetLastError(); \
    static TrainerLog::ResultSite site; \
    TrainerLog::Record(site, stage, static_cast<long long>(value), value != 0, error, false); \
    SetLastError(error); return value; }())
#define TRAINER_LOG_BOOL(stage, expression) ([&]() { \
    auto value = (expression); const DWORD error = GetLastError(); \
    static TrainerLog::ResultSite site; \
    TrainerLog::Record(site, stage, value ? 1 : 0, !value, error, false); \
    SetLastError(error); return value; }())
#define TRAINER_LOG_WIN32(stage, expression) ([&]() { \
    auto value = (expression); const DWORD error = GetLastError(); \
    static TrainerLog::ResultSite site; \
    TrainerLog::Record(site, stage, value ? 1 : 0, !value, error, true); \
    SetLastError(error); return value; }())
