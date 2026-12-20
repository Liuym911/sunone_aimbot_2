#include "mouse/output_timing.h"
#include <cassert>
#include <iostream>
int main(){
    using namespace MouseOutput;
    Carry r;
    int x=0,y=0;
    for(int i=0;i<10000;++i){
        x+=Carry::take(0.25,r.x);y+=Carry::take(-0.25,r.y);
        assert(std::abs(x-0.25*(i+1))<=0.5 && std::abs(y+0.25*(i+1))<=0.5);
    }
    assert(x==2500&&y==-2500);
    for(double d:{0.5,-0.5,0.49,-0.49}){
        r={};int first=Carry::take(d,r.x);
        for(int i=0;i<10;++i)assert(Carry::take(0,r.x)==0);
        assert(first+Carry::take(-d,r.x)==0);
    }
    for(int a=-30;a<=30;++a)for(int b=-30;b<=30;++b)
    for(double fps:{0.,30.,90.,120.,144.,240.,360.,500.}){
        if(a==0&&b==0)continue;
        auto t=Schedule::plan(a,b,fps);
        assert(t.parts>=1&&t.parts<=3);
        if(t.parts>1)assert(t.intervalUs>=2000 && t.intervalUs*t.parts<=6000);
        int u=0,v=0;
        for(int i=1;i<=t.parts;++i){
            int p=t.position(a,i),q=t.position(b,i);
            assert(p!=u||q!=v);u=p;v=q;
        }
        assert(u==a&&v==b);
    }
    std::cout<<"Output timing passed\n";
}
