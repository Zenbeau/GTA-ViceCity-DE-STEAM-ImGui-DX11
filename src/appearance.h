#pragma once

#include <algorithm>
#include <fstream>
#include <sstream>
#include <string>

class FontManager {
public:
    FontManager(const void* fontData = nullptr, int fontDataSize = 0) noexcept
        : embeddedFontData(fontData), embeddedFontDataSize(fontDataSize) { LoadSettings(); }

    void LoadFont(ImGuiIO& io) noexcept { AddSelectedFont(io); }

    void UpdateFont(ImGuiIO& io) noexcept {
        if (!fontNeedsUpdate)
            return;
#ifdef IMGUI_APPEARANCE_OPENGL3
        ImGui_ImplOpenGL3_DestroyFontsTexture();
#else
        ImGui_ImplDX11_InvalidateDeviceObjects();
#endif
        io.Fonts->Clear();
        AddSelectedFont(io);
#ifdef IMGUI_APPEARANCE_OPENGL3
        ImGui_ImplOpenGL3_CreateFontsTexture();
#else
        ImGui_ImplDX11_CreateDeviceObjects();
#endif
        fontNeedsUpdate = false;
    }

    void FontCombo(HMODULE dllHandle) noexcept {
        static const char* items[] = { "x1", "x2", "x3", "x4", "x5" };
        ImGui::SetNextItemWidth(200.0f * GetScale());
        if (ImGui::Combo("Select a font size", &selectedIndex, items, IM_ARRAYSIZE(items))) {
            SaveSettings();
            fontNeedsUpdate = true;
            PlaySoundA(MAKEINTRESOURCEA(102), dllHandle, SND_RESOURCE | SND_ASYNC);
        }
    }

    void ColorControls(HMODULE dllHandle) noexcept {
        if (!ImGui::TreeNode("Menu Colors"))
            return;

        const ImGuiColorEditFlags flags = ImGuiColorEditFlags_PickerHueWheel | ImGuiColorEditFlags_NoInputs;
        bool saveSettings = false;
        ImGui::ColorEdit3("Accent", &accentColor.x, flags);
        saveSettings |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::ColorEdit3("Text", &textColor.x, flags);
        saveSettings |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::ColorEdit3("Dark Controls", &darkNeutralColor.x, flags);
        saveSettings |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::ColorEdit3("Hover Controls", &hoverNeutralColor.x, flags);
        saveSettings |= ImGui::IsItemDeactivatedAfterEdit();
        ImGui::ColorEdit3("Window Background", &windowBackgroundColor.x, flags);
        saveSettings |= ImGui::IsItemDeactivatedAfterEdit();

        int transparencyPercent = static_cast<int>(menuTransparency * 100.0f + 0.5f);
        ImGui::SetNextItemWidth(400.0f * GetScale());
        if (ImGui::SliderInt("Menu Transparency", &transparencyPercent, 0, 90, "%d%%"))
            menuTransparency = transparencyPercent / 100.0f;
        saveSettings |= ImGui::IsItemDeactivatedAfterEdit();

        const float spacing = ImGui::GetStyle().ItemSpacing.x;
        const float width = 250.0f * GetScale();
        if (ImGui::Button("Save Color Scheme", ImVec2(width, 0.0f))) {
            savedAccentColor = accentColor;
            savedTextColor = textColor;
            savedDarkNeutralColor = darkNeutralColor;
            savedHoverNeutralColor = hoverNeutralColor;
            savedWindowBackgroundColor = windowBackgroundColor;
            savedMenuTransparency = menuTransparency;
            hasSavedColorScheme = true;
            saveSettings = true;
            PlaySoundA(MAKEINTRESOURCEA(102), dllHandle, SND_RESOURCE | SND_ASYNC);
        }
        ImGui::SameLine();
        if (ImGui::Button("Load Color Scheme", ImVec2(width, 0.0f))) {
            accentColor = savedAccentColor;
            textColor = savedTextColor;
            darkNeutralColor = savedDarkNeutralColor;
            hoverNeutralColor = savedHoverNeutralColor;
            windowBackgroundColor = savedWindowBackgroundColor;
            menuTransparency = savedMenuTransparency;
            saveSettings = true;
            PlaySoundA(MAKEINTRESOURCEA(102), dllHandle, SND_RESOURCE | SND_ASYNC);
        }
        if (ImGui::Button("Restore Original Color Scheme", ImVec2(width * 2.0f + spacing, 0.0f))) {
            accentColor = originalAccentColor;
            textColor = originalTextColor;
            darkNeutralColor = originalDarkNeutralColor;
            hoverNeutralColor = originalHoverNeutralColor;
            windowBackgroundColor = originalWindowBackgroundColor;
            menuTransparency = originalMenuTransparency;
            saveSettings = true;
            PlaySoundA(MAKEINTRESOURCEA(102), dllHandle, SND_RESOURCE | SND_ASYNC);
        }
        if (saveSettings)
            SaveSettings();
        ImGui::TreePop();
    }

    void SaveConfiguration() const { SaveSettings(); }
    float GetCurrentFontSize() const noexcept { return GetFontSizeFromIndex(selectedIndex); }
    float GetScale() const noexcept { return GetCurrentFontSize() / 35.0f; }

    void PushContentTextColor() const noexcept {
        ImGui::PushStyleColor(ImGuiCol_Text, textColor);
    }

    int PushStyleColors() const noexcept {
        ImGui::PushStyleColor(ImGuiCol_Text, accentColor);
        const ImVec4 titleBackground = ScaledColor(darkNeutralColor, 1.0f, 1.0f - menuTransparency);
        ImGui::PushStyleColor(ImGuiCol_TitleBg, titleBackground);
        ImGui::PushStyleColor(ImGuiCol_TitleBgActive, titleBackground);
        ImGui::PushStyleColor(ImGuiCol_TitleBgCollapsed, titleBackground);
        ImGui::PushStyleColor(ImGuiCol_WindowBg, ScaledColor(windowBackgroundColor, 1.0f, 1.0f - menuTransparency));
        ImGui::PushStyleColor(ImGuiCol_PopupBg, ScaledColor(windowBackgroundColor, 1.0f, 1.0f - menuTransparency));
        ImGui::PushStyleColor(ImGuiCol_CheckMark, accentColor);
        ImGui::PushStyleColor(ImGuiCol_FrameBg, ScaledColor(darkNeutralColor, 1.33f, 170.0f / 255.0f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgActive, ScaledColor(darkNeutralColor, 0.67f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_FrameBgHovered, ScaledColor(hoverNeutralColor, 1.11f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_SliderGrab, ScaledColor(accentColor, 0.60f, 220.0f / 255.0f));
        ImGui::PushStyleColor(ImGuiCol_SliderGrabActive, ScaledColor(accentColor, 0.60f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_TextSelectedBg, ScaledColor(accentColor, 0.60f, 1.0f));
        ImGui::PushStyleColor(ImGuiCol_Tab, ScaledColor(darkNeutralColor, 1.17f, 200.0f / 255.0f));
        ImGui::PushStyleColor(ImGuiCol_TabActive, ScaledColor(accentColor, 0.90f, 180.0f / 255.0f));
        ImGui::PushStyleColor(ImGuiCol_TabHovered, ScaledColor(accentColor, 0.60f, 130.0f / 255.0f));
        ImGui::PushStyleColor(ImGuiCol_Button, ScaledColor(darkNeutralColor, 1.0f, 200.0f / 255.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonActive, ScaledColor(accentColor, 0.90f, 180.0f / 255.0f));
        ImGui::PushStyleColor(ImGuiCol_ButtonHovered, hoverNeutralColor);
        ImGui::PushStyleColor(ImGuiCol_Header, ScaledColor(darkNeutralColor, 0.77f, 200.0f / 255.0f));
        ImGui::PushStyleColor(ImGuiCol_HeaderActive, ScaledColor(accentColor, 0.90f, 180.0f / 255.0f));
        ImGui::PushStyleColor(ImGuiCol_HeaderHovered, ScaledColor(accentColor, 0.60f, 130.0f / 255.0f));
        ImGui::PushStyleColor(ImGuiCol_ResizeGrip, ScaledColor(accentColor, 0.60f, 180.0f / 255.0f));
        ImGui::PushStyleColor(ImGuiCol_ResizeGripActive, ScaledColor(darkNeutralColor, 1.0f, 180.0f / 255.0f));
        ImGui::PushStyleColor(ImGuiCol_ResizeGripHovered, ScaledColor(hoverNeutralColor, 1.0f, 180.0f / 255.0f));
        return 25;
    }

private:
    template <typename T>
    static T ClampValue(T value, T minimum, T maximum) noexcept {
        return value < minimum ? minimum : (value > maximum ? maximum : value);
    }

    const ImVec4 originalAccentColor{ 222.0f / 255.0f, 0.0f, 0.0f, 1.0f };
    const ImVec4 originalTextColor{ 1.0f, 1.0f, 1.0f, 1.0f };
    const ImVec4 originalDarkNeutralColor{ 60.0f / 255.0f, 60.0f / 255.0f, 60.0f / 255.0f, 1.0f };
    const ImVec4 originalHoverNeutralColor{ 90.0f / 255.0f, 90.0f / 255.0f, 90.0f / 255.0f, 1.0f };
    const ImVec4 originalWindowBackgroundColor{ 0.0f, 0.0f, 0.0f, 1.0f };
    const float originalMenuTransparency{ 45.0f / 255.0f };

    const void* embeddedFontData{};
    int embeddedFontDataSize{};
    int selectedIndex{ 2 };
    bool fontNeedsUpdate{ false };
    ImVec4 accentColor{ originalAccentColor };
    ImVec4 textColor{ originalTextColor };
    ImVec4 darkNeutralColor{ originalDarkNeutralColor };
    ImVec4 hoverNeutralColor{ originalHoverNeutralColor };
    ImVec4 windowBackgroundColor{ originalWindowBackgroundColor };
    float menuTransparency{ originalMenuTransparency };
    ImVec4 savedAccentColor{ accentColor };
    ImVec4 savedTextColor{ textColor };
    ImVec4 savedDarkNeutralColor{ darkNeutralColor };
    ImVec4 savedHoverNeutralColor{ hoverNeutralColor };
    ImVec4 savedWindowBackgroundColor{ windowBackgroundColor };
    float savedMenuTransparency{ menuTransparency };
    bool hasSavedColorScheme{ false };

    static ImVec4 ScaledColor(const ImVec4& color, float brightness, float alpha) noexcept {
        return ImVec4(ClampValue(color.x * brightness, 0.0f, 1.0f),
            ClampValue(color.y * brightness, 0.0f, 1.0f),
            ClampValue(color.z * brightness, 0.0f, 1.0f), alpha);
    }

    float GetFontSizeFromIndex(int index) const noexcept {
        static const float sizes[] = { 15.0f, 25.0f, 35.0f, 45.0f, 55.0f };
        return sizes[ClampValue(index, 0, 4)];
    }

    void AddSelectedFont(ImGuiIO& io) noexcept {
        ImFont* font = nullptr;
        if (embeddedFontData && embeddedFontDataSize > 0) {
            ImFontConfig config;
            config.FontDataOwnedByAtlas = false;
            font = io.Fonts->AddFontFromMemoryTTF(
                const_cast<void*>(embeddedFontData), embeddedFontDataSize,
                GetCurrentFontSize(), &config);
        } else {
            font = io.Fonts->AddFontFromFileTTF("C:\\Windows\\Fonts\\SegoeUI.ttf", GetCurrentFontSize());
        }
        if (!font)
            io.Fonts->AddFontDefault();
    }

    static bool ParseColor(const std::string& value, ImVec4& color) noexcept {
        std::istringstream stream(value);
        float red{}, green{}, blue{};
        char comma1{}, comma2{};
        if (!(stream >> red >> comma1 >> green >> comma2 >> blue) || comma1 != ',' || comma2 != ',')
            return false;
        color = ImVec4(ClampValue(red, 0.0f, 1.0f), ClampValue(green, 0.0f, 1.0f),
            ClampValue(blue, 0.0f, 1.0f), 1.0f);
        return true;
    }

    void LoadSettings() noexcept {
        std::ifstream file("imgui_config.txt");
        std::string line;
        while (std::getline(file, line)) {
            const size_t separator = line.find('=');
            if (separator == std::string::npos)
                continue;
            const std::string key = line.substr(0, separator);
            const std::string value = line.substr(separator + 1);
            if (key == "FontIndex") {
                try { selectedIndex = ClampValue(std::stoi(value), 0, 4); } catch (...) {}
            } else if (key == "AccentColor") ParseColor(value, accentColor);
            else if (key == "TextColor") ParseColor(value, textColor);
            else if (key == "DarkNeutralColor") ParseColor(value, darkNeutralColor);
            else if (key == "HoverNeutralColor") ParseColor(value, hoverNeutralColor);
            else if (key == "WindowBackgroundColor") ParseColor(value, windowBackgroundColor);
            else if (key == "MenuTransparency") {
                try { menuTransparency = ClampValue(std::stof(value), 0.0f, 0.90f); } catch (...) {}
            } else if (key == "HasSavedColorScheme") hasSavedColorScheme = value == "1";
            else if (key == "SavedAccentColor") ParseColor(value, savedAccentColor);
            else if (key == "SavedTextColor") ParseColor(value, savedTextColor);
            else if (key == "SavedDarkNeutralColor") ParseColor(value, savedDarkNeutralColor);
            else if (key == "SavedHoverNeutralColor") ParseColor(value, savedHoverNeutralColor);
            else if (key == "SavedWindowBackgroundColor") ParseColor(value, savedWindowBackgroundColor);
            else if (key == "SavedMenuTransparency") {
                try { savedMenuTransparency = ClampValue(std::stof(value), 0.0f, 0.90f); } catch (...) {}
            }
        }
        if (!hasSavedColorScheme) {
            savedAccentColor = accentColor;
            savedTextColor = textColor;
            savedDarkNeutralColor = darkNeutralColor;
            savedHoverNeutralColor = hoverNeutralColor;
            savedWindowBackgroundColor = windowBackgroundColor;
            savedMenuTransparency = menuTransparency;
            hasSavedColorScheme = true;
        }
    }

    void SaveSettings() const {
        std::ofstream file("imgui_config.txt");
        if (!file)
            return;
        file << "FontIndex=" << selectedIndex << '\n'
            << "AccentColor=" << accentColor.x << ',' << accentColor.y << ',' << accentColor.z << '\n'
            << "TextColor=" << textColor.x << ',' << textColor.y << ',' << textColor.z << '\n'
            << "DarkNeutralColor=" << darkNeutralColor.x << ',' << darkNeutralColor.y << ',' << darkNeutralColor.z << '\n'
            << "HoverNeutralColor=" << hoverNeutralColor.x << ',' << hoverNeutralColor.y << ',' << hoverNeutralColor.z << '\n'
            << "WindowBackgroundColor=" << windowBackgroundColor.x << ',' << windowBackgroundColor.y << ',' << windowBackgroundColor.z << '\n'
            << "MenuTransparency=" << menuTransparency << '\n'
            << "HasSavedColorScheme=" << (hasSavedColorScheme ? 1 : 0) << '\n'
            << "SavedAccentColor=" << savedAccentColor.x << ',' << savedAccentColor.y << ',' << savedAccentColor.z << '\n'
            << "SavedTextColor=" << savedTextColor.x << ',' << savedTextColor.y << ',' << savedTextColor.z << '\n'
            << "SavedDarkNeutralColor=" << savedDarkNeutralColor.x << ',' << savedDarkNeutralColor.y << ',' << savedDarkNeutralColor.z << '\n'
            << "SavedHoverNeutralColor=" << savedHoverNeutralColor.x << ',' << savedHoverNeutralColor.y << ',' << savedHoverNeutralColor.z << '\n'
            << "SavedWindowBackgroundColor=" << savedWindowBackgroundColor.x << ',' << savedWindowBackgroundColor.y << ',' << savedWindowBackgroundColor.z << '\n'
            << "SavedMenuTransparency=" << savedMenuTransparency << '\n';
    }
};
