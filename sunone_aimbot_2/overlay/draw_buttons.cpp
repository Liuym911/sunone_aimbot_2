#define WIN32_LEAN_AND_MEAN
#define _WINSOCKAPI_
#include <winsock2.h>
#include <Windows.h>

#include <string>
#include <vector>

#include "imgui/imgui.h"
#include "sunone_aimbot_2.h"
#include "overlay.h"
#include "overlay/config_dirty.h"
#include "overlay/ui_sections.h"
#include "overlay/node_editor.h"
#include <algorithm>

namespace
{
int findKeyIndexByName(const std::string& keyName)
{
    for (size_t k = 0; k < key_names.size(); ++k)
    {
        if (key_names[k] == keyName)
            return static_cast<int>(k);
    }
    return 0;
}

bool drawButtonBindingRows(const char* rowLabel, std::vector<std::string>& bindings, bool keepAtLeastOne)
{
    if (key_names_cstrs.empty())
    {
        ImGui::TextDisabled("没有可用的按键列表。");
        return false;
    }

    const bool targeting=&bindings==&config.button_targeting;
    bool changed = false;
    if (bindings.empty() && keepAtLeastOne)
    {
        bindings.push_back("None");
        changed = true;
    }

    for (size_t i = 0; i < bindings.size();)
    {
        std::string& currentKeyName = bindings[i];
        int currentIndex = findKeyIndexByName(currentKeyName);
        const std::string indexedLabel = (bindings.size() > 1)
            ? std::string(rowLabel) + " " + std::to_string(i + 1)
            : std::string(rowLabel);

        ImGui::PushID(static_cast<int>(i));

        const auto row = OverlayUI::BeginSettingRow(indexedLabel.c_str());
        const float actionBtnW = ImGui::GetFrameHeight();
        const float editWidth=targeting?ImGui::CalcTextSize("编辑配置").x+ImGui::GetStyle().FramePadding.x*2+6:0;
        float comboWidth = row.controlWidth - (actionBtnW * 2.0f + 7.0f + editWidth);
        if (comboWidth < 1.0f)
            comboWidth = 1.0f;
        ImGui::SetNextItemWidth(comboWidth);

        if (ImGui::Combo("##value", &currentIndex, key_names_cstrs.data(), static_cast<int>(key_names_cstrs.size())))
        {
            const auto& next=key_names[currentIndex];
            if(!targeting||next=="None"||std::find(bindings.begin(),bindings.end(),next)==bindings.end()){
                if(targeting&&next!=currentKeyName&&std::count(bindings.begin(),bindings.end(),currentKeyName)==1){
                    auto old=AimKeys::lookup(config.aimKeyProfiles,currentKeyName);
                    config.aimKeyProfiles.erase(currentKeyName);
                    if(old&&next!="None")config.aimKeyProfiles[next]=old;
                }
                currentKeyName=next;
                changed=true;
            }
        }

        ImGui::SameLine(0.0f, 4.0f);
        if(targeting){
            ImGui::BeginDisabled(currentKeyName=="None");
            if(ImGui::Button("编辑配置"))Overlay_EditAimKey(currentKeyName);
            ImGui::EndDisabled();
            ImGui::SameLine(0.0f,4.0f);
        }
        if (ImGui::Button("+", ImVec2(actionBtnW, 0.0f)))
        {
            bindings.insert(bindings.begin() + static_cast<std::vector<std::string>::difference_type>(i + 1), "None");
            changed = true;
        }

        ImGui::SameLine(0.0f, 3.0f);
        bool removedCurrent = false;
        if (ImGui::Button("-", ImVec2(actionBtnW, 0.0f)))
        {
            if(targeting&&std::count(bindings.begin(),bindings.end(),bindings[i])==1)
                config.aimKeyProfiles.erase(bindings[i]);
            if (bindings.size() <= 1 && keepAtLeastOne)
            {
                bindings[0] = "None";
            }
            else
            {
                bindings.erase(bindings.begin() + static_cast<std::vector<std::string>::difference_type>(i));
                removedCurrent = true;
            }
            changed = true;
        }

        OverlayUI::EndSettingRow(row);
        ImGui::PopID();

        if (removedCurrent)
            continue;

        ++i;
    }

    return changed;
}

void drawBindingRowsAndMarkDirty(const char* rowLabel, std::vector<std::string>& bindings, bool keepAtLeastOne = true)
{
    if (drawButtonBindingRows(rowLabel, bindings, keepAtLeastOne))
        OverlayConfig_MarkDirty();
}
}

void draw_buttons()
{
    if (OverlayUI::BeginSection("快捷键", "buttons_section_hotkeys"))
    {
        ImGui::TextWrapped("点击 + 添加不同的瞄准键，再点「编辑配置」。同时按下时，上方按键优先。删除按键或改成 None 会清除该键配置。");
        drawBindingRowsAndMarkDirty("瞄准", config.button_targeting);
        drawBindingRowsAndMarkDirty("射击", config.button_shoot);
        drawBindingRowsAndMarkDirty("开镜", config.button_zoom);
        drawBindingRowsAndMarkDirty("退出", config.button_exit);
        drawBindingRowsAndMarkDirty("暂停", config.button_pause);
        drawBindingRowsAndMarkDirty("重新加载设置和工作流", config.button_reload_config);
        drawBindingRowsAndMarkDirty("打开悬浮菜单", config.button_open_overlay);

        const auto row = OverlayUI::BeginSettingRow("用方向键微调已启用的工作流");
        if (ImGui::Checkbox("##value", &config.enable_arrows_settings))
            OverlayConfig_MarkDirty();
        OverlayUI::EndSettingRow(row);
        OverlayUI::EndSection();
    }
}
