// This test uses local synthetic placements on CI. A developer can also
// pass their own Play directory for the retail integration test.
#include "../Core/EPStage.cpp"
#include <cassert>
#include <iostream>

using namespace ep;
static int play(void *ptr,bool swap,bool active) {
    ep_stage_reset(ptr);
    EPStageState state=ep_stage_state(ptr);
    assert(state.hero.x==1180 && state.hero.y==1132 && state.enemies==6);
    assert(state.cameraX==1112 && state.cameraY==1000);
    assert(state.gateX==3014 && state.gateY==928);
    Bytes frame(320*200*4);
    assert(!ep_stage_draw(ptr,frame.data(),int(frame.size()-1),0));
    assert(ep_stage_draw(ptr,frame.data(),int(frame.size()),1));
    assert(frame[3]==0);
    for(int i=0;i<4000 && !state.complete;++i) {
        unsigned keys=EP_RIGHT;
        if(i==0 && swap)keys|=EP_SWAP;
        if(i==3)keys|=EP_JUMP;
        if(active && state.phase==1)keys|=EP_HIT;
        if(active && state.phase==2 && state.hero.x>state.gateX+3) {
            if(state.hero.y>=state.gateY+16) keys=EP_UP;
            if(state.hero.y<=state.gateY+7) keys=EP_DOWN;
        }
        ep_stage_tick(ptr,keys);
        state=ep_stage_state(ptr);
        if(i==3)assert(state.hero.z>0 && state.hero.heavy==int(swap));
        assert(state.cameraX>=1112 && state.cameraX<=state.mapWidth-322);
        assert(state.cameraY>=0 && state.cameraY<=state.mapHeight-200);
        if(i%49==0) {
            assert(ep_stage_draw(ptr,frame.data(),int(frame.size()),0));
            for(size_t n=3;n<frame.size();n+=4)assert(frame[n]==255);
        }
    }
    if(active)assert(state.defeated==6 && state.complete==1);
    else assert(state.complete==-1 && !state.hero.hp);
    ep_stage_tick(ptr,EP_HIT);
    assert(ep_stage_state(ptr).tick==state.tick);
    return state.tick;
}
static void checkTerrain() {
    Layout map;
    map.slopes[1]=1; map.slopes[64+2]=1;
    Bytes input(19);
    input[0]=input[4]=1;
    input[8]=10;input[12]=7;input[13]=0x80;
    Floor f;
    f.load(input);
    assert(f.heightAt(3,4,map)==7 && f.heightAt(8,4,map)==1 && f.heightAt(1,-1,map)==9999);
    input[13]=0x40;input[14]=11;
    f.load(input);
    assert(f.heightAt(1,0,map)==11 && f.heightAt(0,0,map)==7);
    input[13]=0;f.load(input);
    assert(f.heightAt(2,0,map)==11 && f.heightAt(0,0,map)==7);
    input.pop_back();
    try { f.load(input); assert(false); } catch(const std::runtime_error &) {}
    Camera cam{1112,1000,16,70};
    cam.follow(1180,1132,3200,1200);
    assert(cam.x==1112 && cam.y==1000 && cam.backX==294 && cam.backY==70);
    cam.follow(1410,1000,3200,1200);
    assert(cam.x==1116 && cam.y==996);
    for(int i=0;i<1200;++i)cam.follow(3200,0,3200,1200);
    assert(cam.x==2878 && cam.y==0 && cam.backY==98);
}
static void checkHD() {
    // Synthetic frame with one left-offset sprite, followed by a bad part index.
    Bytes data(43);
    std::memcpy(data.data(),"Frames of Sprite V1.2 ",22);
    data[22]=data[26]=data[30]=1;
    data[37]=29; data[39]=254; data[40]=255;
    auto parts=hd::Bank::parse(data,0);
    assert(parts.size()==1 && parts[0].id==29 && parts[0].x==-2);
    data[31]=1;
    try {hd::Bank::parse(data,0);assert(false);} catch(const std::runtime_error &) {}
    try {hd::numbers("1,2,3",2,1,3);assert(false);} catch(const std::runtime_error &) {}
    assert(hd::numbers("0,-3,3\r",3,-9,9)[1]==-3);
    Layout l;
    l.min={1180,1132};l.view={1112,1000};l.gate={3014,928};
    Game g(l);
    g.pack=std::make_unique<hd::Pack>();
    g.floor.base=300;g.floor.cols=400;g.floor.rows=150;
    auto &buf=g.floor.data;
    buf.resize(12+7*400*150);
    for(int i=0;i<400;++i) {
        size_t offset=12+7*(400*141+i);
        bool pit=i>=151 && i<=157;
        buf[offset]=pit?1:44;buf[offset+1]=pit?0x80:0x81;
    }
    for(auto &m:g.pack->moves) {
        m.jump.assign(32,0);m.rise.assign(32,0);
        m.rise[2]=6;m.rise[31]=-6;
        m.attacks={{0,{1,3}},{0,{3,1}}};
    }
    for(auto &b:g.pack->cast)b.frames[0]={{0,0,0}};
    for(auto &b:g.pack->cast)b.images[0]={2,1,{255,0,0,255,0,255,0,255}};
    g.reset();
    Bytes out(EP_HD_W*EP_HD_H*4);
    assert(!ep_stage_draw(&g,out.data(),int(out.size())-1,0));
    g.view.hero.face=-1;
    assert(ep_stage_draw(&g,out.data(),int(out.size()),0));
    size_t at=4*(264*EP_HD_W+134);
    assert(out[at]==0 && out[at+1]==255 && out[at+4]==255);
    for(int i=0;i<12;++i)g.tick(EP_RIGHT);
    assert(g.view.hero.x==1207);
    for(int i=0;i<32;++i)g.tick(i==0?EP_RIGHT|EP_JUMP:0);
    assert(g.view.hero.x==1207 && g.view.hero.z==0); // short jump returns to launch
    for(int i=0;i<32;++i)g.tick(EP_RIGHT|(i==0?EP_JUMP:0));
    assert(g.view.hero.x==1335 && g.view.hero.z==0 && g.motion.air<0);
    assert(g.tick(EP_HIT)&EP_SOUND_SWING);
    assert(g.heroFrame()==0);
    g.reset();
    assert(g.motion.air<0 && !g.view.hero.punch && g.view.hero.x==1180);
    assert(!ep_stage_attach_hd(&g,"",nullptr,nullptr,0));
    assert(g.pack && g.view.hasFloor);
    // Fill the whole arrow rectangle, including its transparent corners.
    // Even this stamp must stay inside the two oblique roller silhouettes.
    g.pack->rainArrows[0]={18,16,Bytes(18*16*4,255)};
    for(int side=0;side<2;++side) {
        g.camera.x=side?1270:1100;g.camera.y=940;
        HDView view(g,out.data());
        Bytes first;
        bool entry=false,exit=false,pair=false;
        int startEdge=-1,finishEdge=-1;
        for(int time=0;time<=64;++time) {
            std::fill(out.begin(),out.end(),0);
            view.t=time==64?36000:time;view.eastArrows();
            if(!time)first=out;
            if(time==64)assert(first==out);
            // A scanline across the flat run should show the reference
            // spacing and approximately 7 HD pixels of travel in two ticks.
            int start=side?701:342,end=side?903:519;
            int last=-1;
            for(int q=start+2;q<end-2;++q) {
                int x=89+q-2*(view.cx-view.cy);
                int k=4*(89*EP_HD_W+x);
                if(out[k]<128 || out[k-4]>=128)continue;
                if(last>=0) {
                    assert(q-last==(side?172:154));
                    pair=true;
                }
                last=q;
                if(time==8 && q<start+64)startEdge=q;
                if(time==10 && q<start+64)finishEdge=q;
            }
            int painted=0;
            for(int y=0;y<EP_HD_H;++y)for(int x=0;x<EP_HD_W;++x) {
                if(!out[4*(y*EP_HD_W+x)])continue;
                int q=x-y+2*(view.cx-view.cy);
                if(!side && q>560)continue; // other belt at the screen edge
                assert(q>=(side?593:293) && q<=(side?922:538));
                if(q<(side?687:334) && y>98)entry=true;
                if(q>(side?906:522) && y>98)exit=true;
                if(q>(side?710:350) && q<(side?900:515)) {
                    assert(y>=81 && y<97);
                    ++painted;
                }
            }
            assert(painted>0);
        }
        assert(entry && exit && pair);
        assert(startEdge>0 && finishEdge-startEdge==7);
    }
    std::puts("MAP003 east arrows follow both rollers with independent pitch and seamless clock wrap");
    std::puts("HD frame bounds, mirror, attack, jump, recovery and retry OK");
}
#include "pc_motion.hpp"
#include "disc.hpp"
#include "guards.hpp"
int main(int argc,char **argv) {
    if(argc==4 && std::string(argv[1])=="--check-pak") {
        return ep_stage_check_pak(argv[2])==std::atoi(argv[3])?0:1;
    }
    checkHD();
    checkControl();
    checkDiscs();
    checkGuards();
    checkTerrain();
    char message[200]={};
    assert(!ep_stage_open("",message,sizeof message) && message[0]);
    assert(!ep_stage_open(nullptr,nullptr,0));
    assert(ep_stage_tick(nullptr,EP_RIGHT)==0);
    assert(!ep_stage_draw(nullptr,nullptr,0,0));
    ep_stage_close(nullptr);
    try { Bytes bad(128); Retail r(bad); assert(false); } catch(const std::runtime_error &) {}
    try { verifyRetail(Bytes(1578832,0)); assert(false); } catch(const std::runtime_error &) {}
    Layout m;
    m.min={1180,1132};m.view={1112,1000};m.back={16,70};m.gate={3014,928};
    for(int i=0;i<6;++i) {
        int x=1300+276*i;
        m.placed.push_back({Kind(i%3),{x,1132}});
    }
    m.placed.push_back({Kind::Gate,m.gate});
    Game fixture(m);
    for(bool swap:{false,true})play(&fixture,swap,true);
    play(&fixture,false,false);
    std::puts("MAP000 floor decoding, camera, damage, retry, Min and Max, six enemies and gate OK");
    if(argc>1) {
        auto ptr=ep_stage_open(argv[1],message,sizeof message);
        if(!ptr) {std::cerr<<message<<std::endl;return 2;}
        const auto &layout=static_cast<Game*>(ptr)->layout;
        assert(layout.max.x==1165 && layout.max.y==1120);
        assert(layout.placed.size()==41 && layout.placed[1].at.x==1411 && layout.placed[1].at.y==1124);
        for(int block=0;block<2;++block)for(int i=0;i<64;++i)
            assert(layout.slopes[64*block+i]==(block?i%8>i/8:i%8+i/8<7));
        int minTime=play(ptr,false,true),maxTime=play(ptr,true,true);
        assert(play(ptr,false,true)==minTime);
        std::cout<<"Retail entry, "<<layout.placed.size()<<" placements, clear ticks "
                 <<minTime<<" / "<<maxTime<<", KO "<<play(ptr,false,false)<<std::endl;
        if(argc>2)checkRoute(*static_cast<Game*>(ptr),argv[2]);
        ep_stage_close(ptr);
    }
}
