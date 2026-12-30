#pragma once
#include "EPHD.hpp"
#include <cmath>

namespace ep {
// MAP000 Disc1 on solid ground. The compact pack has the pursuit and
// attack parts, plus a shorter idle loop and the front recoil frames.
struct DiscMotion {
    enum class State { Wait, Choose, Route, Pursuit, Attack, Recoil };
    State state=State::Wait;
    int age=0,clock=0,frame=550,rx=0,ry=0,speedX=110,speedY=30;
    int targetX=0,targetY=0,stop=0;
    bool connected=false;

    void enter(State next) {
        state=next;age=0;stop=0;connected=false;
    }
    void struck() {
        enter(State::Recoil);
        frame=504;
    }
    static int dir(int n) {return (n>0)-(n<0);}
    static bool contact(const hd::Frame &parts,int x,int y,int z,int face,
                        const EPStagePlayer &h,int base) {
        if(h.hurt || std::abs(h.y-y)>=16 || parts.size()<2)return false;
        const auto &hand=parts[parts.size()-2];
        const int anchor=x+face*(int(int8_t(hand.x))-4);
        const int top=y+int(int8_t(hand.y))-z;
        const int bottom=h.y-base-h.z;
        return top<bottom && top+11>bottom-42 &&
               (std::abs(anchor-h.x)<12 || std::abs(anchor+12*face-h.x)<12);
    }
    // All three floor samples must remain within six pixels. Retain the
    // 1/256 pixel fractions even when the actor moves left or toward the back.
    static int height(const Floor &floor,const Layout &map,int x,int y) {
        return std::max({floor.heightAt(x-6,y,map),floor.heightAt(x,y,map),floor.heightAt(x+6,y,map)});
    }
    bool move(int &x,int &y,int vx,int vy,const Floor &floor,const Layout &map) {
        int fx=x*256+rx+vx,fy=y*256+ry+vy;
        int nx=fx/256,ny=fy/256;
        if(map.third && x<734) {
            if(nx<540 || nx>704 || ny<1224 || ny>=1288)return false;
        } else if(map.third && x>=1376) {
            if(nx<1384 || nx>1604 || ny<1050 || ny>1108)return false;
        } else if(map.third && (nx<905 || nx>1240 || ny<1248 || ny>=1344))return false;
        if(nx<map.view.x+8 || nx>=map.width-8 || ny<0 || ny>map.height-10)return false;
        const int z=height(floor,map,x,y);
        for(int dx:{-6,0,6}) {
            int next=floor.heightAt(nx+dx,ny,map);
            // The first Disc1 starts on a 36-unit screw cap. Allow it to
            // descend onto the walkway without letting it enter the pit.
            if(map.third && z==490 && next==452)continue;
            if(map.third && z==443 && next==407)continue;
            if(std::abs(next-z)>6)return false;
        }
        x=nx;y=ny;rx=fx%256;ry=fy%256;return true;
    }
    void route(int x,int y,int dx,int dy) {
        targetX=x+dx;targetY=y+dy;enter(State::Route);
    }
    bool step(int &x,int &y,int &face,const Floor &floor,const Layout &map,
              const hd::Bank &art,const EPStagePlayer &hero,int heroGround) {
        const int dx=hero.x-x,dy=hero.y-y;
        const int tick=clock++;
        if(map.third && x<734 && height(floor,map,x,y)==490 && state!=State::Recoil) {
            frame=tick%38;face=dx<0?-1:1;
            if(tick>=36)move(x,y,0,3*speedY,floor,map);
            return false;
        }
        if(map.third && y<1264 && height(floor,map,x,y)==443 && heroGround<=411 &&
           tick>=60 && state!=State::Recoil) {
            frame=tick%38;
            face=dx<0?-1:1;
            move(x,y,0,2*speedY,floor,map);
            if(y>=1264)enter(State::Choose);
            return false;
        }
        switch(state) {
        case State::Wait:
            frame=550+age%31;
            if(++age>=161)enter(State::Choose);
            break;
        case State::Choose: {
            frame=tick%38;face=dx<0?-1:1;
            if(std::abs(dx)>280) {enter(State::Wait);break;}
            if(std::abs(dx)>200) {enter(State::Pursuit);clock=0;break;}
            int ax=std::abs(dx)>40?dir(dx):0,ay=dy< -3?-1:dy>6?1:0;
            if(!ax && !ay)enter(State::Attack);
            else route(x,y,ax*(ay?150:130),ay*10);
            break;
        }
        case State::Pursuit: {
            frame=38+tick%26;face=dx<0?-1:1;
            int vx=std::abs(dx)>25?dir(dx)*speedX*3:0,vy=dir(dy)*speedY;
            if(!vx && !vy)enter(State::Choose);
            else if(!move(x,y,vx,vy,floor,map))route(x,y,-face*50,0);
            break;
        }
        case State::Route: {
            frame=tick%38;
            const int tx=targetX-x,ty=targetY-y;
            if(age>200 || (std::abs(tx)<=1 && std::abs(ty)<=1)) {enter(State::Wait);break;}
            if(std::abs(dy)<8 && std::abs(dx)<40) {
                enter(std::abs(dx)<25?State::Wait:State::Attack);
                break;
            }
            int vx=dir(tx)*speedX*2,vy=dir(ty)*speedY*2;
            if(move(x,y,vx,vy,floor,map))++age;
            else if(vx && std::abs(dx)>40 && dir(tx)==face)route(x,y,-face*50,0);
            else enter(State::Choose);
            break;
        }
        case State::Attack: {
            // NativeDiscAi: frames 250..290. Only 270..281 have a live glove.
            // Test before advancing, then freeze for four ticks on contact.
            static constexpr int stride[41]={
                0,0,0,1,2,0,1,0,2,1,2,0,1,0,0,0,0,0,0,0,
                0,0,0,0,0,0,0,0,0,0,0,0,1,0,4,0,0,1,1,0,2
            };
            frame=250+age;
            if(stop) {--stop;break;}
            bool hit=!connected && age>=20 && age<=31 &&
                     contact(art.frames.at(frame),x,y,height(floor,map,x,y),face,hero,heroGround);
            if(hit) {connected=true;stop=4;}
            move(x,y,face*stride[age]*256,0,floor,map);
            if(++age>=41)enter(State::Choose);
            return hit;
        }
        case State::Recoil:
            frame=504+age/2;
            if(age<8 && !(age%2))move(x,y,-face*(age?1:3)*256,0,floor,map);
            if(++age>=28)enter(State::Choose);
            break;
        }
        return false;
    }
    bool warning() const {return state==State::Attack && age<=20;}
};
}
