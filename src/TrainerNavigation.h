#pragma once
#include "TrainerInputCapture.h"
#include <windows.h>
#include "../ext/ImGui/imgui.h"
#include "../ext/ImGui/imgui_impl_win32.h"

// Configure before the platform NewFrame. Controller polling stays active so
// the menu can be reopened, but hidden/unfocused menus do not navigate.
namespace TrainerNavigation
{
    inline void Configure(bool menuOpen, HWND window)
    {
        TrainerInputCapture::EnsureInstalled(true);
        TrainerInputCapture::Update(menuOpen, window);
        ImGuiIO& io = ImGui::GetIO();
        const ImGuiConfigFlags flags = ImGuiConfigFlags_NavEnableKeyboard | ImGuiConfigFlags_NavEnableGamepad;
        if (menuOpen && GetForegroundWindow() == window)
            io.ConfigFlags |= flags;
        else
            io.ConfigFlags &= ~flags;
    }

    // Call after ImGui::NewFrame(), using the backend's existing controller poll.
    inline bool ShouldToggleMenu(HWND window)
    {
        static bool chordLatched = false;
        const bool connected = (ImGui::GetIO().BackendFlags & ImGuiBackendFlags_HasGamepad) != 0;
#if IMGUI_VERSION_NUM >= 18700
        const bool left = connected && ImGui::IsKeyDown(ImGuiKey_GamepadL3);
        const bool right = connected && ImGui::IsKeyDown(ImGuiKey_GamepadR3);
#else
        const unsigned int buttons = ImGui_ImplWin32_GetGamepadButtons();
        const bool left = connected && (buttons & 0x0040) != 0;  // XINPUT_GAMEPAD_LEFT_THUMB
        const bool right = connected && (buttons & 0x0080) != 0; // XINPUT_GAMEPAD_RIGHT_THUMB
#endif
        if (!left && !right)
            chordLatched = false;
        else if (left && right && !chordLatched)
        {
            chordLatched = true;
            return GetForegroundWindow() == window;
        }
        return false;
    }
}
