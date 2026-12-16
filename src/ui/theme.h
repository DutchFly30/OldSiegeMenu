#pragma once
#include "imgui.h"
#include "../core/settings.h"

namespace UITheme {
    // Exacte kleuren uit Resources/Themes/DarkRedTheme.xaml
    inline constexpr ImVec4 BgPrimary      = ImVec4(13 / 255.f, 15 / 255.f, 18 / 255.f, 1.00f); // #0D0F12
    inline constexpr ImVec4 BgSidebar      = ImVec4(19 / 255.f, 22 / 255.f, 27 / 255.f, 1.00f); // #13161B
    inline constexpr ImVec4 BgCard         = ImVec4(24 / 255.f, 28 / 255.f, 34 / 255.f, 1.00f); // #181C22
    inline constexpr ImVec4 BgControl      = ImVec4(34 / 255.f, 39 / 255.f, 48 / 255.f, 1.00f); // #222730
    inline constexpr ImVec4 BorderSubtle   = ImVec4(43 / 255.f, 49 / 255.f, 60 / 255.f, 1.00f); // #2B313C
    inline constexpr ImVec4 AccentRed      = ImVec4(217 / 255.f, 38 / 255.f, 56 / 255.f, 1.00f); // #D92638
    inline constexpr ImVec4 AccentRedHover = ImVec4(240 / 255.f, 50 / 255.f, 70 / 255.f, 1.00f); // #F03246
    inline constexpr ImVec4 AccentRedDark  = ImVec4(122 / 255.f, 19 / 255.f, 30 / 255.f, 1.00f); // #7A131E
    inline constexpr ImVec4 TextPrimary    = ImVec4(242 / 255.f, 244 / 255.f, 248 / 255.f, 1.00f); // #F2F4F8
    inline constexpr ImVec4 TextSecondary  = ImVec4(154 / 255.f, 163 / 255.f, 178 / 255.f, 1.00f); // #9AA3B2
    inline constexpr ImVec4 TextMuted      = ImVec4(102 / 255.f, 112 / 255.f, 128 / 255.f, 1.00f); // #667080

    void ApplyDarkRedStyle();

    // Custom controls die 1-op-1 overeenkomen met ControlTemplates.xaml
    bool NavButton(const char* label, bool selected);
    void BeginSectionCard(const char* id, const char* title);
    void EndSectionCard();
    bool ToggleSwitch(const char* label, bool* v);
    bool ColorPickerCard(const char* label, Vec4Color& color);
    void HotkeySelector(HotkeyBind& bind);
}
