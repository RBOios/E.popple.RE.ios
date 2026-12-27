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
int main(int argc,char **argv) {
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
        ep_stage_close(ptr);
    }
}
