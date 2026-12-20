#pragma once
#include <algorithm>
#include <cmath>

namespace MouseOutput {
struct Carry {
    double x=0,y=0;
    static int take(double delta,double& remainder) {
        // Round ties toward +infinity so a zero input cannot oscillate at +/-0.5.
        const double sum=std::clamp(delta+remainder,-32767.0,32767.0);
        const int whole=static_cast<int>(std::floor(sum+0.5));
        remainder=sum-whole;
        return whole;
    }
};
struct Schedule {
    int parts=1, intervalUs=0;
    static Schedule plan(int x,int y,double fps) {
        if(!std::isfinite(fps)||fps<1)return {};
        // Budget at most 6 ms. Never synthesize additional samples above 500 Hz.
        const int budget=int(std::min(6000.0,1000000.0/fps));
        const int n=std::min({3,budget/2000,std::max(std::abs(x),std::abs(y))});
        if(n<2)return {};
        return {n,budget/n};
    }
    int position(int total,int part)const {
        return int(std::lround(double(total)*part/parts));
    }
};
}
