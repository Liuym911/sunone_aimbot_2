#pragma once
#include "mouse/visual_calibration.h"
#include <atomic>
#include <chrono>
#include <deque>
#include <mutex>
#include <opencv2/imgproc.hpp>

namespace VisualCalibration {
using Time = std::chrono::steady_clock;
inline double seconds(Time::time_point t=Time::now()){
    return std::chrono::duration<double>(t.time_since_epoch()).count();
}
// Only requested by the calibration page or its short measurement session.
inline std::atomic<bool> sampling{false};
inline std::atomic<bool> previewing{false};
inline std::mutex frameLock;
inline std::deque<Frame> pending;
inline double lastPreview=0;
inline bool wantsFrame(){
    return sampling.load() || (previewing.load() && seconds()-lastPreview>=0.10);
}
inline void submit(const cv::Mat& src,Time::time_point timestamp){
    if(src.empty()||src.depth()!=CV_8U||src.cols>8192||src.rows>8192)return;
    lastPreview=seconds();
    Frame f;
    f.time=seconds(timestamp);
    f.w=std::min(src.cols,320);f.h=std::min(src.rows,320);
    f.sourceWidth=src.cols;f.sourceHeight=src.rows;
    auto patch=src(cv::Rect((src.cols-f.w)/2,(src.rows-f.h)/2,f.w,f.h));
    f.gray.resize(size_t(f.w)*f.h);
    cv::Mat gray(f.h,f.w,CV_8UC1,f.gray.data());
    if(src.channels()==1)patch.copyTo(gray);
    else if(src.channels()==3||src.channels()==4)cv::cvtColor(patch,gray,cv::COLOR_BGR2GRAY);
    else return;
    std::lock_guard<std::mutex> lock(frameLock);
    if(pending.size()>=12)pending.pop_front();
    pending.push_back(std::move(f));
}
inline std::deque<Frame> takeFrames(){
    std::deque<Frame> result;
    std::lock_guard<std::mutex> lock(frameLock);
    result.swap(pending);
    return result;
}
}
