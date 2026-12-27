#include "../Core/EPPractice.h"
#include <algorithm>
#include <cassert>
#include <cstdio>
#include <fstream>
#include <vector>
int main() {
    std::vector<uint8_t> raw(960000),order(240000),frame(EP_WIDTH*EP_HEIGHT*4);
    auto word=[&](int i,int value) { raw[2*i]=value&255; raw[2*i+1]=value>>8; };
    for(int i=0;i<240000;++i) {word(i,i%500);word(i+240000,i/500);}
    auto save=[&] {std::ofstream("title.bin",std::ios::binary).write(reinterpret_cast<char*>(raw.data()),raw.size());};
    save();
    assert(ep_title_order("title.bin",order.data(),order.size()));
    for (int i=0;i<240000;++i) assert(order[i]==1+i/9600);
    word(1,0); save();
    assert(!ep_title_order("title.bin",order.data(),order.size()));
    word(1,500); save();
    assert(!ep_title_order("title.bin",order.data(),order.size()));
    raw.pop_back(); save();
    assert(!ep_title_order("title.bin",order.data(),order.size()));
    EPPractice g{};
    ep_practice_begin(&g,2);
    assert(ep_practice_tick(&g,EP_RIGHT|EP_SWAP,EP_LEFT|EP_JUMP,1)&EP_SOUND_JUMP);
    assert(!g.one.heavy && g.one.x>112 && g.two.x<293 && g.two.z>0);
    for(int i=0;i<120;++i) ep_practice_tick(&g,EP_LEFT|EP_UP,EP_RIGHT|EP_DOWN|EP_JUMP,1);
    assert(g.one.x==24 && g.one.y==111 && g.two.x==360 && g.two.y==187 && !g.two.z);
    assert(!ep_practice_draw(&g,frame.data(),frame.size()-1));
    assert(ep_practice_draw(&g,frame.data(),frame.size()));
    for(size_t i=3;i<frame.size();i+=4) assert(frame[i]==255);
    ep_practice_begin(&g,1);
    assert(ep_practice_tick(&g,EP_SWAP,0,0)&EP_SOUND_SWAP);
    for(int i=0;i<50;++i) ep_practice_tick(&g,EP_HIT|EP_SWAP,0,0);
    assert(g.health==2 && g.one.heavy);
    // Finish from spawn using movement, punches and pickups only.
    for(int autoPick:{0,1}) {
        ep_practice_begin(&g,1);
        for(int t=0;t<1400 && g.score<EP_GOAL;++t) {
            unsigned keys=0;
            int dx=g.x-g.one.x,dy=g.y-g.one.y;
            if(dx>2) keys|=EP_RIGHT;
            if(dx< -2) keys|=EP_LEFT;
            if(dy>1) keys|=EP_DOWN;
            if(dy< -1) keys|=EP_UP;
            if (g.health || !autoPick) keys|=EP_HIT;
            ep_practice_tick(&g,keys,0,autoPick);
            if(t%17==0) assert(ep_practice_draw(&g,frame.data(),frame.size()));
        }
        assert(g.score==EP_GOAL);
        int tick=g.tick;
        ep_practice_tick(&g,EP_RIGHT,0,1);
        assert(g.tick==tick);
    }
    std::puts("Title coordinates, training controls, two players, pickups and finish OK");
}
