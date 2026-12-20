#pragma once
#include <atomic>
#include <cmath>
#include <iomanip>
#include <locale>
#include <map>
#include <memory>
#include <sstream>
#include <string>
#include <tuple>

namespace AimKeys {
using Id=std::tuple<int,int,int>; // workflow, node, node kind
using Values=std::map<std::string,double>;
using Profile=std::map<Id,Values>;
using Snapshot=std::shared_ptr<const Profile>;
using Profiles=std::map<std::string,Snapshot>;
// One publication for both activation and priority. Native-only triggers use
// common settings. Embedders without the listener still supply the legacy flag.
constexpr int Legacy=-3, Released=-2, Device=-1;
inline std::atomic<int> pressedRow{Legacy};

inline Snapshot lookup(const Profiles& profiles,const std::string& key){
    const auto it=profiles.find(key);
    return it==profiles.end()?nullptr:it->second;
}
inline std::string encode(const Profile& profile){
    std::ostringstream out;
    out.imbue(std::locale::classic());
    out<<std::setprecision(17);
    for(const auto& [id,values]:profile)
        for(const auto& [key,value]:values)
            out<<std::get<0>(id)<<' '<<std::get<1>(id)<<' '<<std::get<2>(id)<<' '<<key<<' '<<value<<' ';
    return out.str();
}
inline Snapshot decode(const std::string& text){
    if(text.empty()||text.size()>1024*1024)return {};
    std::istringstream in(text);
    in.imbue(std::locale::classic());
    Profile result;
    int graph,node,kind;std::string key;double value;
    while(in>>std::ws&&!in.eof()){
        if(!(in>>graph>>node>>kind>>key>>value)||graph<=0||node<=0||kind<0||
            key.size()>128||key.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789_")!=std::string::npos||
            !std::isfinite(value))return {};
        result[{graph,node,kind}][key]=value;
    }
    return result.empty()?nullptr:std::make_shared<const Profile>(std::move(result));
}
}
