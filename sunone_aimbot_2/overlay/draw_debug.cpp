#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <Windows.h>
#include "imgui/imgui.h"
#include "overlay/draw_settings.h"
#include "overlay/overlay.h"
#include "overlay/config_dirty.h"
#include "overlay/ui_sections.h"
#include "nodes/node_graph.h"
#include "overlay/zh_cn.h"
#include "runtime/thread_loops.h"
#include "scr/data_collector.h"
#include <opencv2/core.hpp>
#include <chrono>
#include <cmath>
#include <iostream>
#include <mutex>
#include <vector>

void draw_debug()
{
    static NodeGraph::Workspace workspace;static NodeGraph::Telemetry telemetry;
    static std::vector<TrackDebugInfo> tracks;static int locked=-1;static double sampled=-1;
    if(ImGui::GetTime()-sampled>=0.15||sampled<0)
    {
        workspace=NodeGraph::service().workspace();telemetry=NodeGraph::service().telemetry();
        {std::lock_guard<std::mutex> lock(g_trackerDebugMutex);tracks=g_trackerDebugTracks;locked=g_trackerLockedId;}
        sampled=ImGui::GetTime();
    }
    if(OverlayUI::BeginSection("诊断","diagnostic_options"))
    {
        if(OverlayUI::CheckboxRow("详细控制台输出",&config.verbose))OverlayConfig_MarkDirty();
        if(ImGui::Button("OpenCV 构建信息"))std::cout<<cv::getBuildInformation()<<std::endl;
        ImGui::PushTextWrapPos(0);ImGui::TextDisabled("请在工作流节点中编辑采集、录制和截图设置。");ImGui::PopTextWrapPos();
        OverlayUI::EndSection();
    }
    if(OverlayUI::BeginSection("已启用的工作流节点","diagnostic_nodes"))
    {
        bool any=false;
        for(std::size_t graph=0;graph<workspace.graphs.size();++graph)
        {
            const auto& page=workspace.graphs[graph];if(!page.active||!page.enabled)continue;
            for(const auto& node:page.nodes)
            {
                using K=NodeGraph::NodeKind;
                if(node.kind!=K::CaptureSource&&node.kind!=K::Inference&&node.kind!=K::DepthInference&&node.kind!=K::DatasetOutput&&node.kind!=K::CollectDataset&&node.kind!=K::ScreenshotOutput&&node.kind!=K::OverlayOutput)continue;
                any=true;ImGui::PushID(static_cast<int>(graph));ImGui::PushID(node.id);
                ImGui::Separator();ImGui::Text("%s / %s",ZhCN::workflow(NodeGraph::workflowTitle(page).c_str()),ZhCN::text(NodeGraph::pageTitle(page).c_str()));
                ImGui::Text("%s #%d",ZhCN::node(node.kind).title,node.id);
                const NodeGraph::NodeValue* value=nullptr;
                if(telemetry.graphRevisions[graph]==NodeGraph::service().revision())
                    for(const auto& item:telemetry.graphs[graph])if(item.nodeId==node.id){value=&item;break;}
                if(node.disabled)ImGui::TextDisabled("已禁用");else if(node.bypassed)ImGui::TextDisabled("已旁路");
                else if(value&&!value->value.error.empty()){ImGui::PushTextWrapPos(0);ImGui::TextColored(ImVec4(1,0.4f,0.4f,1),"%s",ZhCN::text(value->value.error.c_str()));ImGui::PopTextWrapPos();}
                else ImGui::TextDisabled("%s",value&&value->active?"运行中":"等待中");
                if(node.kind==K::DatasetOutput||node.kind==K::CollectDataset)
                {
                    const auto state=cvm::GetDataCollectionNodeUiState(static_cast<int>(graph)*NodeGraph::NodeKeyStride+node.id);
                    ImGui::Text("图片 %llu 张   标签 %llu 个",static_cast<unsigned long long>(state.saved_image_count),static_cast<unsigned long long>(state.saved_label_count));
                    if(!state.resolved_output_dir.empty()){ImGui::PushTextWrapPos(0);ImGui::TextUnformatted(state.resolved_output_dir.c_str());ImGui::PopTextWrapPos();}
                    if(!state.status.empty()){ImGui::PushTextWrapPos(0);ImGui::TextUnformatted(state.status.c_str());ImGui::PopTextWrapPos();}
                }
                if(ImGui::Button("打开节点"))Overlay_OpenGraphNode(static_cast<int>(graph),node.id);
                ImGui::PopID();ImGui::PopID();
            }
        }
        if(!any)ImGui::TextDisabled("已启用的工作流中没有输入源或输出节点。");
        OverlayUI::EndSection();
    }
    if(OverlayUI::BeginSection("跟踪器","diagnostic_tracker"))
    {
        ImGui::Text("最近一次跟踪共 %zu 个目标，锁定 ID 为 %d",tracks.size(),locked);
        if(ImGui::BeginTable("##tracks",7,ImGuiTableFlags_Borders|ImGuiTableFlags_RowBg|ImGuiTableFlags_ScrollY,ImVec2(0,240)))
        {
            for(const char* name:{"ID","类别","已锁定","已观测","丢失帧数","位置","速度"})ImGui::TableSetupColumn(name);
            ImGui::TableHeadersRow();ImGuiListClipper clipper;clipper.Begin(static_cast<int>(tracks.size()));
            while(clipper.Step())for(int i=clipper.DisplayStart;i<clipper.DisplayEnd;++i)
            {
                const auto& track=tracks[i];ImGui::TableNextRow();ImGui::TableNextColumn();ImGui::Text("%d",track.trackId);
                ImGui::TableNextColumn();ImGui::Text("%d",track.classId);ImGui::TableNextColumn();ImGui::TextUnformatted(track.isLocked?"是":"否");
                ImGui::TableNextColumn();ImGui::TextUnformatted(track.observedThisFrame?"是":"否");ImGui::TableNextColumn();ImGui::Text("%d",track.missedFrames);
                ImGui::TableNextColumn();ImGui::Text("%.0f, %.0f",track.pivotX,track.pivotY);ImGui::TableNextColumn();ImGui::Text("%.0f",std::hypot(track.velocityX,track.velocityY));
            }
            ImGui::EndTable();
        }
        OverlayUI::EndSection();
    }
}
