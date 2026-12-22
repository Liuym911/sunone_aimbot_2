// Included in node_editor.cpp so edits use the same draft, undo stack and persistence.
#include "overlay/config_dirty.h"
namespace AimSettings {
inline auto& selectedKey=AimKeyEditor::selected;

using namespace NodeGraph;
using Kind = NodeKind;
struct Group {
    Kind kind;
    const char* title;
    const char* note;
};
struct Page {
    const char* name;
    std::vector<Group> groups;
};
inline const std::vector<Page>& pages()
{
    static const std::vector<Page> result{
        {"速度曲线", {
            {Kind::SpeedCurve,"速度曲线","速度为移动倍率，半径以采集画面的像素计。最大距离设为 0 时使用画面中心到角点的距离。"}
        }},
        {"目标与偏移", {
            {Kind::TargetAnchor,"瞄准偏移","偏移从检测框顶部向下计算。0 为顶部，0.5 为中心，1 为底部。"},
            {Kind::FilterClasses,"类别筛选","类别编号取决于检测模型。"},
            {Kind::PreferClass,"优先类别","只影响候选目标的优先顺序。"},
            {Kind::TrackDetections,"目标跟踪","持续锁定时，从原目标消失开始计时。首次锁定和找回同一目标无需等待，填 0 关闭。"}
        }},
        {"预判与修正", {
            {Kind::PredictionTime,"预测时间","基础时长用秒，额外时间用毫秒。计入延迟时会加上观测延迟，合计限制在 0 到 1.5 秒。"},
            {Kind::CameraCompensation,"镜头运动补偿","修正镜头移动对目标位置估计的影响。"},
            {Kind::MotionEstimate,"运动估计","卡尔曼滤波使用连续观测估计位置和速度。"},
            {Kind::FutureTrail,"未来轨迹","轨迹帧数控制显示长度。实际预测时长由预测时间节点决定。"}
        }},
        {"移动与标定", {
            {Kind::MouseProfile,"共享鼠标标定","修改会影响引用同名标定的工作流。自动测量请前往工具中的鼠标校准。"},
            {Kind::NormalizeFps,"帧率归一化","采集帧率高于基准时按比例缩放。开启跨帧小数累积后，单路直连输出会把取整余量留到下一帧。CAT BOX 原生模式会按帧率分步发送，最多 3 步。"},
            {Kind::WindMotion,"风力移动","此节点只处理输出移动轨迹。"}
        }}
    };
    return result;
}

inline double stepFor(const ParameterSpec& spec)
{
    const std::string_view key=spec.key;
    if(key=="switch_delay_ms")return 10;
    if(spec.kind==ParameterKind::Integer)return 1;
    if(key=="yaw"||key=="pitch")return 0.0001;
    if(key=="lookahead")return 0.001;
    if(key=="kalman_additional_prediction_ms"||key=="base_fps")return 1;
    if(key=="snap_radius"||key=="exponent")return 0.1;
    if(key=="near_radius"||key=="max_distance"||key=="kalman_max_velocity")return 1;
    return 0.01;
}
inline const char* label(const ParameterSpec& spec)
{
    const std::string_view key=spec.key;
    if(key=="yaw")return "水平系数 Yaw";
    if(key=="pitch")return "垂直系数 Pitch";
    if(key=="lookahead")return "预测时长（秒）";
    if(key=="kalman_compensate_detection_delay")return "计入检测延迟";
    if(key=="max_distance")return "最大距离";
    return spec.label;
}

struct Action {
    int graph=-1,node=-1;
    const char* key=nullptr;
    double value=0;
    bool focus=false;
    bool inherit=false;
};
inline void field(const Graph& graph,const Node& node,int index,const ParameterSpec& spec,Action& action)
{
    const bool wired=drivenInput(graph,node,spec.key)>=0;
    ImGui::PushID(spec.key);
    ImGui::TableNextRow();
    ImGui::TableNextColumn();
    ImGui::AlignTextToFramePadding();
    const bool custom=graph.kind==GraphKind::Aim&&!selectedKey.empty()&&node.kind!=Kind::MouseProfile;
    const auto data=custom?AimKeys::lookup(config.aimKeyProfiles,selectedKey):nullptr;
    const AimKeys::Id id{workflowId(graph,index),node.id,int(node.kind)};
    const bool overridden=!wired&&data&&data->count(id)&&data->at(id).count(spec.key);
    ImGui::TextWrapped("%s%s",label(spec),overridden?"  *":"");
    if(overridden){
        ImGui::SameLine();
        if(ImGui::SmallButton("继承"))action={index,node.id,spec.key,0,false,true};
    }
    ImGui::TableNextColumn();
    if(wired){
        ImGui::AlignTextToFramePadding();
        ImGui::TextDisabled("由连线控制");
    }else{
        const double initial=overridden?data->at(id).at(spec.key):parameter(node,spec.key);
        double value=initial;
        bool changed=false;
        if(spec.kind==ParameterKind::Boolean){
            bool flag=value!=0;
            changed=ImGui::Checkbox("##toggle",&flag);
            value=flag?1:0;
        }else{
            const double step=stepFor(spec),fast=step*10;
            const bool integer=spec.kind==ParameterKind::Integer;
            const std::string_view key=spec.key;
            const bool precise=key=="yaw"||key=="pitch";
            ImGui::SetNextItemWidth(-1);
            changed=ImGui::InputScalar("##number",ImGuiDataType_Double,&value,&step,&fast,
                integer?"%.0f":precise?"%.9g":"%.7g");
            if(integer)value=std::round(value);
        }
        if(changed&&std::isfinite(value)){
            value=std::clamp(value,spec.minValue,spec.maxValue);
            if(value!=initial){
                if(!custom)rememberParameterChange();
                action={index,node.id,spec.key,value,false};
            }
        }
        if(ImGui::IsItemHovered()&&spec.kind!=ParameterKind::Boolean)
            ImGui::SetTooltip("范围 %g 至 %g    步长 %g",spec.minValue,spec.maxValue,stepFor(spec));
    }
    ImGui::PopID();
}

inline void section(int index,const Node& node,const Group& group,Action& action)
{
    const auto& graph=editor.draft.graphs[index];
    ImGui::PushID(index);ImGui::PushID(node.id);
    ImGui::Spacing();
    ImGui::AlignTextToFramePadding();
    ImGui::TextColored(ImVec4(0.38f,0.85f,0.80f,1),"%s",group.title);
    ImGui::SameLine();ImGui::TextDisabled("#%d",node.id);
    ImGui::SameLine();
    if(ImGui::SmallButton("定位节点"))action={index,node.id,nullptr,0,true};
    if(node.kind==Kind::MouseProfile&&!selectedKey.empty()){
        ImGui::TextDisabled("所有按键共享标定。切回「公共配置」可编辑。");
        ImGui::PopID();ImGui::PopID();return;
    }
    if(node.kind==Kind::MouseProfile)
        ImGui::TextDisabled("共享名称  %s",textParameter(node,"name").c_str());
    if(!graph.enabled||node.disabled||node.bypassed)
        ImGui::TextWrapped("此节点已禁用或旁路，或所属工作流已关闭。修改会保存，启用后才生效。");
    ImGui::TextWrapped("%s",group.note);
    if(node.kind==Kind::SpeedCurve&&parameter(node,"min_speed")==parameter(node,"max_speed"))
        ImGui::TextWrapped("最低和最高速度相同，当前曲线指数不会改变速度。");
    if(node.kind==Kind::MouseProfile&&(parameter(node,"sens")==0||parameter(node,"yaw")==0||parameter(node,"pitch")==0))
        ImGui::TextWrapped("灵敏度或轴系数为零时，像素换算不会输出移动量。");
    if(ImGui::BeginTable("fields",2,ImGuiTableFlags_RowBg|ImGuiTableFlags_SizingStretchProp)){
        ImGui::TableSetupColumn("参数",ImGuiTableColumnFlags_WidthStretch,0.52f);
        ImGui::TableSetupColumn("数值",ImGuiTableColumnFlags_WidthStretch,0.48f);
        for(const auto& spec:ZhCN::node(node.kind).parameters)field(graph,node,index,spec,action);
        ImGui::EndTable();
    }
    ImGui::Spacing();ImGui::Separator();
    ImGui::PopID();ImGui::PopID();
}

inline std::string workflowLabel(int index)
{
    const auto& g=editor.draft.graphs[index];
    return (g.workflowName.empty()?std::string("瞄准工作流"):g.workflowName)+"  #"+std::to_string(workflowId(g,index));
}
inline void applyAction(const Action& action)
{
    // Publishing may replace the draft. Finish all rendering before changing it.
    if(action.focus){Overlay_OpenGraphNode(action.graph,action.node);return;}
    if(action.key&&editor.observedRevision==service().revision()){
        auto& g=editor.draft.graphs[action.graph];
        if(auto* n=findNode(g,action.node);n&&drivenInput(g,*n,action.key)<0){
            if(g.kind==GraphKind::Aim&&!selectedKey.empty()){
                const auto old=AimKeys::lookup(config.aimKeyProfiles,selectedKey);
                auto data=std::make_shared<AimKeys::Profile>(old?*old:AimKeys::Profile{});
                const AimKeys::Id id{workflowId(g,action.graph),n->id,int(n->kind)};
                auto& values=(*data)[id];
                if(action.inherit)values.erase(action.key);else values[action.key]=action.value;
                if(values.empty())data->erase(id);
                if(data->empty())config.aimKeyProfiles.erase(selectedKey);else config.aimKeyProfiles[selectedKey]=data;
                OverlayConfig_MarkDirty();return;
            }
            n->parameters[action.key]=action.value;
            edited();
        }
    }
}
inline void draw()
{
    ensureEditorDraft();
    ImGui::PushID("aim_settings");
    ImGui::TextUnformatted("瞄准设置");
    ImGui::SameLine();
    if(editor.loadFailed||editor.saveFailed||editor.error)
        ImGui::TextColored(ImVec4(1,.55f,.42f,1),"配置异常");
    else ImGui::TextDisabled(editor.dirty?"等待自动保存":"与工作流同步");
    if(editor.loadFailed||editor.saveFailed||editor.error)
        ImGui::TextWrapped("%s",editor.loadFailed?editor.loadError.c_str():editor.message.c_str());
    if(editor.loadFailed){ImGui::PopID();return;}
    std::vector<int> available;
    const auto& graphs=editor.draft.graphs;
    for(int i=0;i<int(graphs.size());++i)
        if(graphs[i].active&&graphs[i].kind==GraphKind::Aim)available.push_back(i);
    if(available.empty()){
        ImGui::TextWrapped("没有瞄准工作流。请从左侧添加一个瞄准模板。");
        ImGui::PopID();return;
    }
    static int chosen=-1;
    int index=available.front();
    for(int i:available)if(workflowId(graphs[i],i)==chosen)index=i;
    ImGui::SetNextItemWidth(ImGui::GetContentRegionAvail().x*0.55f);
    if(ImGui::BeginCombo("##workflow",workflowLabel(index).c_str())){
        for(int i:available)if(ImGui::Selectable(workflowLabel(i).c_str(),i==index))index=i;
        ImGui::EndCombo();
    }
    chosen=workflowId(graphs[index],index);
    const auto& keys=config.button_targeting;
    if(std::find(keys.begin(),keys.end(),selectedKey)==keys.end())selectedKey.clear();
    ImGui::SameLine();
    ImGui::SetNextItemWidth(-1);
    if(ImGui::BeginCombo("##keyProfile",selectedKey.empty()?"公共配置":selectedKey.c_str())){
        if(ImGui::Selectable("公共配置",selectedKey.empty()))selectedKey.clear();
        for(const auto& key:keys)if(key!="None"&&!key.empty()&&ImGui::Selectable(key.c_str(),selectedKey==key))selectedKey=key;
        ImGui::EndCombo();
    }
    if(selectedKey.empty()){
    ImGui::BeginDisabled(editor.undo.empty());
    const bool undo=ImGui::Button("撤销");ImGui::EndDisabled();
    ImGui::SameLine();ImGui::BeginDisabled(editor.redo.empty());
    const bool redo=ImGui::Button("重做");ImGui::EndDisabled();
    if(undo||redo){history(redo);ImGui::PopID();return;}
    ImGui::TextDisabled("编辑后自动保存，撤销与节点编辑器共用历史。");
    }else{
        ImGui::TextWrapped("仅编辑 %s。带 * 的参数已独立保存，其余继承公共配置。节点编辑器显示公共值。",selectedKey.c_str());
        if(ImGui::SmallButton("重置此键所有配置"))ImGui::OpenPopup("重置按键配置");
        if(ImGui::BeginPopup("重置按键配置")){
            ImGui::Text("清除 %s 在所有瞄准工作流中的修改？",selectedKey.c_str());
            if(ImGui::Button("确认重置")){config.aimKeyProfiles.erase(selectedKey);OverlayConfig_MarkDirty();ImGui::CloseCurrentPopup();}
            ImGui::SameLine();if(ImGui::Button("取消"))ImGui::CloseCurrentPopup();
            ImGui::EndPopup();
        }
    }
    ImGui::PushID(selectedKey.c_str());
    Action action;
    ImGui::PushID(chosen);
    if(ImGui::BeginTabBar("aim_pages",ImGuiTabBarFlags_FittingPolicyScroll)){
        for(const auto& page:pages()){
            if(!ImGui::BeginTabItem(page.name))continue;
            if(ImGui::BeginChild("##page",ImVec2(0,0))){
                for(const auto& group:page.groups){
                    int count=0;
                    for(const auto& n:graphs[index].nodes)if(n.kind==group.kind){
                        section(index,n,group,action);++count;
                    }
                    if(group.kind==Kind::MouseProfile){
                        for(int i=0;i<int(graphs.size());++i){
                            const auto& g=graphs[i];
                            if(i==index||!g.enabled||!g.active||g.kind==GraphKind::Vision)continue;
                            for(const auto& n:g.nodes)if(n.kind==Kind::MouseProfile&&!n.disabled&&!n.bypassed){
                                const auto name=textParameter(n,"name");
                                for(const auto& ref:graphs[index].nodes)
                                    if(calibrationIdentifier(ref.kind)&&ref.kind!=Kind::MouseProfile&&textParameter(ref,"name")==name){
                                        ImGui::TextDisabled("来自工作流 #%d",workflowId(g,i));
                                        section(i,n,group,action);++count;break;
                                    }
                            }
                        }
                        if(count>1)ImGui::TextWrapped("存在多个标定节点，请检查共享名称。重名的有效标定无法唯一匹配。");
                    }
                    if(!count)ImGui::TextDisabled("%s  ·  未找到对应节点",group.title);
                }
            }
            ImGui::EndChild();ImGui::EndTabItem();
        }
        ImGui::EndTabBar();
    }
    ImGui::PopID();ImGui::PopID();ImGui::PopID();
    applyAction(action);
}
}
void draw_aim_settings(){AimSettings::draw();}
