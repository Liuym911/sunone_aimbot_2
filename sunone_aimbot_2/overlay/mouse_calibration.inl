// Included once by overlay.cpp. Session and display state belong to the UI thread.
namespace VisualCalibration {
static Session test;
static Profile profile;
static Config snapshot{};
static std::uint64_t revision=0;
static int stepCounts=24;
static HWND subject=nullptr;
static NodeGraph::Preview preview;
static Match previewX,previewY;
static double previewAt=0;
static bool showPreview=false,applied=false;
static std::string reportPath,notice;
static double proposalX=0,proposalY=0;

static bool connected(const std::string& name) {
    std::lock_guard<std::mutex> lock(inputDevicesMutex);
    return name!="OFF"&&!input_method_changed.load()&&activeMouseInputOwner&&
        name==activeMouseInputOwner->name()&&activeMouseInputOwner->isOpen();
}
static bool unchanged() {
    return snapshot.sameInputDeviceSettings(config)&&snapshot.capture_method==config.capture_method&&
        snapshot.capture_target==config.capture_target&&snapshot.capture_window_title==config.capture_window_title&&
        snapshot.virtual_camera_name==config.virtual_camera_name&&snapshot.virtual_camera_width==config.virtual_camera_width&&
        snapshot.virtual_camera_heigth==config.virtual_camera_heigth&&snapshot.capture_fps==config.capture_fps&&
        snapshot.udp_ip==config.udp_ip&&snapshot.udp_port==config.udp_port&&
        snapshot.capture_monitor_device==config.capture_monitor_device&&snapshot.monitor_idx==config.monitor_idx&&
        snapshot.detection_resolution==config.detection_resolution&&NodeGraph::service().revision()==revision;
}
static std::string saveReport() {
    std::error_code ec;
    std::filesystem::create_directories("calibration_reports",ec);
    if(ec)return {};
    const auto stamp=std::chrono::duration_cast<std::chrono::milliseconds>(
        std::chrono::system_clock::now().time_since_epoch()).count();
    std::string filename="calibration_reports/"+snapshot.input_method+"-"+std::to_string(stamp)+".csv";
    std::ofstream stream(filename);
    stream<<"dx,dy,observed_pixels,first_response_ms\n";
    for(const auto& s:test.report.samples)stream<<s.dx<<','<<s.dy<<','<<s.pixels<<','<<s.ms<<'\n';
    stream<<"resolution,x_px_per_count,y_px_per_count,average_ms,min_ms,max_ms,jitter_ms,old_yaw,old_pitch,proposed_yaw,proposed_pitch\n"
        <<snapshot.detection_resolution<<','<<test.report.x<<','<<test.report.y<<','<<test.report.mean<<','
        <<test.report.low<<','<<test.report.high<<','<<test.report.jitter<<','<<profile.yaw<<','<<profile.pitch
        <<','<<proposalX<<','<<proposalY<<'\n';
    stream.close();
    return stream?filename:std::string{};
}
static bool stopRequested(){
    return shouldExit.load()||input_method_changed.load()||(GetAsyncKeyState(VK_ESCAPE)&0x8000)||
        (GetAsyncKeyState(VK_LBUTTON)&0x8000)||(GetAsyncKeyState(VK_RBUTTON)&0x8000);
}
// The main menu is hidden while measuring. Keep progress visible without taking focus.
static HWND progressWindow=nullptr;
static std::string lastProgress;
static void closeProgress(){
    if(progressWindow)DestroyWindow(progressWindow);
    progressWindow=nullptr;lastProgress.clear();
}
static void updateProgress(){
    std::string status=test.stage()+"    "+std::to_string(test.report.samples.size())+"/12    重试 "+
        std::to_string(test.retries.size())+"/3    Esc 停止";
    if(test.phase==Session::Countdown)
        status+="\r\n请切回测试窗口，剩余 "+std::to_string(std::max(0,int(std::ceil(test.start+4-seconds()))))+" 秒";
    else if(test.phase==Session::Retry)status+="\r\n"+test.message;
    else status+="\r\n请保持视角静止，测试会自动移动。";
    if(status==lastProgress)return;
    lastProgress=status;
    if(!progressWindow){
        MONITORINFO mi{};mi.cbSize=sizeof(mi);
        if(!GetMonitorInfoW(MonitorFromWindow(g_hwnd,MONITOR_DEFAULTTONEAREST),&mi))return;
        const int width=std::min(640,int(mi.rcWork.right-mi.rcWork.left)-32);
        progressWindow=CreateWindowExW(WS_EX_NOACTIVATE|WS_EX_TOPMOST|WS_EX_TOOLWINDOW|WS_EX_TRANSPARENT,
            L"STATIC",L"",WS_POPUP|WS_BORDER|SS_CENTER|SS_NOPREFIX,mi.rcWork.left+12,mi.rcWork.top+12,
            width,72,nullptr,nullptr,GetModuleHandleW(nullptr),nullptr);
        if(!progressWindow)return;
        SendMessageW(progressWindow,WM_SETFONT,reinterpret_cast<WPARAM>(GetStockObject(DEFAULT_GUI_FONT)),FALSE);
        ShowWindow(progressWindow,SW_SHOWNOACTIVATE);
    }
    const int len=MultiByteToWideChar(CP_UTF8,0,status.c_str(),-1,nullptr,0);
    if(len>0){
        std::wstring wide(len,L'\0');
        MultiByteToWideChar(CP_UTF8,0,status.c_str(),-1,wide.data(),len);
        SetWindowTextW(progressWindow,wide.c_str());
    }
}

static MoveTest movement;
static Config moveConfig{};
static IMouseInput* testDevice=nullptr;
// Caller holds configMutex. Never retain ownership or dereference a saved device pointer.
static bool sendTestMovement(int dx){
    std::lock_guard<std::mutex> lock(inputDevicesMutex);
    if(input_method_changed.load()||!activeMouseInputOwner||!activeMouseInputOwner->isOpen()||
       config.input_method!=activeMouseInputOwner->name()||config.input_method=="OFF")return false;
    if(dx>0)testDevice=activeMouseInputOwner.get();
    if(testDevice!=activeMouseInputOwner.get())return false;
    try{return activeMouseInputOwner->move(dx,0);}catch(...){return false;}
}
static void drawMoveTest(){
    ImGui::Separator();
    ImGui::TextWrapped("测试移动会通过当前设备向右发送 32 个单位，约 250 毫秒后向左返回。无需开启采集或推理。请观察设备所连接的屏幕。");
    const bool ready=!g_overlayPreview&&!sampling.load()&&connected(config.input_method);
    ImGui::BeginDisabled(!ready||movement.pending);
    if(ImGui::Button("测试移动")&&OverlayOwnsForegroundInput()){
        moveConfig=config;
        movement.begin(seconds(),sendTestMovement);
    }
    ImGui::EndDisabled();
    if(!ready)ImGui::TextDisabled("请先选择并连接设备。");
    else if(!OverlayOwnsForegroundInput())ImGui::TextDisabled("请先将菜单切到前台。");
    if(!movement.message.empty()&&moveConfig.sameInputDeviceSettings(config))
        ImGui::TextWrapped("%s",movement.message.c_str());
}
static void tickMoveTest(bool cancel){
    if(!movement.pending)return;
    std::lock_guard<std::mutex> lock(configMutex);
    const bool safe=!cancel&&!stopRequested()&&!sampling.load()&&g_overlayVisible&&
        OverlayOwnsForegroundInput()&&moveConfig.sameInputDeviceSettings(config);
    movement.tick(seconds(),safe,sendTestMovement);
}

static void tick(bool cancel) {
    if(!sampling.load())return;
    if(g_overlayVisible&&!subject&&test.phase==Session::Countdown)SetOverlayVisible(false);
    if(input_method_changed.load())test.fail("输入设备正在切换，已停止。");
    else if(cancel||stopRequested()||g_overlayVisible)test.fail("已中止测试，原配置未修改。");
    else if(!connected(snapshot.input_method))test.fail("输入设备已断开，请重新连接。");
    if(test.running()){
        std::lock_guard<std::mutex> lock(configMutex);
        if(!unchanged())test.fail("配置或设备发生变化，请重新测试。");
    }
    if(test.running()&&seconds()-test.start>=4){
        if(!subject)subject=GetForegroundWindow();
        if(!subject||subject==g_hwnd||GetForegroundWindow()!=subject)test.fail("前台窗口发生变化。");
    }
    auto frames=takeFrames();
    test.watchdog(seconds());
    for(const auto& f:frames){
        if(!test.running())break;
        if(f.time<test.start+4)continue;
        if(f.sourceWidth!=snapshot.detection_resolution||f.sourceHeight!=snapshot.detection_resolution){
            test.fail("实际画面尺寸与检测分辨率不一致，请检查采集设置。");break;
        }
        test.observe(f,[&](int dx,int dy)->double{
            std::lock_guard<std::mutex> lock(inputDevicesMutex);
            if(stopRequested()||!subject||GetForegroundWindow()!=subject){test.fail("前台已切换或用户中止。");return 0;}
            if(!activeMouseInputOwner||
                snapshot.input_method!=activeMouseInputOwner->name()||!activeMouseInputOwner->isOpen())return 0;
            const double time=seconds();
            if(time-f.time>0.15){test.fail("待发指令对应的画面已过期（超过 150 ms），已停止。");return 0;}
            try {return activeMouseInputOwner->move(dx,dy)?time:0.;}
            catch(const std::exception&){return 0;}
        });
    }
    if(test.running()){updateProgress();return;}
    closeProgress();
    if(test.phase==Session::Success){
        proposalX=test.report.x/profile.unit.x;proposalY=test.report.y/profile.unit.y;
        if(!(proposalX>0&&proposalY>0&&proposalX<=1000&&proposalY<=1000))
            test.fail("换算系数超出范围。");
        else reportPath=saveReport();
    }
    sampling.store(false);takeFrames();
    SetOverlayVisible(true);
}

static void showImage(){
    if(!showPreview||sampling.load())return;
    auto frames=takeFrames();
    if(!frames.empty()){
        const auto& f=frames.back();
        previewAt=f.time;
        previewX=measure(f,f,false);previewY=measure(f,f,true);
        auto image=std::make_shared<NodeGraph::PreviewImage>();
        image->width=f.w;image->height=f.h;image->rgba.resize(f.gray.size()*4);
        for(size_t i=0;i<f.gray.size();++i){
            auto p=image->rgba.data()+4*i;
            p[0]=p[1]=p[2]=f.gray[i];p[3]=255;
        }
        preview=image;
    }
    if(!preview||seconds()-previewAt>1.0){ImGui::TextDisabled("等待新的采集画面…");return;}
    ImGui::Text("纹理自检    水平 %d / 20    垂直 %d / 20",previewX.votes,previewY.votes);
    if(!previewX.valid||!previewY.valid)
        ImGui::TextWrapped("某一方向可用纹理点不足 5 个，请更换视角。");
    else ImGui::TextDisabled("单帧纹理可用，实际稳定性在测量时检查。");
    const auto texture=NodePreview::texture(-101,preview,g_pd3dDevice,g_pd3dDeviceContext);
    if(texture)ImGui::Image(texture,ImVec2(200,200));
    else ImGui::TextDisabled("等待采集画面…");
}

static void draw(){
    const bool online=connected(config.input_method);
    ImGui::Text("输入设备  %s    %s",config.input_method.c_str(),online?"已连接":"未连接");
    ImGui::Text("采集  %s    %d × %d    %d FPS",config.capture_method.c_str(),
        config.detection_resolution,config.detection_resolution,captureFps.load());
    ImGui::Separator();
    ImGui::TextWrapped("请在离线测试场景中对准静止、有纹理的墙面。开始后菜单隐藏，4 秒内切回测试窗口并松开鼠标。随后自动水平、垂直各往返 3 次。请勿移动鼠标，按 Esc 或菜单快捷键中止。");
    ImGui::TextWrapped("可恢复的失败最多自动重试 3 次。测试会实际移动视角，重试前可能自动回程。中断时可能停在当前位置。测量的是本机画面响应时间，包含采集延迟。");
    ImGui::TextWrapped("灵敏度沿用共享鼠标校准节点的值。不确定时可保留默认值 1。测试完成后可预览并选择是否应用。");
    ImGui::Checkbox("预览中心纹理（灰度）",&showPreview);
    showImage();
    ImGui::SetNextItemWidth(200);
    ImGui::SliderInt("单次移动量",&stepCounts,4,64,"%d",ImGuiSliderFlags_AlwaysClamp);
    if(g_overlayPreview)ImGui::TextDisabled("编辑器演示模式不能校准。");
    else if(!online)ImGui::TextDisabled("请先在“输入设备”选择并连接设备。");
    ImGui::BeginDisabled(g_overlayPreview||!online||sampling.load());
    if(ImGui::Button("开始自动校准")){
        profile=readProfile(NodeGraph::service().workspace(),config.detection_resolution);
        applied=false;reportPath.clear();notice.clear();test=Session{};
        if(!profile.valid())test.fail("请保留一个已启用、未接线且灵敏度和轴系数均大于零的共享鼠标校准节点。");
        else {
            snapshot=config;revision=NodeGraph::service().revision();subject=nullptr;
            takeFrames();test.begin(seconds(),stepCounts);editorInputCaptured.store(true);sampling.store(true);
        }
    }
    ImGui::EndDisabled();
    if(test.phase==Session::Idle)return;
    ImGui::SameLine();
    if(ImGui::Button("清除测试结果")&&!sampling.load()){test=Session{};preview.reset();return;}
    ImGui::Separator();
    const auto progress=test.stage()+"  "+std::to_string(test.report.samples.size())+"/12    已重试 "+std::to_string(test.retries.size())+"/3";
    ImGui::ProgressBar(float(test.report.samples.size())/12.0f,ImVec2(-1,0),progress.c_str());
    ImGui::TextWrapped("%s",test.message.c_str());
    if(test.phase==Session::Failed)ImGui::TextDisabled("未修改原参数。");
    for(size_t i=0;i<test.retries.size();++i)
        ImGui::TextWrapped("重试 %d  %s",int(i)+1,test.retries[i].c_str());
    if(test.phase!=Session::Success)return;
    auto& r=test.report;
    ImGui::Text("配置 %s   灵敏度 %.4f   有效样本 %d / 12",profile.name.c_str(),profile.sensitivity,int(r.samples.size()));
    ImGui::Text("水平 %.4f   垂直 %.4f  像素 / 输入单位",r.x,r.y);
    ImGui::Text("平均 %.1f ms   最低 %.1f ms   最高 %.1f ms   抖动 %.1f ms",r.mean,r.low,r.high,r.jitter);
    float delays[12]{};
    for(int i=0;i<12;++i)delays[i]=float(r.samples[i].ms);
    ImGui::PlotLines("响应延迟 (ms)",delays,12,0,nullptr,0,float(r.high+5),ImVec2(0,68));
    ImGui::Text("Yaw    %.6f  →  %.6f      Pitch    %.6f  →  %.6f",profile.yaw,proposalX,profile.pitch,proposalY);
    ImGui::TextWrapped("应用只更改共享节点的两个等效系数，影响所有引用它的工作流。灵敏度、视野和延迟补偿保持不变。更改游戏设置或采集尺寸后请重新测量。");
    if(!reportPath.empty())ImGui::TextWrapped("报告  %s",reportPath.c_str());
    else ImGui::TextDisabled("报告写入失败，请检查目录权限。");
    const bool current=online&&unchanged();
    if(!current)ImGui::TextWrapped("设备、工作流或采集参数已变更，请重新测试。");
    ImGui::BeginDisabled(!current);
    if(ImGui::Button(applied?"恢复应用前的参数":"应用校准结果")){
        auto expected=profile;
        if(applied){expected.yaw=proposalX;expected.pitch=proposalY;}
        if(NodeEditor_ApplyCalibration(expected,applied?profile.yaw:proposalX,applied?profile.pitch:proposalY,revision,notice)){
            applied=!applied;revision=NodeGraph::service().revision();
            test.message=applied?"校准结果已应用并保存。":"已恢复原参数。";notice.clear();
        }
    }
    ImGui::EndDisabled();
    if(!notice.empty())ImGui::TextWrapped("%s",notice.c_str());
}
}
