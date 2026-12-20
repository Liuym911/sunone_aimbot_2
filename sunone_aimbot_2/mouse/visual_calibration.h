#pragma once
#include <algorithm>
#include <array>
#include <cmath>
#include <cstdio>
#include <cstdint>
#include <string>
#include <vector>

namespace VisualCalibration {
struct Frame {
    int w=0,h=0;
    double time=0;
    std::vector<std::uint8_t> gray;
    int sourceWidth=0,sourceHeight=0;
};
struct Match { bool valid=false; double shift=0; int votes=0,matched=0,textured=0; };
inline double median(std::vector<double> v) {
    if(v.empty()) return 0;
    std::sort(v.begin(),v.end());
    return (v[v.size()/2]+v[(v.size()-1)/2])*0.5;
}

// Match textured patches along the commanded axis. Reject ambiguous patterns,
// local motion and poor frame agreement instead of inferring motion from time.
inline Match measure(const Frame& a,const Frame& b,bool vertical) {
    if(a.w!=b.w||a.h!=b.h||a.w<96||a.h<96||
        a.gray.size()!=size_t(a.w)*a.h||a.gray.size()!=b.gray.size()) return {};
    const int limit=std::min(48,std::min(a.w,a.h)/4);
    const int margin=limit+7,step=vertical?a.w:1;
    std::vector<double> shifts;
    int textured=0;
    for(int j=0;j<4;++j) for(int i=0;i<5;++i) {
        int x=margin+i*(a.w-2*margin)/4,y=margin+j*(a.h-2*margin)/3;
        const int pos=y*a.w+x;
        int contrast=0;
        for(int v=-5;v<=5;++v) for(int u=-5;u<=5;++u) {
            int k=pos+v*a.w+u;
            contrast+=std::abs(int(a.gray[k])-a.gray[k+step]);
        }
        if(contrast<121*2) continue;
        ++textured;
        std::array<int,97> errors{};
        int best=0,bestError=100000;
        for(int d=-limit;d<=limit;++d) {
            int error=0;
            for(int v=-5;v<=5;++v) for(int u=-5;u<=5;++u) {
                int k=pos+v*a.w+u;
                error+=std::abs(int(a.gray[k])-b.gray[k+d*step]);
            }
            errors[d+limit]=error;
            if(error<bestError){bestError=error;best=d;}
        }
        if(std::abs(best)==limit||bestError>121*20) continue;
        int runner=100000;
        for(int d=-limit;d<=limit;++d)
            if(std::abs(d-best)>2) runner=std::min(runner,errors[d+limit]);
        if(runner<bestError*1.35+121) continue;
        const int l=errors[best+limit-1],r=errors[best+limit+1];
        shifts.push_back(best+0.5*(l-r)/std::max(1,l+r-2*bestError));
    }
    double center=median(shifts);
    int n=0;
    for(double d:shifts) if(std::abs(d-center)<=1.25)++n;
    return {n>=5&&n*3>=int(shifts.size())*2,center,n,int(shifts.size()),textured};
}

struct Sample { int dx=0,dy=0; double pixels=0,ms=0; };
struct Report {
    std::vector<Sample> samples;
    double x=0,y=0,mean=0,low=0,high=0,jitter=0;
    std::string error;
    bool summarize() {
        error.clear();mean=high=jitter=0;low=1e9;
        error="采样数量不足或样本无效。";
        if(samples.size()!=12)return false;
        std::vector<double> axes[2];
        mean=high=jitter=0;low=1000;
        for(auto s:samples) {
            const int count=s.dx?s.dx:s.dy;
            if(!count||!std::isfinite(s.pixels)||!std::isfinite(s.ms)||s.ms<=0)return false;
            if(s.ms>300){error="响应超过 300 ms，请检查采集及设备延迟。";return false;}
            axes[s.dy!=0].push_back(s.pixels/count);
            mean+=s.ms;low=std::min(low,s.ms);high=std::max(high,s.ms);
        }
        mean/=samples.size();
        for(auto s:samples) jitter+=(s.ms-mean)*(s.ms-mean);
        jitter=std::sqrt(jitter/samples.size());
        for(int axis=0;axis<2;++axis) {
            if(axes[axis].size()!=6)return false;
            double m=median(axes[axis]);
            for(double v:axes[axis]){
                const std::string label=axis?"垂直":"水平";
                if(v*m<=0){error=label+"往返方向不一致。";return false;}
                if(std::abs(v-m)>std::abs(m)*0.22){error=label+"位移偏差超过 22%。";return false;}
            }
            (axis?y:x)=std::abs(m);
        }
        if(jitter>30){error="响应时间抖动 "+std::to_string(int(std::round(jitter)))+" ms，超过 30 ms。";return false;}
        error.clear();return true;
    }
};

inline std::string pixels(double v){
    char buf[48];std::snprintf(buf,sizeof buf,"%.2f px",v);return buf;
}
inline std::string matchIssue(const Match& m,bool vertical){
    const std::string axis=vertical?"垂直":"水平";
    if(m.textured<5)return axis+"纹理不足（"+std::to_string(m.textured)+"/20，至少 5）。请换细节更多的区域。";
    if(m.matched<5)return axis+"匹配不足（"+std::to_string(m.matched)+"/20）。可能有重复图案、遮挡或位移过大。";
    return axis+"位移不一致（"+std::to_string(m.votes)+"/"+std::to_string(m.matched)+"，需至少 5 票且占三分之二）。";
}
struct MoveTest {
    bool pending=false;
    double due=0;
    std::string message;
    template<class Move> void begin(double now,Move move){
        if(pending)return;
        pending=move(32);due=now+0.25;
        message=pending?"去程已发送，等待回程。":"去程发送失败，请检查设备。";
    }
    template<class Move> void tick(double now,bool safe,Move move){
        if(!pending)return;
        if(!safe||now>due+0.75){pending=false;message="测试中止，未发送回程指令。";return;}
        if(now<due)return;
        pending=false;
        message=move(-32)?"往返指令已发送，请目视确认移动。":"回程发送失败，请检查设备。";
    }
};

struct Session {
    enum Phase { Idle, Countdown, Quiet, Response, Retry, Success, Failed };
    static constexpr int maxRetries=3;
    Phase phase=Idle;
    Frame base;
    Report report;
    std::string message,feedback,stoppedAt;
    std::vector<std::string> retries;
    double start=0,sent=0,first=0,lastTime=0,settled=0,lastShift=0,resumeAt=0;
    int width=0,height=0,counts=24,offsetX=0,offsetY=0;
    bool running()const{return phase==Countdown||phase==Quiet||phase==Response||phase==Retry;}
    std::string stage()const{
        if(phase==Countdown)return "准备采集";
        if(phase==Retry)return "等待重试";
        if(phase==Success)return "测量完成";
        if(phase==Failed)return stoppedAt;
        if(phase==Idle)return "准备";
        const int n=int(report.samples.size());
        if(n>=12)return "校验样本";
        return std::string(n<6?"水平":"垂直")+"第 "+std::to_string(n%6/2+1)+" 组"+
            (n%2?"回程":"去程")+(phase==Quiet?" · 检查背景":" · 测量响应");
    }
    void fail(const std::string& reason){
        stoppedAt=stage();phase=Failed;message=reason;
    }
    void begin(double now,int amount){
        *this=Session{};start=now;counts=std::clamp(amount,4,64);phase=Countdown;
    }
    void retry(double now,std::string reason){
        if(retries.size()>=maxRetries){fail(reason+" 已用完 3 次重试。");return;}
        retries.push_back(stage()+"  "+reason);
        message=reason;phase=Retry;resumeAt=now+0.65;
        // Keep finished pairs only. Never reissue an outward move before its return.
        if(report.samples.size()==12)report=Report{};
        else if(report.samples.size()%2)report.samples.pop_back();
        base=Frame{};feedback.clear();
    }
    void watchdog(double now){
        if(!running())return;
        if(now-start>32){fail("校准总时长超过 32 秒。");return;}
        if(phase==Retry){
            if(now>resumeAt+1.2)retry(now,"重试时未收到新画面，请检查采集源。");
            return;
        }
        if(phase==Response&&now-sent>0.85){
            retry(now,feedback.empty()?"发送移动后 850 ms 内未收到有效新帧。":feedback);return;
        }
        if(now-start>5&&now-lastTime>1.0)retry(now,"超过 1 秒无新画面，请检查采集源或画面刷新。");
    }
    template<class Move> void observe(const Frame& f,Move move){
        if(!running()||f.time<start+4||f.time<=lastTime)return;
        if(width&&(f.w!=width||f.h!=height)){fail("采集尺寸发生变化。");return;}
        if(f.w<96||f.h<96||f.gray.size()!=size_t(f.w)*f.h){fail("采集图像无效或小于 96 × 96。");return;}
        if(phase==Retry||phase==Countdown){
            if(phase==Retry&&f.time<resumeAt)return;
            if(offsetX||offsetY){
                // A successful outward command may have lacked a usable image.
                // Balance it once, only on fresh frames with the same focus and device.
                const double t=move(-offsetX,-offsetY);
                if(t<=0){if(running())fail("重试前回程指令发送失败。");return;}
                offsetX=offsetY=0;resumeAt=t+0.30;lastTime=f.time;return;
            }
            phase=Quiet;lastTime=f.time;width=f.w;height=f.h;base=f;return;
        }
        const double gap=f.time-lastTime;
        lastTime=f.time;
        if(gap>0.200001){retry(f.time,"采集间隔 "+std::to_string(int(std::round(gap*1000)))+" ms，超过 200 ms。");return;}
        const int index=int(report.samples.size());
        const bool vertical=index>=6;
        const int amount=index%2?-counts:counts;
        if(phase==Quiet){
            if(f.time-base.time<0.12)return;
            for(bool axis:{false,true}){
                const auto rest=measure(base,f,axis);
                if(!rest.valid){retry(f.time,matchIssue(rest,axis));return;}
                if(std::abs(rest.shift)>1.0){
                    retry(f.time,std::string(axis?"垂直":"水平")+"背景漂移 "+pixels(rest.shift)+"，超过 1 px。");return;
                }
            }
            base=f;first=settled=lastShift=0;feedback.clear();
            const int dx=vertical?0:amount,dy=vertical?amount:0;
            sent=move(dx,dy);
            if(sent<=0){if(running())fail("移动指令发送失败，请检查设备连接。");return;}
            offsetX+=dx;offsetY+=dy;
            phase=Response;return;
        }
        if(f.time<=sent)return;
        const auto match=measure(base,f,vertical);
        if(!match.valid){settled=0;feedback=matchIssue(match,vertical);return;}
        if(!first&&std::abs(match.shift)>=0.85)first=f.time;
        if(!first||std::abs(match.shift)<1.75){
            settled=0;feedback="位移仅 "+pixels(match.shift)+"，需至少 1.75 px。请确认移动能改变视角。";return;
        }
        feedback="画面已移动，但位移未稳定。最近位移 "+pixels(match.shift)+"。";
        if(!settled||std::abs(match.shift-lastShift)>0.45){
            settled=f.time;lastShift=match.shift;return;
        }
        if(f.time-sent<0.15||f.time-settled<0.065)return;
        report.samples.push_back({vertical?0:amount,vertical?amount:0,match.shift,(first-sent)*1000});
        if(report.samples.size()==12){
            if(!report.summarize()){retry(f.time,report.error);return;}
            phase=Success;message="测量成功。尚未修改参数。";return;
        }
        base=f;phase=Quiet;
    }
};
}
