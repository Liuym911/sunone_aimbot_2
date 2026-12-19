#define WIN32_LEAN_AND_MEAN
#define _WINSOCKAPI_
#include <winsock2.h>
#include <Windows.h>
#include "imgui/imgui.h"
#include "overlay/overlay.h"
#include "overlay/draw_settings.h"
#include "overlay/zh_cn.h"
#include "overlay/config_dirty.h"
#include "overlay/ui_sections.h"
#include "overlay/node_editor.h"
#include "mcp/workflow_host.h"
#include <algorithm>
#include <thread>
void draw_system()
{
    if(OverlayUI::BeginSection("智能体访问","agent_access"))
    {
        auto connection=WorkflowMcp::status();
        if(OverlayUI::CheckboxRow("本地 MCP",&config.local_mcp_enabled))OverlayConfig_MarkDirty();
        ImGui::TextWrapped("%s",ZhCN::text(connection.message.c_str()));
        if(connection.running)
        {
            ImGui::TextDisabled("已处理请求：%llu",connection.calls);
            static int client=0;
            const char* clients[]={"Claude Code","Claude Desktop","Codex","其他 MCP 客户端"};
            OverlayUI::ComboRow("智能体",&client,clients,4);
            const auto selected=static_cast<WorkflowMcp::Client>(client);
            if(client==0||client==2)
            {
                if(ImGui::Button("复制安装命令")){const auto command=WorkflowMcp::clientConfiguration(selected,true);ImGui::SetClipboardText(command.c_str());}
                ImGui::SameLine();
            }
            if(ImGui::Button(client==2?"复制 TOML":"复制 MCP 配置")){const auto configuration=WorkflowMcp::clientConfiguration(selected);ImGui::SetClipboardText(configuration.c_str());}
            if(client==0)ImGui::TextWrapped("将命令粘贴到 PowerShell，然后在 Claude Code 中重新连接 MCP 服务。也可以使用 JSON 配置 .mcp.json。");
            else if(client==1)ImGui::TextWrapped("将 mcpServers 合并到 Claude Desktop 的「开发者 → 编辑配置」中，保留其他服务条目，再重启 Claude。");
            else if(client==2)ImGui::TextWrapped("在 PowerShell 执行命令，或将 TOML 加入 Codex 的 config.toml，然后重启 MCP 连接。");
        }
        ImGui::TextWrapped("本地智能体可以编辑工作流，支持撤销和自动保存。连接器需要 Python 3.10 或更高版本。");
        OverlayUI::EndSection();
    }
    ImGui::TextWrapped("资源预留设置将在下次启动时生效。");
    if(OverlayUI::BeginSection("启动资源","system_resources"))
    {
        const auto integer=[](const char* label,int& value,int maximum){
            if(OverlayUI::InputIntRow(label,&value,1,64)){value=std::clamp(value,0,maximum);OverlayConfig_MarkDirty();}
        };
        integer("为系统预留的 CPU 核心数",config.cpuCoreReserveCount,std::max(0,static_cast<int>(std::thread::hardware_concurrency())-1));
        MEMORYSTATUSEX memory{};memory.dwLength=sizeof(memory);
        const int maximum=GlobalMemoryStatusEx(&memory)?static_cast<int>(memory.ullTotalPhys/(1024*1024)):1048576;
        integer("预留系统内存（MB）",config.systemMemoryReserveMB,maximum);
#ifdef USE_CUDA
        integer("预留显存（MB）",config.gpuMemoryReserveMB,65536);
        if(OverlayUI::CheckboxRow("GPU 独占模式",&config.enableGpuExclusiveMode))OverlayConfig_MarkDirty();
#endif
        ImGui::TextDisabled("设为 0 可关闭相应的资源预留。");OverlayUI::EndSection();
    }
}
