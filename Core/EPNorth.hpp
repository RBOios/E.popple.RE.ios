#pragma once
#include "EPMap.hpp"
#include "EPStage.h"

namespace ep {
// MAP001 ControlDiod. The first seven slots descend every 70 ticks.
// Each reserve group has its own clock, armed by the named slot's defeat.
struct NorthBattle {
    struct Slot {int x,y,color,parent,delay;};
    static constexpr Slot slots[]={
        {950,679,0,-1,0}, {1172,725,0,-1,70}, {986,694,2,-1,140},
        {1080,696,2,-1,210}, {900,745,2,-1,280}, {962,721,3,-1,350},
        {1099,672,3,-1,420}, {960,679,0,0,10}, {1062,725,1,0,50},
        {998,732,1,0,110}, {1020,667,0,1,5}, {940,694,1,1,50},
        {910,746,1,1,140}, {1080,696,2,2,0}, {1127,716,2,3,0},
        {972,731,2,4,0}
    };
    int clock=0,armed[5]={-1,-1,-1,-1,-1};
    unsigned spawned=0;
    void defeated(int id) {
        if(id>=0 && id<5)armed[id]=std::max(421,clock);
    }
    template<class Spawn> void step(Spawn spawn) {
        for(int i=0;i<16;++i) {
            if(spawned&(1u<<i))continue;
            auto s=slots[i];
            int start=s.parent<0?0:armed[s.parent];
            if(start<0 || clock-start<s.delay)continue;
            spawn(i,s);
            spawned|=1u<<i;
        }
        if(clock<1000000)++clock;
    }
};

struct Diod {
    int id=-1,color=0,fall=0,age=0,frame=0;
    int base() const {return color*60;}
    void init(int index,int variant) {
        id=index;color=variant;fall=120;frame=base();
    }
    // Approximate pursuit and punch timing. Always return to the walkable
    // strip before crossing the lip of either raised platform.
    bool step(int &x,int &y,int &face,int &warning,int &cooldown,int stun,
              const EPStagePlayer &h,int heroGround,bool terminal=false) {
        age=(age+1)%3600;
        if(fall) {fall=std::max(0,fall-6);return false;}
        if(stun) {frame=base()+42+std::min(16,17-stun);return false;}
        int dx=h.x-x,dy=h.y-y;
        if(warning) {
            frame=base()+30+std::min(10,(24-warning)/2);
            if(--warning)return false;
            cooldown=58;
            return !h.hurt && std::abs(dx)<=46 && dx*face>=0 &&
                   std::abs(dy)<15 && std::abs(heroGround+h.z-(terminal?803:580))<23;
        }
        if(dx)face=dx<0?-1:1;
        if(!cooldown && std::abs(dx)<=38 && std::abs(dy)<12) {
            warning=24;frame=base()+30;return false;
        }
        int tx=std::clamp(h.x,870,1190),ty=std::clamp(h.y,691,730);
        if(terminal) {
            tx=std::clamp(h.x,580,754);ty=std::clamp(h.y,938,982);
        } else if(y<689 || y>731)ty=707;
        int vx=std::abs(tx-x)>30?((tx>x)?1:-1):0;
        if(!terminal && (y<689 || y>731))vx=0;
        int vy=std::abs(ty-y)>3?((ty>y)?1:-1):0;
        if(color!=3 || age%4)x+=vx;
        if(age%2)y+=vy;
        frame=base()+((vx || vy)?7+age%22:age/4%6);
        return false;
    }
};
}
