#pragma once
#include "nodes/node_graph.h"
#include <cmath>
namespace VisualCalibration {
struct Profile {
    int graph=-1,id=0;
    std::string name;
    double yaw=0,pitch=0,sensitivity=0;
    NodeGraph::Point unit;
    bool valid()const {return graph>=0&&unit.x>0&&unit.y>0&&yaw>0&&pitch>0;}
};
inline Profile readProfile(const NodeGraph::Workspace& ws,int resolution) {
    using namespace NodeGraph;
    Profile result;
    if(resolution<=0)return {};
    for(size_t i=0;i<ws.graphs.size();++i){
        const auto& g=ws.graphs[i];
        if(!g.active||!g.enabled||g.kind==GraphKind::Vision)continue;
        for(const auto& n:g.nodes){
            if(n.kind!=NodeKind::MouseProfile||n.disabled||n.bypassed)continue;
            if(result.graph>=0)return {}; // ambiguous selection
            for(const auto& link:g.links)if(link.toNode==n.id)return {};
            result.graph=int(i);result.id=n.id;result.name=textParameter(n,"name");
            result.yaw=parameter(n,"yaw");result.pitch=parameter(n,"pitch");
            result.sensitivity=parameter(n,"sens");
            if(result.sensitivity<=0)return {};
            Node unit=n;unit.parameters["yaw"]=unit.parameters["pitch"]=1;
            result.unit=mousePixelCalibration(unit,{double(resolution),double(resolution)});
        }
    }
    return result;
}
inline bool changeProfile(NodeGraph::Workspace& ws,const Profile& original,double yaw,double pitch) {
    if(!original.valid()||size_t(original.graph)>=ws.graphs.size()||
       !(yaw>0&&yaw<=1000&&pitch>0&&pitch<=1000))return false;
    for(auto& n:ws.graphs[original.graph].nodes){
        if(n.id!=original.id||n.kind!=NodeGraph::NodeKind::MouseProfile)continue;
        if(NodeGraph::parameter(n,"yaw")!=original.yaw||NodeGraph::parameter(n,"pitch")!=original.pitch)return false;
        n.parameters["yaw"]=yaw;n.parameters["pitch"]=pitch;
        return true;
    }
    return false;
}
}
