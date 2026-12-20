// No hardware needed. All traffic stays on the loopback interface.
#define CATBOX_LOOPBACK_TEST
#define NOMINMAX
#include "mouse/CatBoxNative.h"
#include <iostream>
#include <stdexcept>
using namespace CatBoxV1;
static void check(bool ok){if(!ok)throw std::runtime_error("CAT protocol test failed");}

int main(){
#ifdef _WIN32
    WSADATA wsa{};check(WSAStartup(MAKEWORD(2,2),&wsa)==0);
#endif
    Cipher c;check(c.init("ABCDEF01"));
    // Gen 1 SDK example encoder, test UUID abcdef01, zero IV and move(-1,2).
    Packet fixture{0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,0,
        0x65,0x6d,0xdd,0x24,0xdf,0x0d,0x6c,0xeb,0x3b,0x5b,0xb0,0xd8,0xda,0x1c,0xa4,0x34};
    Payload plain{};
    check(c.open(fixture,plain)==7&&plain[0]==8&&word(&plain[3])==65535&&word(&plain[5])==2);
    check(!Input("127.0.0.1","0","bad").isOpen());
    Socket server=socket(AF_INET,SOCK_DGRAM,IPPROTO_UDP);
    sockaddr_in local{};local.sin_family=AF_INET;local.sin_addr.s_addr=htonl(INADDR_LOOPBACK);
    Length len=sizeof(local);
    check(::bind(server,reinterpret_cast<sockaddr*>(&local),len)==0);
    check(getsockname(server,reinterpret_cast<sockaddr*>(&local),&len)==0);
    const auto port=std::to_string(ntohs(local.sin_port));
    std::thread sim([&]{
        for(int i=0;i<7;i++){
            sockaddr_in from{};Length size=sizeof(from);
            Packet packet;Payload p{};
            check(readable(server,2000));
            check(recvfrom(server,reinterpret_cast<char*>(packet.data()),32,0,reinterpret_cast<sockaddr*>(&from),&size)==32);
            check(c.open(packet,p)==7);
            const int expected[]={1,2,8,3,3,8,1};
            check(p[0]==expected[i]);
            if(i==2)check(word(&p[3])==65535&&word(&p[5])==2);
            if(i==3||i==4)check(word(&p[1])==0x110&&word(&p[3])==unsigned(i==3));
            if(i==5)continue; // Lost ACK must stop the device without repeating movement.
            if(i==6)p[0]=2; // Wrong handshake response.
            auto sendPacket=[&](Payload payload,int n){
                check(c.seal(packet,payload,n));
                check(sendto(server,reinterpret_cast<char*>(packet.data()),32,0,reinterpret_cast<sockaddr*>(&from),size)==32);
            };
            sendPacket(p,7);
            if(i==1){
                from.sin_port=htons(static_cast<uint16_t>(word(&p[1])));
                Payload event{};put(event.data(),0x111);put(&event[2],1);sendPacket(event,15);
            }
        }
    });
    {
        Input client("127.0.0.1",port,"abcdef01");
        check(client.isOpen());
        for(int i=0;i<100&&!client.zoomingActive();++i)std::this_thread::sleep_for(std::chrono::milliseconds(5));
        check(client.keyPressed("RightMouseButton")&&!client.shootingActive());
        check(!client.move(40000,0)&&client.move(-1,2)&&client.leftDown()&&client.leftUp());
        check(!client.move(1,1)&&!client.isOpen()&&!client.zoomingActive());
    }
    check(!Input("127.0.0.1",port,"abcdef01").isOpen());
    sim.join();dispose(server);
#ifdef _WIN32
    WSACleanup();
#endif
    std::cout<<"CAT BOX Gen 1 test passed\n";
}
