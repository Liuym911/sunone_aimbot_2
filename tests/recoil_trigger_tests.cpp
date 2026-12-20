#include "nodes/recoil_trigger.h"
#include <cassert>
#include <iostream>
using namespace NodeGraph;
int main(){
    auto w=defaults();
    auto& g=w.graphs[2];
    auto mode=RecoilTrigger::modeInput(g);
    assert(mode&&mode->kind==NodeKind::ZoomHeld);
    const int id=mode->id;
    for(auto& n:g.nodes){
        if(n.kind==NodeKind::RecoilEnabled)n.parameters["enabled"]=1;
        if(n.kind==NodeKind::RecoilStrength)n.parameters["strength"]=1;
    }
    Service service;std::string error,text;
    for(bool active:{false,true,false}){
        for(auto& n:g.nodes)if(n.id==id)n.kind=active?NodeKind::ControlActive:NodeKind::ZoomHeld;
        Workspace copy;
        assert(serialize(w,text,error)&&deserialize(text,copy,error));
        const auto* restored=RecoilTrigger::modeInput(copy.graphs[2]);
        assert(restored&&restored->id==id&&restored->kind==(active?NodeKind::ControlActive:NodeKind::ZoomHeld));
        assert(service.publish(copy,error));
        for(int mask=0;mask<16;++mask){
            Context c;c.shootHeld=mask&1;c.zoomHeld=mask&2;c.controlActive=mask&4;c.inputCaptured=mask&8;
            const auto result=service.evaluate(c);
            assert(result.valid&&result.recoil==(!c.inputCaptured&&c.shootHeld&&(active?c.controlActive:c.zoomHeld)));
        }
    }
    g.links.push_back({id,0,99,0});
    assert(!RecoilTrigger::modeInput(g));
    std::cout<<"Recoil mode tests passed\n";
}
