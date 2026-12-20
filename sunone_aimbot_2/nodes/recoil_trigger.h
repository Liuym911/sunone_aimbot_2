#pragma once
#include "node_graph.h"

namespace RecoilTrigger {
using namespace NodeGraph;
// Follow only the standard, unshared AND gate. Don't rewrite custom logic.
inline const Node* modeInput(const Graph& graph)
{
    if(graph.kind!=GraphKind::Recoil)return nullptr;
    using K=NodeKind;
    const Node* output=nullptr;
    for(const auto& n:graph.nodes)
        if(n.kind==K::RecoilOutput||n.kind==K::SharedRecoilOutput||n.kind==K::RecoilProfileOutput){
            if(output)return nullptr;
            output=&n;
        }
    if(!output)return nullptr;
    auto source=[&](const Node* node,int port)->const Node*{
        for(size_t depth=0;node&&depth<graph.nodes.size();++depth){
            const Link* incoming=nullptr;
            for(const auto& l:graph.links)if(l.toNode==node->id&&l.toPort==port)incoming=&l;
            if(!incoming||incoming->fromPort!=0)return nullptr;
            int uses=0;
            for(const auto& l:graph.links)if(l.fromNode==incoming->fromNode)++uses;
            if(uses!=1)return nullptr;
            node=nullptr;
            for(const auto& n:graph.nodes)if(n.id==incoming->fromNode)node=&n;
            if(!node||node->disabled||node->bypassed)return nullptr;
            if(node->kind!=K::RerouteBoolean)return node;
            port=0;
        }
        return nullptr;
    };
    auto pair=[&](const Node* gate,K other)->const Node*{
        if(!gate||gate->kind!=K::And)return nullptr;
        auto a=source(gate,0),b=source(gate,1);
        if(!a||!b)return nullptr;
        return a->kind==other?b:b->kind==other?a:nullptr;
    };
    auto mode=pair(pair(source(output,0),K::RecoilEnabled),K::ShootHeld);
    return mode&&(mode->kind==K::ZoomHeld||mode->kind==K::ControlActive)?mode:nullptr;
}
}
