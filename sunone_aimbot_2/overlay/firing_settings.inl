// Included after aim_settings.inl. All edits use the original workflow draft.
#include "nodes/recoil_trigger.h"
namespace AimSettings {
inline void drawFiringPage(GraphKind kind,int& chosen)
{
    ensureEditorDraft();
    const bool recoil=kind==GraphKind::Recoil;
    const char* title=recoil?"压枪设置":"扳机设置";
    ImGui::PushID(title);
    ImGui::TextUnformatted(title);
    ImGui::SameLine();
    if(editor.loadFailed||editor.saveFailed||editor.error){
        ImGui::TextColored(ImVec4(1,.55f,.42f,1),"配置异常");
        ImGui::TextWrapped("%s",editor.loadFailed?editor.loadError.c_str():editor.message.c_str());
    }else ImGui::TextDisabled(editor.dirty?"等待自动保存":"与工作流同步");
    if(editor.loadFailed){ImGui::PopID();return;}

    const auto& graphs=editor.draft.graphs;
    std::vector<int> available;
    for(int i=0;i<int(graphs.size());++i)
        if(graphs[i].active&&graphs[i].kind==kind)available.push_back(i);
    if(available.empty()){
        ImGui::TextWrapped("未找到对应工作流，请从左侧「添加」创建%s模板。",recoil?"后坐力":"自动射击");
        ImGui::PopID();return;
    }
    int index=available.front();
    for(int i:available)if(workflowId(graphs[i],i)==chosen)index=i;
    const auto caption=[&](int i){
        const auto name=workflowTitle(graphs[i]);
        return std::string(ZhCN::text(name.c_str()))+"  #"+std::to_string(workflowId(graphs[i],i))+
            (graphs[i].enabled?"":"  · 已停用");
    };
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*0.55f);
    if(ImGui::BeginCombo("##workflow",caption(index).c_str())){
        for(int i:available)if(ImGui::Selectable(caption(i).c_str(),i==index))index=i;
        ImGui::EndCombo();
    }
    const auto& graph=graphs[index];
    chosen=workflowId(graph,index);
    ImGui::SameLine();ImGui::BeginDisabled(editor.undo.empty());
    const bool undo=ImGui::Button("撤销");ImGui::EndDisabled();
    ImGui::SameLine();ImGui::BeginDisabled(editor.redo.empty());
    const bool redo=ImGui::Button("重做");ImGui::EndDisabled();
    if(undo||redo){history(redo);ImGui::PopID();return;}
    ImGui::TextDisabled("此页设置由所有瞄准键共用。修改会同步到当前工作流。");
    if(!graph.enabled)ImGui::TextWrapped("此工作流已停用。可在左侧右键点击工作流名称重新启用。");
    ImGui::TextWrapped("%s",recoil?
        "两种模式都需要按住射击键。按键可在「快捷键」中修改。":
        "默认条件为按住瞄准键、当前检测到目标且画面中心在触发范围内。条件失效时松开射击键。");
    ImGui::PushID(chosen);
    Action action;
    int switchNode=-1;
    Kind requested=Kind::ZoomHeld;
    if(ImGui::BeginChild("##controls",ImVec2(0,0))){
        const auto show=[&](Kind type,const char* name,const char* note){
            int count=0;
            for(const auto& n:graph.nodes)if(n.kind==type){
                section(index,n,{type,name,note},action);
                ++count;
            }
            return count;
        };
        if(recoil){
            if(!show(Kind::RecoilEnabled,"启用压枪","控制后坐力补偿开关。"))
                ImGui::TextDisabled("工作流没有独立的后坐力开关。");
            if(const auto* mode=RecoilTrigger::modeInput(graph)){
                ImGui::Spacing();
                ImGui::TextColored(ImVec4(0.38f,0.85f,0.80f,1),"压枪触发方式");
                const bool active=mode->kind==Kind::ControlActive;
                if(ImGui::RadioButton("开镜时压枪",!active)&&active)switchNode=mode->id;
                ImGui::SameLine();
                if(ImGui::RadioButton("自瞄时压枪",active)&&!active){
                    requested=Kind::ControlActive;switchNode=mode->id;
                }
                ImGui::TextWrapped("%s",active?
                    "自瞄输出激活且按住射击键时补偿，无需按住开镜键。仅按瞄准键没有目标时不触发。":
                    "同时按住射击键和开镜键时补偿。这里读取按键状态，不检测游戏画面。");
                ImGui::Spacing();ImGui::Separator();
            }else ImGui::TextWrapped("当前工作流使用自定义触发条件。请在后坐力节点页修改，现有连线会保留。");
            if(!show(Kind::RecoilStrength,"垂直补偿","每次触发时向下移动的设备计数。可以输入小数，设为 0 时不补偿。"))
                ImGui::TextDisabled("工作流没有独立的补偿强度节点。");
        }else{
            if(!show(Kind::AutoShootEnabled,"启用自动射击","关闭后，默认工作流不再自动按下射击键。"))
                ImGui::TextDisabled("工作流没有独立的自动射击开关。");
            const char* scope="以检测框中心为基准缩放宽度和高度。1 表示原始检测框，0.5 表示宽高各减半。";
            int ranges=show(Kind::BoxContainsPoint,"触发范围",scope);
            ranges+=show(Kind::ScopeCheck,"触发范围",scope);
            if(!ranges)ImGui::TextDisabled("工作流没有可调的触发范围节点。");
            show(Kind::AutoAimEnabled,"免按瞄准键","默认工作流中，开启后无需按住瞄准键。仍需满足自动射击开关和目标条件。");
            if(ImGui::CollapsingHeader("高级选项 · 类别与跟踪")){
                show(Kind::FilterClasses,"类别筛选","类别编号由检测模型决定。");
                show(Kind::PreferClass,"优先类别","仅影响候选目标的排序。");
                show(Kind::TrackDetections,"目标跟踪","扳机切换延时独立设置，填 0 关闭。自动射击仍要求当前观测到目标。");
            }
        }
        ImGui::Spacing();
        ImGui::TextWrapped("自定义工作流以实际连线为准。显示「由连线控制」的参数可通过「定位节点」查看来源。");
    }
    ImGui::EndChild();
    ImGui::PopID();ImGui::PopID();
    if(switchNode>=0&&editor.observedRevision==service().revision()){
        if(auto* n=findNode(editor.draft.graphs[index],switchNode)){
            remember();
            n->kind=requested;
            edited();
        }
        return;
    }
    applyAction(action);
}
}
void draw_recoil_settings(){static int chosen=-1;AimSettings::drawFiringPage(NodeGraph::GraphKind::Recoil,chosen);}
void draw_trigger_settings(){static int chosen=-1;AimSettings::drawFiringPage(NodeGraph::GraphKind::AutoShoot,chosen);}
