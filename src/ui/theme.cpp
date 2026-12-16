#include "theme.h"
#include "imgui_internal.h"
#include <cstdio>

namespace UITheme {

void ApplyDarkRedStyle() {
    ImGuiStyle& style = ImGui::GetStyle();
    style.WindowPadding     = ImVec2(0.0f, 0.0f);
    style.FramePadding      = ImVec2(10.0f, 6.0f);
    style.ItemSpacing       = ImVec2(10.0f, 8.0f);
    style.ItemInnerSpacing  = ImVec2(8.0f, 6.0f);
    style.ScrollbarSize     = 10.0f;
    style.GrabMinSize       = 12.0f;

    style.WindowBorderSize  = 1.0f;
    style.ChildBorderSize   = 1.0f;
    style.FrameBorderSize   = 1.0f;

    style.WindowRounding    = 4.0f;
    style.ChildRounding     = 6.0f;
    style.FrameRounding     = 4.0f;
    style.GrabRounding      = 4.0f;
    style.ScrollbarRounding = 4.0f;

    ImVec4* colors = style.Colors;
    colors[ImGuiCol_Text]                  = TextPrimary;
    colors[ImGuiCol_TextDisabled]          = TextMuted;
    colors[ImGuiCol_WindowBg]              = BgPrimary;
    colors[ImGuiCol_ChildBg]               = BgCard;
    colors[ImGuiCol_PopupBg]               = BgCard;
    colors[ImGuiCol_Border]                = BorderSubtle;
    colors[ImGuiCol_BorderShadow]          = ImVec4(0, 0, 0, 0);
    colors[ImGuiCol_FrameBg]               = BgControl;
    colors[ImGuiCol_FrameBgHovered]        = ImVec4(42 / 255.f, 48 / 255.f, 59 / 255.f, 1.0f);
    colors[ImGuiCol_FrameBgActive]         = ImVec4(48 / 255.f, 55 / 255.f, 68 / 255.f, 1.0f);
    colors[ImGuiCol_TitleBg]               = BgSidebar;
    colors[ImGuiCol_TitleBgActive]         = BgSidebar;
    colors[ImGuiCol_TitleBgCollapsed]      = BgSidebar;
    colors[ImGuiCol_MenuBarBg]             = BgSidebar;
    colors[ImGuiCol_ScrollbarBg]           = BgSidebar;
    colors[ImGuiCol_ScrollbarGrab]         = BorderSubtle;
    colors[ImGuiCol_ScrollbarGrabHovered]  = AccentRed;
    colors[ImGuiCol_ScrollbarGrabActive]   = AccentRedHover;
    colors[ImGuiCol_CheckMark]             = AccentRedHover;
    colors[ImGuiCol_SliderGrab]            = AccentRed;
    colors[ImGuiCol_SliderGrabActive]      = AccentRedHover;
    colors[ImGuiCol_Button]                = AccentRed;
    colors[ImGuiCol_ButtonHovered]         = AccentRedHover;
    colors[ImGuiCol_ButtonActive]          = AccentRedDark;
    colors[ImGuiCol_Header]                = ImVec4(217 / 255.f, 38 / 255.f, 56 / 255.f, 0.30f);
    colors[ImGuiCol_HeaderHovered]         = ImVec4(240 / 255.f, 50 / 255.f, 70 / 255.f, 0.45f);
    colors[ImGuiCol_HeaderActive]          = AccentRed;
    colors[ImGuiCol_Separator]             = BorderSubtle;
    colors[ImGuiCol_TableHeaderBg]         = BgControl;
    colors[ImGuiCol_TableBorderStrong]     = BorderSubtle;
    colors[ImGuiCol_TableBorderLight]      = BorderSubtle;
    colors[ImGuiCol_TableRowBg]            = BgCard;
    colors[ImGuiCol_TableRowBgAlt]         = BgControl;
}

bool NavButton(const char* label, bool selected) {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return false;

    ImVec2 pos = window->DC.CursorPos;
    ImVec2 size(ImGui::GetContentRegionAvail().x, 34.0f);
    ImRect bb(pos, ImVec2(pos.x + size.x, pos.y + size.y));

    ImGuiID id = window->GetID(label);
    ImGui::ItemSize(bb);
    if (!ImGui::ItemAdd(bb, id)) return false;

    bool hovered = false, held = false;
    bool pressed = ImGui::ButtonBehavior(bb, id, &hovered, &held);

    ImDrawList* dl = window->DrawList;
    if (selected) {
        dl->AddRectFilled(bb.Min, bb.Max, ImGui::ColorConvertFloat4ToU32(ImVec4(217 / 255.f, 38 / 255.f, 56 / 255.f, 0.18f)), 5.0f);
        dl->AddRectFilled(bb.Min, ImVec2(bb.Min.x + 3.5f, bb.Max.y), ImGui::ColorConvertFloat4ToU32(AccentRedHover), 2.0f);
    } else if (hovered) {
        dl->AddRectFilled(bb.Min, bb.Max, ImGui::ColorConvertFloat4ToU32(BgControl), 5.0f);
    }

    ImU32 textCol = ImGui::ColorConvertFloat4ToU32(selected ? TextPrimary : (hovered ? TextPrimary : TextSecondary));
    dl->AddText(ImVec2(bb.Min.x + 14.0f, bb.Min.y + (size.y - ImGui::GetFontSize()) * 0.5f), textCol, label);

    return pressed;
}

void BeginSectionCard(const char* id, const char* title) {
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(14.0f, 14.0f));
    ImGui::PushStyleColor(ImGuiCol_ChildBg, BgCard);
    ImGui::BeginChild(id, ImVec2(0, 0), ImGuiChildFlags_Border | ImGuiChildFlags_AutoResizeY);
    ImGui::TextColored(AccentRedHover, "%s", title);
    ImGui::Spacing();
}

void EndSectionCard() {
    ImGui::EndChild();
    ImGui::PopStyleColor();
    ImGui::PopStyleVar();
    ImGui::Spacing();
}

bool ToggleSwitch(const char* label, bool* v) {
    ImGuiWindow* window = ImGui::GetCurrentWindow();
    if (window->SkipItems) return false;

    const float height = 22.0f;
    const float width  = 42.0f;
    const float radius = height * 0.5f;

    ImVec2 pos = window->DC.CursorPos;
    ImVec2 labelSize = ImGui::CalcTextSize(label, nullptr, true);
    ImRect totalBb(pos, ImVec2(pos.x + width + (labelSize.x > 0 ? labelSize.x + 10.0f : 0.0f), pos.y + height));

    ImGuiID id = window->GetID(label);
    ImGui::ItemSize(totalBb);
    if (!ImGui::ItemAdd(totalBb, id)) return false;

    bool hovered = false, held = false;
    bool pressed = ImGui::ButtonBehavior(totalBb, id, &hovered, &held);
    if (pressed) *v = !(*v);

    ImDrawList* dl = window->DrawList;
    ImRect trackBb(pos, ImVec2(pos.x + width, pos.y + height));

    ImU32 bgCol = ImGui::ColorConvertFloat4ToU32(*v ? AccentRed : BgControl);
    ImU32 borderCol = ImGui::ColorConvertFloat4ToU32((*v || hovered) ? AccentRedHover : BorderSubtle);
    ImU32 thumbCol = ImGui::ColorConvertFloat4ToU32(*v ? ImVec4(1, 1, 1, 1) : TextSecondary);

    dl->AddRectFilled(trackBb.Min, trackBb.Max, bgCol, radius);
    dl->AddRect(trackBb.Min, trackBb.Max, borderCol, radius, 0, 1.0f);

    float thumbX = *v ? (trackBb.Max.x - radius) : (trackBb.Min.x + radius);
    dl->AddCircleFilled(ImVec2(thumbX, trackBb.Min.y + radius), radius - 3.0f, thumbCol);

    if (labelSize.x > 0.0f) {
        dl->AddText(ImVec2(trackBb.Max.x + 10.0f, pos.y + (height - labelSize.y) * 0.5f),
                    ImGui::ColorConvertFloat4ToU32(TextPrimary), label);
    }

    return pressed;
}

bool ColorPickerCard(const char* label, Vec4Color& color) {
    bool changed = false;
    ImGui::PushID(label);
    ImGui::PushStyleColor(ImGuiCol_ChildBg, BgControl);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 10.0f));
    ImGui::BeginChild("##ColorCard", ImVec2(0, 0), ImGuiChildFlags_Border | ImGuiChildFlags_AutoResizeY);

    char hexBuf[16];
    snprintf(hexBuf, sizeof(hexBuf), "#%02X%02X%02X%02X",
             (int)(color.r * 255.0f), (int)(color.g * 255.0f),
             (int)(color.b * 255.0f), (int)(color.a * 255.0f));

    ImGui::TextUnformatted(label);
    ImGui::SameLine(ImGui::GetContentRegionAvail().x - 125.0f);
    ImGui::TextColored(TextSecondary, "%s", hexBuf);
    ImGui::SameLine();
    if (ImGui::ColorEdit4("##Picker", &color.r, ImGuiColorEditFlags_NoInputs | ImGuiColorEditFlags_NoLabel | ImGuiColorEditFlags_AlphaBar)) {
        changed = true;
    }

    // 5 Presets uit ColorPickerControl.xaml
    ImGui::TextColored(TextMuted, "Presets:");
    ImGui::SameLine();
    const struct { const char* id; Vec4Color col; } presets[] = {
        { "##P1", Vec4Color(217, 38, 56, 255) },
        { "##P2", Vec4Color(46, 204, 113, 255) },
        { "##P3", Vec4Color(52, 152, 219, 255) },
        { "##P4", Vec4Color(241, 196, 15, 255) },
        { "##P5", Vec4Color(255, 255, 255, 255) }
    };
    for (const auto& p : presets) {
        if (ImGui::ColorButton(p.id, ImVec4(p.col.r, p.col.g, p.col.b, p.col.a), ImGuiColorEditFlags_NoTooltip, ImVec2(18, 18))) {
            color.r = p.col.r;
            color.g = p.col.g;
            color.b = p.col.b;
            changed = true;
        }
        ImGui::SameLine();
    }
    ImGui::NewLine();

    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ImGui::PopID();
    return changed;
}

static const char* VkToName(int vk) {
    switch (vk) {
        case 0: return "None";
        case VK_LBUTTON: return "Mouse Left";
        case VK_RBUTTON: return "Mouse Right";
        case VK_MBUTTON: return "Mouse Middle";
        case VK_XBUTTON1: return "Mouse X1";
        case VK_XBUTTON2: return "Mouse X2";
        case VK_LMENU: return "Left Alt";
        case VK_LSHIFT: return "Left Shift";
        case VK_LCONTROL: return "Left Ctrl";
        case VK_INSERT: return "Insert";
        case VK_DELETE: return "Delete";
        case VK_HOME: return "Home";
        default: {
            static char buf[16];
            snprintf(buf, sizeof(buf), "VK 0x%02X", vk);
            return buf;
        }
    }
}

void HotkeySelector(HotkeyBind& bind) {
    ImGui::PushID(bind.actionName.c_str());
    ImGui::PushStyleColor(ImGuiCol_ChildBg, BgControl);
    ImGui::PushStyleVar(ImGuiStyleVar_WindowPadding, ImVec2(10.0f, 8.0f));
    ImGui::BeginChild("##HotkeyRow", ImVec2(0, 0), ImGuiChildFlags_Border | ImGuiChildFlags_AutoResizeY);

    ImGui::AlignTextToFramePadding();
    ImGui::TextUnformatted(bind.actionName.c_str());

    float rightStart = ImGui::GetContentRegionAvail().x - 240.0f;
    if (rightStart > 140.0f) ImGui::SameLine(rightStart);

    const char* btnText = bind.listening ? "[ Press Key... ]" : VkToName(bind.vkCode);
    ImGui::PushStyleColor(ImGuiCol_Button, bind.listening ? AccentRed : BgCard);
    if (ImGui::Button(btnText, ImVec2(130.0f, 0.0f))) {
        bind.listening = !bind.listening;
    }
    ImGui::PopStyleColor();

    if (bind.listening) {
        for (int vk = 1; vk < 255; ++vk) {
            if (vk == VK_LBUTTON && ImGui::IsItemHovered()) continue;
            if (GetAsyncKeyState(vk) & 0x8000) {
                if (vk == VK_ESCAPE) {
                    bind.vkCode = 0;
                } else {
                    bind.vkCode = vk;
                }
                bind.listening = false;
                break;
            }
        }
    }

    ImGui::SameLine();
    ImGui::SetNextItemWidth(100.0f);
    int modeIdx = static_cast<int>(bind.mode);
    const char* modes[] = { "Hold", "Toggle" };
    if (ImGui::Combo("##Mode", &modeIdx, modes, 2)) {
        bind.mode = static_cast<HotkeyMode>(modeIdx);
    }

    ImGui::EndChild();
    ImGui::PopStyleVar();
    ImGui::PopStyleColor();
    ImGui::PopID();
}

} // namespace UITheme
