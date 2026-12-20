#pragma once
// CAT BOX Gen 1. Wire format from https://catbox.love/sites/cat-box/cat-box-protocol.rar
#include "MouseInput.h"
#include "NetEndpoint.h"
#include <array>
#include <atomic>
#include <chrono>
#include <cstdint>
#include <cstring>
#include <mutex>
#include <thread>
#ifdef _WIN32
#include <winsock2.h>
#include <ws2tcpip.h>
#include <windows.h>
#include <bcrypt.h>
#pragma comment(lib,"bcrypt.lib")
#pragma comment(lib,"ws2_32.lib")
#else
// Local interoperability tests on macOS.
#include <CommonCrypto/CommonCryptor.h>
#include <arpa/inet.h>
#include <unistd.h>
#include <cstdlib>
#endif

namespace CatBoxV1 {
using Byte=unsigned char;
using Packet=std::array<Byte,32>;
using Payload=std::array<Byte,16>;
inline unsigned word(const Byte* p){return p[0]|(unsigned(p[1])<<8);}
inline void put(Byte* p,int n){auto v=static_cast<uint16_t>(n);p[0]=Byte(v);p[1]=Byte(v>>8);}

class Cipher {
#ifdef _WIN32
    BCRYPT_ALG_HANDLE provider=nullptr;
    BCRYPT_KEY_HANDLE key=nullptr;
#else
    Payload key{};
#endif
public:
    Cipher()=default;
    Cipher(const Cipher&)=delete;
    Cipher& operator=(const Cipher&)=delete;
    ~Cipher(){
#ifdef _WIN32
        if(key)BCryptDestroyKey(key);
        if(provider)BCryptCloseAlgorithmProvider(provider,0);
#endif
    }
    bool init(const std::string& id){
        if(id.size()!=8||id.find_first_not_of("0123456789ABCDEFabcdef")!=std::string::npos)return false;
        Payload bytes;bytes.fill('0');
        for(size_t i=0;i<8;i++)bytes[i]=Byte(id[i]>='A'&&id[i]<='F'?id[i]+32:id[i]);
#ifdef _WIN32
        if(BCryptOpenAlgorithmProvider(&provider,BCRYPT_AES_ALGORITHM,nullptr,0)<0)return false;
        wchar_t mode[]=BCRYPT_CHAIN_MODE_CBC;
        if(BCryptSetProperty(provider,BCRYPT_CHAINING_MODE,reinterpret_cast<PUCHAR>(mode),sizeof(mode),0)<0)return false;
        return BCryptGenerateSymmetricKey(provider,&key,nullptr,0,bytes.data(),16,0)>=0;
#else
        key=bytes;return true;
#endif
    }
    bool seal(Packet& packet,Payload data,unsigned size=7){
        if(size>=16)return false;
#ifdef _WIN32
        if(BCryptGenRandom(nullptr,packet.data(),16,BCRYPT_USE_SYSTEM_PREFERRED_RNG)<0)return false;
        Payload iv;std::memcpy(iv.data(),packet.data(),16);
        ULONG n=0;
        return BCryptEncrypt(key,data.data(),size,nullptr,iv.data(),16,packet.data()+16,16,&n,BCRYPT_BLOCK_PADDING)>=0&&n==16;
#else
        arc4random_buf(packet.data(),16);
        size_t n=0;
        return CCCrypt(kCCEncrypt,kCCAlgorithmAES,kCCOptionPKCS7Padding,key.data(),16,packet.data(),data.data(),size,packet.data()+16,16,&n)==0&&n==16;
#endif
    }
    size_t open(Packet packet,Payload& data){
#ifdef _WIN32
        ULONG n=0;
        if(BCryptDecrypt(key,packet.data()+16,16,nullptr,packet.data(),16,data.data(),16,&n,BCRYPT_BLOCK_PADDING)<0)return 0;
#else
        size_t n=0;
        if(CCCrypt(kCCDecrypt,kCCAlgorithmAES,kCCOptionPKCS7Padding,key.data(),16,packet.data(),packet.data()+16,16,data.data(),16,&n)!=0)return 0;
#endif
        return n;
    }
};

#ifdef _WIN32
using Socket=SOCKET;
using Length=int;
constexpr Socket invalid=INVALID_SOCKET;
inline void dispose(Socket s){if(s!=invalid)closesocket(s);}
#else
using Socket=int;
using Length=socklen_t;
constexpr Socket invalid=-1;
inline void dispose(Socket s){if(s!=invalid)::close(s);}
#endif
inline bool readable(Socket s,int ms){
    fd_set set;FD_ZERO(&set);FD_SET(s,&set);
    timeval timeout{ms/1000,(ms%1000)*1000};
#ifdef _WIN32
    return select(0,&set,nullptr,nullptr,&timeout)>0;
#else
    return select(s+1,&set,nullptr,nullptr,&timeout)>0;
#endif
}
class Input final: public IMouseInput {
    Socket control=invalid,events=invalid;
    Cipher tx,rx;
    sockaddr_in remote{};
    std::mutex commands;
    std::atomic<bool> ready{false};
    std::atomic<unsigned> buttons{0};
    std::thread worker;
    bool started=false,held=false;

    bool exchange(Byte code,int option,int x,int y,int timeout){
        Payload p{};p[0]=code;put(&p[1],option);put(&p[3],x);put(&p[5],y);
        Packet wire{};
        if(!tx.seal(wire,p))return false;
        if(send(control,reinterpret_cast<const char*>(wire.data()),32,0)!=32)return false;
        if(!readable(control,timeout))return false;
        char reply[33];
        if(recv(control,reply,sizeof(reply),0)!=32)return false;
        std::memcpy(wire.data(),reply,32);
        return tx.open(wire,p)>=7&&p[0]==code;
    }
    void listenButtons(){
        while(ready.load()){
            if(!readable(events,25))continue;
            sockaddr_in src{};Length len=sizeof(src);
            char buf[33];
            if(recvfrom(events,buf,sizeof(buf),0,reinterpret_cast<sockaddr*>(&src),&len)!=32||
               src.sin_addr.s_addr!=remote.sin_addr.s_addr)continue;
            Packet packet;std::memcpy(packet.data(),buf,32);
            Payload data{};
            if(rx.open(packet,data)!=15)continue;
            const unsigned code=word(data.data()),value=word(data.data()+2);
            if(code<0x110||code>0x114||value>1)continue;
            const unsigned bit=1u<<(code-0x110);
            if(value)buttons.fetch_or(bit);else buttons.fetch_and(~bit);
        }
    }
    void release(){
        if(held){exchange(3,0x110,0,0,80);held=false;}
    }
    bool command(Byte code,int x,int y){
        std::lock_guard<std::mutex> lock(commands);
        if(!ready.load())return false;
        if(code==3&&x)held=true;
        if(!exchange(code,code==3?0x110:0,x,y,300)){
            ready.store(false);release();return false;
        }
        if(code==3&&!x)held=false;
        return true;
    }
public:
    Input(const std::string& ip,const std::string& port,const std::string& id){
        if(!validNetEndpoint(ip,port,id)||!tx.init(id)||!rx.init(id))return;
#ifdef _WIN32
        WSADATA wsa{};
        if(WSAStartup(MAKEWORD(2,2),&wsa)!=0)return;
#endif
        started=true;
        remote.sin_family=AF_INET;remote.sin_port=htons(static_cast<uint16_t>(std::stoi(port)));
        if(inet_pton(AF_INET,ip.c_str(),&remote.sin_addr)!=1)return;
        control=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
        events=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
        if(control==invalid||events==invalid)return;
        sockaddr_in local{};local.sin_family=AF_INET;local.sin_port=remote.sin_port;
#ifdef CATBOX_LOOPBACK_TEST
        local.sin_port=0; // Simulator and client share one host.
#endif
        auto addr=reinterpret_cast<sockaddr*>(&local);
        if(::bind(control,addr,sizeof(local))!=0||
           ::connect(control,reinterpret_cast<sockaddr*>(&remote),sizeof(remote))!=0)return;
        sockaddr_in route{};
        Length len=sizeof(route);
        if(getsockname(control,reinterpret_cast<sockaddr*>(&route),&len)!=0||
           (route.sin_addr.s_addr==remote.sin_addr.s_addr&&route.sin_port==remote.sin_port))return;
        local.sin_addr=route.sin_addr;
        local.sin_port=0;
        len=sizeof(local);
        if(::bind(events,addr,len)!=0||getsockname(events,addr,&len)!=0)return;
#ifdef _WIN32
        u_long nonblocking=1;
        if(ioctlsocket(control,FIONBIO,&nonblocking)||ioctlsocket(events,FIONBIO,&nonblocking))return;
#endif
        if(!exchange(1,0,0,0,800)||!exchange(2,ntohs(local.sin_port),0,0,800))return;
        ready.store(true);
        try{worker=std::thread(&Input::listenButtons,this);}
        catch(...){ready.store(false);}
    }
    ~Input() override{
        ready.store(false);
        if(worker.joinable())worker.join();
        release();dispose(events);dispose(control);
#ifdef _WIN32
        if(started)WSACleanup();
#endif
    }
    const char* name()const override{return "CATBOX_NATIVE";}
    bool isOpen()const override{return ready.load();}
    bool move(int x,int y)override{
        if(x<-32768||x>32767||y<-32768||y>32767)return false;
        return command(8,x,y);
    }
    bool leftDown()override{return command(3,1,0);}
    bool leftUp()override{return command(3,0,0);}
    bool hasPhysicalButtonState()const override{return isOpen();}
    bool keyPressed(const std::string& name) override{
        static const char* names[]={"LeftMouseButton","RightMouseButton","MiddleMouseButton","X1MouseButton","X2MouseButton"};
        for(unsigned i=0;i<5;++i)if(name==names[i])return isOpen()&&(buttons.load()&(1u<<i));
        return false;
    }
    bool aimingActive()const override{return isOpen()&&(buttons.load()&16);}
    bool shootingActive()const override{return isOpen()&&(buttons.load()&1);}
    bool zoomingActive()const override{return isOpen()&&(buttons.load()&2);}
};
}
