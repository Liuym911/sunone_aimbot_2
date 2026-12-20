#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#define _WINSOCKAPI_
#include <winsock2.h>
#include <Windows.h>
#include <shellapi.h>
#include <algorithm>
#include <cstring>
#include "imgui/imgui.h"
#include "config.h"
#include "runtime/input_state.h"
#include "mouse/MouseInput.h"
#include "mouse/kmboxNetConnection.h"
extern std::unique_ptr<IMouseInput> activeMouseInputOwner;
#include "overlay/draw_settings.h"
#include "overlay/config_dirty.h"
#include "overlay/ui_sections.h"
#include "include/other_tools.h"
#include "kmbox_net/picture.h"
#include "../mouse/NetEndpoint.h"
#include "../mouse/FerrumSerial.h"

void draw_input_device()
{
    if (OverlayUI::BeginSection("输入方式", "mouse_section_input_method"))
    {
        const auto& input_methods = Config::inputMethods();
        std::vector<const char*> method_items;
        method_items.reserve(input_methods.size());
        for (const auto& item : input_methods)
        {
            if (item == "OFF") method_items.push_back("关闭鼠标输出");
            else if (item == "FERRUM") method_items.push_back("Ferrum（网络 · KMBox Net）");
            else if (item == "FERRUM_SERIAL") method_items.push_back("Ferrum（App 串口）");
            else if (item == "FERRUM_LEGACY") method_items.push_back("Ferrum（旧版直连串口）");
            else if (item == "CATBOX_NATIVE") method_items.push_back("CAT BOX（一代 CAT 原生网络）");
            else if (item == "CATBOX_KM_NET") method_items.push_back("CAT BOX（仅 KMBox Net 兼容模式）");
            else method_items.push_back(item.c_str());
        }

        int input_method_index = 0;
        for (size_t i = 0; i < input_methods.size(); ++i)
        {
            if (input_methods[i] == config.input_method)
            {
                input_method_index = static_cast<int>(i);
                break;
            }
        }

        if (OverlayUI::ComboRow("鼠标输入方式", &input_method_index, method_items.data(), static_cast<int>(method_items.size())))
        {
            std::string new_input_method = input_methods[input_method_index];

            if (new_input_method != config.input_method)
            {
                config.input_method = new_input_method;
                OverlayConfig_MarkDirty();
                input_method_changed.store(true);
            }
        }

        if (config.input_method == "OFF")
        {
            ImGui::TextWrapped("鼠标输出已关闭。请选择设备并检查连接。");
        }
        else if (config.input_method == "FERRUM_SERIAL" || config.input_method == "FERRUM_LEGACY")
        {
            const bool legacy = config.input_method == "FERRUM_LEGACY";
            auto& saved = legacy ? config.ferrum_legacy_port : config.ferrum_serial_port;
            static std::string lastMethod, lastPort;
            static char port[16]{};
            if (lastMethod != config.input_method || lastPort != saved)
            {
                lastMethod = config.input_method;
                lastPort = saved;
                strncpy_s(port, sizeof(port), saved.c_str(), _TRUNCATE);
            }
            ImGui::TextWrapped("%s", legacy ? "直连 CP210x 串口，设备重新上电后默认 115200。" :
                "请先启动 Ferrum App，填写应用提供的串口号，例如 COM5。");
            OverlayUI::InputTextRow("串口", port, sizeof(port));
            if (legacy)
            {
                if (ImGui::InputInt("波特率", &config.ferrum_legacy_baud, 0, 0))
                    OverlayConfig_MarkDirty();
            }
            if (port[0] == 'c') port[0] = 'C';
            if (port[1] == 'o') port[1] = 'O';
            if (port[2] == 'm') port[2] = 'M';
            const bool valid = ferrum::validPort(port) && (!legacy ||
                (config.ferrum_legacy_baud >= 9600 && config.ferrum_legacy_baud <= 3000000));
            ImGui::BeginDisabled(!valid);
            if (OverlayUI::ButtonRow("Ferrum", "保存并重连", "ferrum_serial_connect"))
            {
                saved = port;
                lastPort = saved;
                OverlayConfig_MarkDirty();
                input_method_changed.store(true);
            }
            ImGui::EndDisabled();
            bool ready;
            {
                std::lock_guard<std::mutex> lock(inputDevicesMutex);
                ready = activeMouseInputOwner && config.input_method == activeMouseInputOwner->name()
                    && activeMouseInputOwner->isOpen();
            }
            ImGui::TextUnformatted(ready ? "串口已连接，版本检查通过" : "串口未连接或版本未确认");
        }
        else if (config.input_method == "KMBOX_NET" || config.input_method == "FERRUM" ||
                 config.input_method == "CATBOX_KM_NET" || config.input_method == "CATBOX_NATIVE")
        {
            const bool ferrum = config.input_method == "FERRUM";
            const bool nativeCat = config.input_method == "CATBOX_NATIVE";
            const bool catbox = nativeCat || config.input_method == "CATBOX_KM_NET";
            if (ferrum) ImGui::TextWrapped("请填写 Ferrum App 的 Net API 参数。");
            if (nativeCat) ImGui::TextWrapped("一代盒子请选择 CAT 协议，填写设备显示的 IPv4、UDP 端口和 8 位 UUID。请关闭占用同一端口的软件。");
            else if (catbox) ImGui::TextWrapped("兼容模式仅供已切换到 KmNet 协议的盒子使用。");
            auto& target_ip = nativeCat ? config.cat_native_ip : ferrum ? config.ferrum_ip : catbox ? config.catbox_ip : config.kmbox_net_ip;
            auto& target_port = nativeCat ? config.cat_native_port : ferrum ? config.ferrum_port : catbox ? config.catbox_port : config.kmbox_net_port;
            auto& target_uuid = nativeCat ? config.cat_native_uuid : ferrum ? config.ferrum_uuid : catbox ? config.catbox_uuid : config.kmbox_net_uuid;
            static std::string last_method;
            static char ip[32] = "";
            static char port[8] = "";
            static char uuid[16] = "";
            static std::string last_ip;
            static std::string last_port;
            static std::string last_uuid;

            if (last_method != config.input_method || last_ip != target_ip || last_port != target_port || last_uuid != target_uuid)
            {
                last_method = config.input_method;
                strncpy(ip, target_ip.c_str(), sizeof(ip));
                strncpy(port, target_port.c_str(), sizeof(port));
                strncpy(uuid, target_uuid.c_str(), sizeof(uuid));
                ip[sizeof(ip) - 1] = '\0';
                port[sizeof(port) - 1] = '\0';
                uuid[sizeof(uuid) - 1] = '\0';
                last_ip = target_ip;
                last_port = target_port;
                last_uuid = target_uuid;
            }

            OverlayUI::InputTextRow("IP", ip, sizeof(ip));
            OverlayUI::InputTextRow("端口", port, sizeof(port));
            OverlayUI::InputTextRow("UUID", uuid, sizeof(uuid));

            const bool valid = validNetEndpoint(ip, port, uuid);
            if (!valid) ImGui::TextWrapped("请输入 IPv4 地址、1 到 65535 的端口和 8 位十六进制 UUID。");
            ImGui::BeginDisabled(!valid);
            if (OverlayUI::ButtonRow("网络设备", "保存并重连", "kmbox_net_save_reconnect"))
            {
                target_ip = ip;
                target_port = port;
                target_uuid = uuid;
                last_ip = target_ip;
                last_port = target_port;
                last_uuid = target_uuid;
                OverlayConfig_MarkDirty();
                input_method_changed.store(true);
            }

            ImGui::EndDisabled();

            bool kmboxNetConnected = false;
            {
                std::lock_guard<std::mutex> lock(inputDevicesMutex);
                kmboxNetConnected = activeMouseInputOwner && config.input_method == activeMouseInputOwner->name()
                    && activeMouseInputOwner->isOpen() && !input_method_changed.load();
            }

            if (kmboxNetConnected)
            {
                ImGui::TextColored(ImVec4(0, 255, 0, 255), "网络设备已连接");
            }
            else
            {
                ImGui::TextColored(ImVec4(255, 0, 0, 255), nativeCat ? "未连接，请检查 CAT 协议、端口占用及防火墙后重连" : "网络设备未连接");
            }

            if (!kmboxNetConnected)
                ImGui::BeginDisabled();

            if (!ferrum && !catbox && OverlayUI::ButtonRow("kmboxNet 设备", "重启设备", "kmbox_net_reboot"))
            {
                std::lock_guard<std::mutex> lock(inputDevicesMutex);
                KmboxNetConnection* device =
                    activeMouseInputOwner && config.input_method == activeMouseInputOwner->name()
                    ? activeMouseInputOwner->kmboxNet()
                    : nullptr;
                if (device && device->isOpen())
                    device->reboot();
            }

            if (!ferrum && !catbox && OverlayUI::ButtonRow("kmboxNet 图片", "更换图片", "kmbox_net_image"))
            {
                std::lock_guard<std::mutex> lock(inputDevicesMutex);
                KmboxNetConnection* device =
                    activeMouseInputOwner && config.input_method == activeMouseInputOwner->name()
                    ? activeMouseInputOwner->kmboxNet()
                    : nullptr;
                if (device && device->isOpen())
                {
                    device->lcdColor(0);
                    device->lcdPicture(gImage_128x160);
                }
            }

            if (!kmboxNetConnected)
                ImGui::EndDisabled();
        }
        OverlayUI::EndSection();
    }

}
