#ifndef NOMINMAX
#define NOMINMAX
#endif
#define WIN32_LEAN_AND_MEAN
#include <winsock2.h>
#include <Windows.h>
#include "imgui/imgui.h"
#include "overlay/draw_settings.h"
#include "overlay/zh_cn.h"
#include "overlay/ui_sections.h"
#include "overlay/export_job.h"
#include "overlay/model_export_control.h"
#include <algorithm>
#include <atomic>
#include <chrono>
#include <cctype>
#include <filesystem>
#include <fstream>
#include <memory>
#include <string>
#include <thread>
#include <vector>
#ifdef USE_CUDA
#include "tensorrt/nvinf.h"
#include "tensorrt/trt_monitor.h"
#include "depth/depth_anything_trt.h"
#include "overlay/export_progress_panel.h"
#endif

namespace
{
ModelExport::Job exportJob;
std::atomic<bool> ownsBuilder{false};
void cancelExport()
{
    exportJob.cancel();
#ifdef USE_CUDA
    if(ownsBuilder.load())gTrtExportCancelRequested=true;
#endif
}
#ifdef USE_CUDA
std::string buildModel(const std::string& input,bool depth,bool rebuild,const TrtBuildOptions& options,const std::atomic<bool>& cancel)
{
    std::unique_lock<std::recursive_mutex> lock(gTrtBuildMutex,std::defer_lock);
    while(!lock.try_lock()){if(cancel.load())return {};std::this_thread::sleep_for(std::chrono::milliseconds(25));}
    if(cancel.load())return {};
    ownsBuilder=true;gTrtCancellationToken=&cancel;
    struct Finish{~Finish(){gTrtCancellationToken=nullptr;ownsBuilder=false;}} finish;
    const auto source=std::filesystem::u8path(input);
    if(depth)
    {
        auto output=source;output.replace_extension(".engine");std::error_code error;
        if(!rebuild&&std::filesystem::is_regular_file(output,error)&&std::filesystem::file_size(output,error)>0)return output.u8string();
        depth_anything::DepthAnythingTrt builder;std::string path;
        if(!builder.exportEngine(input,gLogger,&path))throw std::runtime_error(builder.lastError());
        return path;
    }
    const auto output=std::filesystem::u8path(trtEngineCachePath(input,options));std::error_code error;
    if(!rebuild&&std::filesystem::is_regular_file(output,error)&&std::filesystem::file_size(output,error)>0)return output.u8string();
    std::unique_ptr<nvinfer1::IRuntime> runtime(nvinfer1::createInferRuntime(gLogger));
    if(!runtime)throw std::runtime_error("无法创建 TensorRT 运行环境。");
    std::unique_ptr<nvinfer1::ICudaEngine> engine(buildEngineFromOnnx(input,gLogger,options,*runtime));
    if(cancel.load())return {};
    if(!engine)throw std::runtime_error("TensorRT 未生成引擎。");
    std::unique_ptr<nvinfer1::IHostMemory> plan(engine->serialize());if(!plan)throw std::runtime_error("引擎序列化失败。");
    auto temporary=output;temporary+=L".tmp";
    {
        std::ofstream file(temporary,std::ios::binary|std::ios::trunc);
        if(!file||!file.write(static_cast<const char*>(plan->data()),static_cast<std::streamsize>(plan->size())))throw std::runtime_error("无法写入引擎文件。");
    }
    if(cancel.load()){std::filesystem::remove(temporary,error);return {};}
    if(!MoveFileExW(temporary.c_str(),output.c_str(),MOVEFILE_REPLACE_EXISTING|MOVEFILE_WRITE_THROUGH))
    {std::filesystem::remove(temporary,error);throw std::runtime_error("未能完成引擎文件写入。");}
    return output.u8string();
}
#endif
struct ModelFile{std::string label,path;};
std::vector<ModelFile> onnxFiles(bool depth)
{
    std::vector<ModelFile> files;
    for(const char* directory:depth?std::vector<const char*>{"models","depth_models"}:std::vector<const char*>{"models"})
    {
        std::error_code error;
        for(std::filesystem::directory_iterator it(directory,error),end;!error&&it!=end;it.increment(error))
        {
            if(!it->is_regular_file(error))continue;
            auto extension=it->path().extension().u8string();std::transform(extension.begin(),extension.end(),extension.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
            if(extension==".onnx")files.push_back({it->path().generic_u8string(),std::filesystem::absolute(it->path(),error).u8string()});
        }
    }
    std::sort(files.begin(),files.end(),[](const auto& a,const auto& b){return a.label<b.label;});return files;
}
}
ModelExport::Result ModelExport::status(){return exportJob.snapshot();}
void ModelExport::cancel(){cancelExport();}
bool ModelExport::start(const std::string& input,bool depth,const Options& settings,std::string& error)
{
#ifndef USE_CUDA
    error="导出 TensorRT 引擎需要 CUDA 版。DML 和 CPU 节点可直接使用 ONNX。";return false;
#else
    std::error_code ec;const auto path=std::filesystem::u8path(input);auto extension=path.extension().u8string();
    std::transform(extension.begin(),extension.end(),extension.begin(),[](unsigned char c){return static_cast<char>(std::tolower(c));});
    if(extension!=".onnx"||!std::filesystem::is_regular_file(path,ec)){error="请选择已有的 ONNX 模型。";return false;}
    if(!depth&&(settings.resolution<32||settings.resolution>8192||settings.minimum<32||settings.maximum>8192||settings.minimum>settings.optimal||settings.optimal>settings.maximum))
    {error="尺寸范围为 32 至 8192，最小值 ≤ 最优值 ≤ 最大值。";return false;}
    const auto absolute=std::filesystem::absolute(path,ec).u8string();if(ec){error="无法解析模型路径。";return false;}
    TrtBuildOptions options;options.fixedInputSize=settings.fixed;options.enableFp16=settings.fp16;options.enableFp8=settings.fp8;
    options.inputWidth=options.inputHeight=settings.resolution;options.minProfileSize=settings.minimum;options.optProfileSize=settings.optimal;options.maxProfileSize=settings.maximum;
    if(!exportJob.start(absolute,[absolute,depth,settings,options](const auto& cancel){return buildModel(absolute,depth,settings.rebuild,options,cancel);}))
    {error="已有模型正在导出。请先查看进度或取消任务。";return false;}
    error.clear();return true;
#endif
}
void draw_model_export()
{
    static int type=0,lastType=-1;static std::vector<ModelFile> files;static std::string selected,error;
    static char customPath[1025]{};static bool fp16=true,fp8=false,fixed=false,rebuild=false;
    static int resolution=320,minimum=160,optimal=320,maximum=640;
    const auto result=exportJob.snapshot();const bool busy=result.state==ModelExport::State::Running;
    ImGui::TextUnformatted("模型导出");
    ImGui::PushTextWrapPos(0);ImGui::TextDisabled("将 ONNX 转换为 TensorRT 引擎，再到目标检测推理节点选择生成的引擎。");ImGui::PopTextWrapPos();
    if(OverlayUI::BeginSection("源模型","model_export_source"))
    {
        ImGui::BeginDisabled(busy);
        const char* types[]={"目标检测","深度"};OverlayUI::ComboRow("模型类型",&type,types,2);
        bool refresh=lastType!=type;
        if(ImGui::Button("刷新模型列表"))refresh=true;
        if(refresh){files=onnxFiles(type==1);lastType=type;}
        const auto row=OverlayUI::BeginSettingRow("ONNX 模型");
        std::string label="选择模型…";for(const auto& file:files)if(file.path==selected)label=file.label;
        if(ImGui::BeginCombo("##model",label.c_str()))
        {
            for(const auto& file:files)if(ImGui::Selectable(file.label.c_str(),selected==file.path)){selected=file.path;customPath[0]=0;error.clear();}
            if(files.empty())ImGui::TextDisabled("未找到 ONNX 模型。");ImGui::EndCombo();
        }
        OverlayUI::EndSettingRow(row);
        OverlayUI::InputTextRow("自定义 ONNX 路径",customPath,sizeof(customPath));
        if(type==0)
        {
            OverlayUI::CheckboxRow("FP16",&fp16);OverlayUI::CheckboxRow("FP8",&fp8);OverlayUI::CheckboxRow("固定输入尺寸",&fixed);
            if(fixed)OverlayUI::InputIntRow("输入尺寸",&resolution,32,64);
            else{OverlayUI::InputIntRow("最小尺寸",&minimum,32,64);OverlayUI::InputIntRow("最优尺寸",&optimal,32,64);OverlayUI::InputIntRow("最大尺寸",&maximum,32,64);}
        }
        OverlayUI::CheckboxRow("重新构建已有引擎",&rebuild);
        ImGui::EndDisabled();
#ifndef USE_CUDA
        ImGui::TextWrapped("导出 TensorRT 引擎需要 CUDA 版。DML 和 CPU 节点可直接使用 ONNX。");
        ImGui::BeginDisabled();
#else
        ImGui::BeginDisabled(busy);
#endif
        if(ImGui::Button("构建引擎"))
        {
#ifdef USE_CUDA
            ModelExport::Options options;options.fixed=fixed;options.fp16=fp16;options.fp8=fp8;options.rebuild=rebuild;options.resolution=resolution;options.minimum=minimum;options.optimal=optimal;options.maximum=maximum;
            ModelExport::start(customPath[0]?customPath:selected,type==1,options,error);
#endif
        }
        ImGui::EndDisabled();OverlayUI::EndSection();
    }
#ifdef USE_CUDA
    if(gIsTrtExporting.load())OverlayExportUI::DrawTensorRtExportPanel("all_model_export","导出 TensorRT 引擎","正在构建优化引擎",ownsBuilder.load()?result.input.c_str():nullptr,"取消导出",ownsBuilder.load()?cancelExport:nullptr);
    else if(busy){ImGui::TextUnformatted("等待当前构建任务完成…");if(ImGui::Button("取消排队的导出任务"))cancelExport();}
#endif
    if(!error.empty()){ImGui::PushTextWrapPos(0);ImGui::TextColored(ImVec4(1,0.4f,0.4f,1),"%s",error.c_str());ImGui::PopTextWrapPos();}
    if(result.state==ModelExport::State::Complete)
    {ImGui::TextUnformatted("引擎已就绪");ImGui::PushTextWrapPos(0);ImGui::TextUnformatted(result.output.c_str());ImGui::PopTextWrapPos();if(ImGui::Button("复制引擎路径"))ImGui::SetClipboardText(result.output.c_str());}
    else if(!result.message.empty()&&!busy){ImGui::PushTextWrapPos(0);ImGui::TextUnformatted(ZhCN::text(result.message.c_str()));ImGui::PopTextWrapPos();}
}
void ModelExport_Shutdown(){cancelExport();exportJob.shutdown();}
