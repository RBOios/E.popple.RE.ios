#pragma once
#include "EPHD.hpp"
#include <cmath>

namespace ep {
// MAP000 Trans1 and Stander1. Timelines are supplied by the retail layout.
// Target selection, ledge avoidance and the Stander wind-up are iOS assists.
struct GuardMotion {
    enum class State { Idle, Chase, Windup, Attack, Recoil };
    State state=State::Idle;
    int age=0,frame=539,rx=0,ry=0,stop=0;
    int speedX=160,speedY=96;
    bool condenser=false;
    bool eastRoad=false,stander=false,connected=false,warning=false;

    void configure(Kind type,int spawnX) {
        condenser=type==Kind::Condens;
        if(condenser){frame=0;speedX=128;speedY=80;}
        stander=type==Kind::Stander || type==Kind::Tracer;
        if(stander) {frame=314;speedY=64;}
        else if(spawnX==2844) {speedX=128;speedY=64;}
    }
    void enter(State next) {
        state=next;
        age=stop=0;
        warning=connected=false;
    }
    bool contact(const hd::Frame &parts,int x,int y,int z,int face,
                 const EPStagePlayer &h,int base) const {
        if(parts.empty() || h.hurt || std::abs(y-h.y)>=(stander?13:16))return false;
        const auto &hand=parts.back();
        const int start=x+face*(int(int8_t(hand.x))-4);
        const int end=start+face*(stander?10:14);
        const int top=y-z+int(int8_t(hand.y)),bottom=h.y-base-h.z;
        return top<bottom && top+(stander?10:12)>bottom-42 &&
               (std::abs(start-h.x)<12 || std::abs(end-h.x)<12);
    }
    // Commit axes separately so a guard can walk along a step without
    // climbing a wall. Keep fractions on the axis that was not blocked.
    void move(int &x,int &y,int vx,int vy,const Floor &floor,const Layout &map) {
        auto can=[&](int nx,int ny) {
            if(map.cliff && y>=1000 && y<=1015 && floor.heightAt(x,y,map)==1002)
                return nx>=470 && nx<=748 && ny>=1000 && ny<=1015 && floor.heightAt(nx,ny,map)==1002;
            if(map.cliff && y<1200 && floor.heightAt(x,y,map)==927) {
                // Keep opponents on their own side of the tall silver column.
                bool east=x>550;
                return nx>=(east?598:362) && nx<=(east?734:518) &&
                       ny>=(east?1094:1104) && ny<=1135 && floor.heightAt(nx,ny,map)==927;
            }
            if(map.rain && x>=2160 && y<888)
                return nx>=2160 && nx<=2239 && ny>=869 && ny<=884 &&
                       floor.heightAt(nx,ny,map)==572;
            if(map.rain && (nx<480 || ny<976 || ny>=1032))return false;
            if(map.third && x>=1880 && y<936)
                return nx>=1880 && nx<=2056 && ny>=880 && ny<936 &&
                       floor.heightAt(nx,ny,map)==1076;
            if(map.third && y<1000 && x<1100)
                return nx>=930 && nx<=1056 && ny>=976 && ny<1000 &&
                       floor.heightAt(nx,ny,map)==907;
            if(map.third && !eastRoad && x>=1376 && y<1112) {
                if(nx<1384 || nx>1604 || ny<1050 || ny>1108)return false;
            } else if(map.third && eastRoad) {
                if(nx<1160 || nx>1406 || ny<1096 || ny>1139)return false;
            } else if(map.third && y<1080) {
                if(nx<906 || nx>1142 || ny<1040 || ny>=1080)return false;
            } else if(map.third && y<1200) {
                if(nx<1152 || nx>1240 || ny<1080 || ny>1127)return false;
            } else if(map.third && (ny<1328 || ny>=1398))return false;
            if(nx<map.view.x+8 || nx>=map.width-8 || ny<0 || ny>map.height-10)return false;
            int z=floor.heightAt(nx,ny,map);
            return z>=250 && z<800 && std::abs(z-floor.heightAt(x,y,map))<=6;
        };
        int fx=x*256+rx+vx,fy=y*256+ry+vy;
        if(vx && can(fx/256,y)){x=fx/256;rx=fx%256;}
        if(vy && can(x,fy/256)){y=fy/256;ry=fy%256;}
    }
    // The extended glove reaches the player in the last third of the punch.
    bool stepCondens(int &x,int &y,int &face,const Floor &floor,const Layout &map,
                     const EPStagePlayer &h,int ground,bool nearby,bool blocked) {
        int dx=h.x-x,dy=h.y-y;
        if(state==State::Recoil) {
            frame=196+age;
            if(++age==16)enter(State::Idle);
            return false;
        }
        if(state==State::Attack) {
            frame=121+age;
            warning=age<28;
            bool hit=!connected && !h.hurt && age>=29 && age<=35 &&
                dx*face>=-6 && dx*face<=56 && std::abs(dy)<14 &&
                std::abs(ground+h.z-floor.heightAt(x,y,map))<22;
            if(hit)connected=true;
            if(++age==48)enter(State::Idle);
            return hit;
        }
        if(!nearby) {
            if(state!=State::Idle)enter(State::Idle);
            frame=age;age=(age+1)%15;return false;
        }
        if(dx)face=dx>0?1:-1;
        if(std::abs(dx)<=42 && std::abs(dy)<6) {
            enter(State::Attack);warning=true;return false;
        }
        if(state!=State::Chase)enter(State::Chase);
        frame=80+age;age=(age+1)%27;
        move(x,y,!blocked && std::abs(dx)>42?face*speedX:0,
             dy>0?speedY:dy<0?-speedY:0,floor,map);
        return false;
    }
    bool step(int &x,int &y,int &face,const Floor &floor,const Layout &map,
              const hd::Bank &art,const EPStagePlayer &hero,int ground,bool nearby,bool blocked) {
        if(condenser)return stepCondens(x,y,face,floor,map,hero,ground,nearby,blocked);
        const auto &p=map.patterns;
        int dx=hero.x-x,dy=hero.y-y;
        if(state==State::Recoil) {
            frame=stander?p.standerHurt[age]:p.transHurt[age];
            if(stander)move(x,y,-face*32,0,floor,map);
            if(++age==int(stander?p.standerHurt.size():p.transHurt.size()))enter(State::Idle);
            return false;
        }
        if(state==State::Windup) {
            frame=314+age;
            if(++age==12) {enter(State::Attack);warning=true;}
            return false;
        }
        if(state==State::Attack) {
            if(stop) {--stop;return false;}
            auto s=stander?p.stander[age]:p.trans[age];
            frame=s.frame;
            if(s.live)warning=false;
            bool hit=s.live && !connected && contact(art.frames.at(frame),x,y,
                     floor.heightAt(x,y,map),face,hero,ground);
            if(hit){connected=true;stop=stander?4:14;}
            move(x,y,face*s.advance*256,0,floor,map);
            if(++age==int(stander?p.stander.size():p.trans.size()))enter(State::Idle);
            return hit;
        }
        if(!nearby) {
            if(state!=State::Idle)enter(State::Idle);
            frame=stander?314+age:539+age;
            age=(age+1)%(stander?26:63);
            return false;
        }
        if(dx)face=dx>0?1:-1;
        if(std::abs(dx)<=40 && std::abs(dy)<(stander?5:4) &&
           std::abs(floor.heightAt(x,y,map)-ground)<=6) {
            enter(stander?State::Windup:State::Attack);
            warning=true;
            return false;
        }
        if(state!=State::Chase)enter(State::Chase);
        frame=stander?16+age:(48+age)%64;
        age=(age+1)%(stander?38:64);
        int vx=!blocked && std::abs(dx)>40?face*speedX:0;
        int vy=dy>0?speedY:dy<0?-speedY:0;
        move(x,y,vx,vy,floor,map);
        return false;
    }
};
}
