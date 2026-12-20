#include "mouse/visual_calibration.h"
#include <stdexcept>
#include <random>
#include "nodes/calibration_profile.h"
#include <iostream>
using namespace VisualCalibration;
void check(bool ok){if(!ok)throw std::runtime_error("Calibration test failed");}
int main(){
    auto ws=NodeGraph::defaults();
    const Profile original=readProfile(ws,320);
    check(original.valid());
    std::string before,after,error;
    check(NodeGraph::serialize(ws,before,error));
    check(!changeProfile(ws,original,-1,0));
    check(changeProfile(ws,original,0.042,0.043));
    auto adjusted=readProfile(ws,320);
    check(adjusted.sensitivity==original.sensitivity&&adjusted.yaw==0.042&&adjusted.pitch==0.043);
    check(!changeProfile(ws,original,1,1));
    check(changeProfile(ws,adjusted,original.yaw,original.pitch));
    check(NodeGraph::serialize(ws,after,error)&&before==after);
    Frame f{160,160,0,std::vector<std::uint8_t>(160*160)};
    check(!measure(f,f,false).valid);
    std::mt19937 rng(12);
    for(auto& b:f.gray)b=std::uint8_t(rng());
    Session session;session.begin(1,24);
    int x=0,y=0,n=0;
    for(int i=0;i<600&&session.running();++i){
        Frame next=f;next.time=5+i*0.016;
        for(int j=0;j<f.h;++j)for(int k=0;k<f.w;++k)
            next.gray[j*f.w+k]=f.gray[(j+y+160)%160*160+(k+x+160)%160];
        session.watchdog(next.time);
        session.observe(next,[&](int dx,int dy){x+=dx/2;y+=dy/3;++n;return next.time+0.001;});
    }
    check(session.phase==Session::Success&&n==12&&x==0&&y==0);
    check(std::abs(session.report.x-0.5)<0.01&&std::abs(session.report.y-1.0/3)<0.01);
    check(std::abs(session.report.mean-15)<0.01);
    auto report=session.report;report.samples[0].pixels*=-1;check(!report.summarize());
    report=session.report;report.samples[2].ms=220;check(!report.summarize());
    check(report.error.find("抖动")!=std::string::npos);
    session.begin(1,24);
    for(int i=0;i<4;++i)session.watchdog(6.1+i*2);
    check(session.phase==Session::Failed&&session.retries.size()==3&&session.message.find("新画面")!=std::string::npos);
    auto send=[](int,int){return 5.18;};
    session.begin(1,24);f.time=5;session.observe(f,send);
    f.time=5.175;session.observe(f,send);check(session.phase==Session::Response);
    session.begin(1,24);f.time=5;session.observe(f,send);
    f.time=5.25;session.observe(f,send);check(session.phase==Session::Retry&&session.message.find("250 ms")!=std::string::npos);
    session.begin(1,24);f.time=5;session.observe(f,send);
    Frame shifted=f;shifted.time=5.14;
    for(size_t i=0;i<f.gray.size();++i)shifted.gray[i]=f.gray[(i+4)%f.gray.size()];
    session.observe(shifted,send);
    check(session.phase==Session::Retry&&session.message.find("漂移")!=std::string::npos);
    Frame blank=f;std::fill(blank.gray.begin(),blank.gray.end(),0);
    session.begin(1,24);n=0;
    for(int i=0;i<300&&session.running();++i){
        blank.time=5+i*0.016;session.watchdog(blank.time);
        session.observe(blank,[&](int,int){++n;return blank.time;});
    }
    check(n==0&&session.phase==Session::Failed&&session.retries.size()==3&&session.message.find("纹理不足")!=std::string::npos);
    session.begin(1,24);n=0;x=y=0;
    for(int i=0;i<1200&&session.running();++i){
        Frame next=f;next.time=5+i*0.016;
        // First outward movement has no visible response. Retry must balance it once.
        if(n>=2)for(int j=0;j<f.h;++j)for(int k=0;k<f.w;++k)
            next.gray[j*f.w+k]=f.gray[(j+y+160)%160*160+(k+x+160)%160];
        session.watchdog(next.time);
        session.observe(next,[&](int dx,int dy){
            if(n==1)check(dx==-24&&dy==0);
            x+=dx/2;y+=dy/3;++n;return next.time+0.001;
        });
    }
    check(session.phase==Session::Success&&session.retries.size()==1&&n==14&&x==0&&y==0);
    check(session.report.samples.size()==12&&session.retries.front().find("位移仅")!=std::string::npos);
    session.begin(1,24);n=0;
    for(int i=0;i<600&&session.running();++i){
        f.time=5+i*0.016;session.watchdog(f.time);
        session.observe(f,[&](int dx,int){check(dx==(n%2?-24:24));++n;return f.time;});
    }
    check(session.phase==Session::Failed&&n==7&&session.retries.size()==3);
    session.begin(1,24);n=0;
    for(int i=0;i<25;++i){
        f.time=5+i*0.016;session.observe(f,[&](int,int){++n;return 0.;});
    }
    check(n==1&&session.phase==Session::Failed&&session.retries.empty());
    MoveTest movement;std::vector<int> moves;
    auto record=[&](int dx){moves.push_back(dx);return true;};
    movement.begin(0,record);movement.begin(0.1,record);movement.tick(0.15,true,record);
    check(movement.pending&&moves.size()==1);
    movement.tick(0.26,true,record);movement.tick(0.27,true,record);
    check(!movement.pending&&moves==std::vector<int>({32,-32}));
    movement.begin(1,record);movement.tick(1.1,false,record);movement.tick(1.3,true,record);
    check(!movement.pending&&moves.size()==3);
    movement.begin(2,[](int){return false;});check(!movement.pending);
    std::cout<<"Calibration and movement tests passed\n";
}
