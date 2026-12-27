#include "EPPractice.h"
#include <algorithm>
#include <cmath>
#include <cstdio>
#include <cstring>
#include <fstream>
#include <vector>

namespace {
constexpr int W=EP_WIDTH,H=EP_HEIGHT;
void spawn(EPPractice &g) {
    constexpr int locations[EP_GOAL][2]={{220,158},{300,116},{128,179},{77,125},{259,172}};
    if (g.score==EP_GOAL) return;
    g.x=locations[g.score][0];
    g.y=locations[g.score][1];
    g.health=2;
    g.impact=0;
}
unsigned move(EPPractice &g,EPHero &p,unsigned keys,bool autoPick) {
    unsigned sounds=0;
    unsigned pressed=keys & ~p.held;
    p.held=keys;
    if (g.players==1 && (pressed & EP_SWAP)) {
        p.heavy^=1;
        sounds|=EP_SOUND_SWAP;
    }
    if (p.punch) --p.punch;
    int dx=!!(keys&EP_RIGHT)-!!(keys&EP_LEFT);
    int dy=!!(keys&EP_DOWN)-!!(keys&EP_UP);
    if (dx && p.punch<7) p.face=dx;
    int speed=(p.heavy || dy) ? 2 : 3;
    p.x=std::clamp(p.x+dx*speed,24,W-24);
    p.y=std::clamp(p.y+dy*(1+(g.tick%2)),111,187);
    p.walk=dx || dy ? (p.walk+1)%24 : 0;
    if (!p.z && (pressed&EP_JUMP)) { p.vz=10; sounds|=EP_SOUND_JUMP; }
    if (p.vz || p.z) {
        p.z=std::max(0,p.z+p.vz);
        p.vz=p.z ? p.vz-1 : 0;
    }
    if (g.score==EP_GOAL) return sounds;
    int range=(g.x-p.x)*p.face;
    int depth=std::abs(g.y-p.y);
    if (!g.health && !g.impact && p.z==0 && depth<=15 && std::abs(range)<=25 &&
        (autoPick || (keys&EP_HIT))) {
        ++g.score;
        spawn(g);
        return sounds|EP_SOUND_PICK;
    }
    if (!p.punch && (keys&EP_HIT)) {
        p.punch=p.heavy ? 21 : 15;
        sounds|=EP_SOUND_SWING;
    }
    // Only the active frames of a swing can connect. The target's recovery
    // exceeds that interval, so one punch cannot hit twice.
    if (g.health && !g.impact && p.punch>=9 && p.punch<=13 &&
        depth<=17 && range>=-8 && range<=(p.heavy?58:52) && p.z<=24) {
        g.health=std::max(0,g.health-(p.heavy?2:1));
        g.impact=9;
        sounds|=EP_SOUND_HIT;
    }
    return sounds;
}
}
void ep_practice_begin(EPPractice *g,int players) {
    if (!g) return;
    *g={};
    g->players=players==2?2:1;
    g->one={112,158,0,0,1,0,0,0,0};
    g->two={293,164,0,0,-1,1,0,0,0};
    spawn(*g);
}
unsigned ep_practice_tick(EPPractice *g,unsigned one,unsigned two,int autoPick) {
    if (!g || g->score>=EP_GOAL) return 0;
    g->tick=(g->tick+1)%36000;
    if (g->impact) --g->impact;
    unsigned sounds=move(*g,g->one,one,autoPick);
    if (g->players==2) sounds|=move(*g,g->two,two,autoPick);
    return sounds;
}

int ep_title_order(const char *path,uint8_t *order,int length) {
    if (!path || !order || length<240000) return 0;
    std::ifstream file(path,std::ios::binary);
    if (!file) return 0;
    try {
        std::vector<uint8_t> data(960000);
        if (!file.read(reinterpret_cast<char*>(data.data()),data.size()) ||
            file.peek()!=EOF) return 0;
        auto word=[&](int i){ return int(data[i*2])+256*data[i*2+1]; };
        std::memset(order,0,240000);
        for (int i=0;i<240000;++i) {
            int x=word(i), y=word(i+240000);
            if (x>=500 || y>=480 || order[y*500+x]) return 0;
            order[y*500+x]=uint8_t(i/9600+1);
        }
        return 1;
    } catch (...) {return 0;}
}

namespace {
using RGB=uint32_t;
constexpr RGB ink=0x0a0c23, white=0xfff9da, cyan=0x53ffef, gold=0xffb537;
struct Screen {
    uint8_t *pixels;
    void plot(int x,int y,RGB c) {
        if (unsigned(x)>=W || unsigned(y)>=H) return;
        auto p=pixels+4*(y*W+x);
        p[0]=uint8_t(c>>16); p[1]=uint8_t(c>>8); p[2]=uint8_t(c); p[3]=255;
    }
    void box(int x,int y,int w,int h,RGB c) {
        for (int j=y;j<y+h;++j) for (int i=x;i<x+w;++i) plot(i,j,c);
    }
    void oval(int x,int y,int w,int h,RGB c) {
        for (int j=-h;j<=h;++j) {
            int l=int(w*std::sqrt(1.0-double(j*j)/(h*h)));
            box(x-l,y+j,l*2+1,1,c);
        }
    }
    void disk(int x,int y,int r,RGB c) { oval(x,y,r,r,c); }
    void glint(int x,int y,int r,RGB c) {
        box(x-r,y,2*r+1,1,c); box(x,y-r,1,r*2+1,c);
    }
    void backdrop(int tick) {
        for (int y=0;y<99;++y) {
            RGB c=0x0d1232+(y/4)*0x010002;
            box(0,y,W,1,c);
        }
        for (int i=0;i<55;++i) {
            int x=(i*139+17)%W,y=(i*41+6)%69;
            if ((tick/12+i)%13==0) glint(x,y,1,0xffe6cd);
            else plot(x,y,i%3?0x9664ba:0x56c2e6);
        }
        for (int r=42;r>=35;r-=3) disk(191,63,r,r==36?0xf76e71:0x4c2369);
        for (int i=0;i<36;++i) {
            int y=i+28,w=int(std::sqrt(1296.-(y-63)*(y-63)));
            box(191-w,y,2*w,1,0xffd766-i*0x000300);
        }
        for (int y=62;y<98;y+=4) box(152,y,80,2,0x482564);
        // Capacitors and chips on the far side of the board.
        for (int i=-1;i<21;++i) {
            int x=i*20, y=46+((i+8)*19%31);
            box(x,y,17,96-y,0x171737);
            box(x+1,y,16,2,0x623678);
            box(x+13,y+2,2,96-y,0x332453);
            for (int j=0;j<3;++j) box(x+3,y+j*5+5,5,2,(i+j)%4?0x344071:0xff6683);
        }
        for (int x:{9,49,305,345}) {
            box(x+13,23,3,16,ink);
            glint(x+14,22,2,tick%60<34?gold:0xff5275);
            box(x,38,30,58,ink); oval(x+15,38,15,5,0x6873ad);
            oval(x+15,38,11,3,0x23224c);
            box(x+3,41,24,46,0x242552); box(x+4,41,3,43,0x424c91);
            for (int i=0;i<4;++i) box(x+12,47+i*6,10,2,(tick/12+x+i)%5?0x101736:cyan);
        }
        box(0,86,W,15,0x10142c);
        for (int i=0;i<W;i+=16) {
            box(i,88,14,6,0x343462);
            box(i+2,89,10,2,((tick/3+i/16)%24)<3 ? cyan : 0x557bc3);
        }
        box(0,98,W,2,0x61b6e0);
        box(0,100,W,116,0x1c2351);
        for (int y=100;y<202;++y) {
            for (int i=-10;i<=10;++i) plot(192+i*(y+20)/4,y,0x334076);
        }
        for (int y:{104,118,136,158,185,200}) box(0,y,W,1,0x354373);
        for (int x=0;x<W;x+=48) {
            box(x+6,111,23,1,0x405598);
            for (int i=0;i<6;i++) plot(x+29+i,111+i,0x405598);
            box(x+33,115,3,3,0x5482ad);
            box(x+18,193,20,1,0x386692);
            box(x+14,192,4,3,0x41afc5);
        }
        box(0,201,W,15,0x090e24);
        box(0,201,W,2,0x858ce5);
        for (int x=0;x<W;x+=24) {
            box(x,204,21,10,0x21244e);
            box(x+3,206,15,2,0x405184);
            box(x+4,210,4,1,cyan);
        }
    }

    void glove(int x,int y,int sign,bool heavy) {
        disk(x,y,7,ink); disk(x,y-1,6,heavy?0x465289:0xa6194c);
        box(x-4,y-5,9,6,heavy?0x95abd1:0xf44352);
        box(x-3,y-5,6,2,heavy?white:0xffac67);
        box(x-3*sign-2,y,5,4,heavy?0x7885ba:0xdc2f42);
        box(x-2*sign-2,y-1,4,2,heavy?0xd5f5ff:0xff7264);
    }
    void hero(const EPHero &p,int player,int tick) {
        int x=p.x,y=p.y-p.z,d=p.face;
        int step=p.z?4:int(std::sin(p.walk*0.262)*5);
        int bob=p.z?0:(p.walk?std::abs(step)/2:((tick/24)%2));
        int b=y-23-bob;
        RGB color=player==1?cyan:gold;
        oval(x,p.y,19-p.z/8,4,0x101434);
        for (int s:{-1,1}) {
            int foot=x+s*8+s*step;
            box(foot-3,y-11,6,9,ink);
            oval(foot+2*d,y-2,7,4,ink);
            box(foot-4+2*d,y-4,10,3,p.heavy?0xbe5533:0x354375);
            box(foot-3+2*d,y-4,6,1,p.heavy?gold:0x9baed7);
        }
        glove(x-d*17,b+9+step/2,d,p.heavy);
        if (p.heavy) {
            box(x-15,b-14,31,29,ink); box(x-14,b-13,28,26,0xb94929);
            box(x-13,b-12,26,23,0xff9c40); box(x-12,b-12,24,2,0xffeb87);
            disk(x,b,12,ink); disk(x,b,10,0x622641);
            for (int i=0;i<10;++i) {
                double a=i*0.628+tick*.085;
                int px=x+int(9*std::cos(a)),py=b+int(9*std::sin(a));
                box(px-1,py-1,3,3,0xffb446);
            }
            disk(x,b-1,7,0xb34c24);
        } else {
            for (int i=-9;i<=9;i+=3) {
                box(x-15,b+i,31,2,ink); box(x-14,b+i,29,1,0xffbf61);
                box(x+i,b-14,2,28,0x904c35); box(x+i,b-14,1,28,0xffcc76);
            }
            box(x-12,b-13,25,26,ink); box(x-11,b-12,23,23,0x344169);
            box(x-10,b-11,20,19,0x8898bb); box(x-10,b-11,19,2,0xe1faff);
            box(x-10,b-9,2,15,0xc1eafa); box(x-6,b+6,12,2,ink);
            for (int i=-4;i<=4;i+=2) plot(x+i,b+6,white);
        }
        for (int s:{-1,1}) {
            int eye=x+s*5+d;
            oval(eye,b-2,4,6,ink);
            oval(eye,b-2,3,5,white);
            oval(eye+d,b-2,2,3,0x44203a);
            plot(eye+d,b-4,white);
            for (int i=0;i<6;++i) box(eye+(i-3)*s,b-7-i/3,2,2,ink);
        }
        int reach=p.punch>=7 && p.punch<=13?22:(p.punch?6:0);
        int gx=x+d*(16+reach),gy=b+(reach?-1:7-step/2);
        if (reach) {
            box(std::min(x+10*d,gx),gy-3,reach+6,6,ink);
            box(std::min(x+10*d,gx),gy-2,reach+6,2,0xf8ac4e);
            if (reach>10) for (int i:{-7,7}) box(std::min(gx,gx-17*d),gy+i,16,1,color);
        }
        glove(gx,gy,d,p.heavy);
        for(int i=0;i<4;++i) box(x-4+i,b-24+i,9-i*2,1,color);
        box(x-4,b-28,9,2,ink);
        box(x-4,b-28,player==1?9:4,2,color);
        if(player==2)box(x+1,b-28,4,2,color);
    }
    void target(const EPPractice &g) {
        if (g.score>=EP_GOAL) return;
        int x=g.x,y=g.y-21+int(std::sin(g.tick*.09)*3);
        oval(x,g.y,15,3,0x101537);
        if (g.health) {
            RGB shell=g.impact?white:(g.health==2?gold:0xff6047);
            for(int s:{-1,1}) {
                int px=x+s*14;
                box(px-3,y-5,7,11,ink); box(px-2,y-4,5,7,0x9f6885);
                box(px-1,y+5,3,g.tick%5+3,cyan);
            }
            disk(x,y,14,ink); disk(x,y,12,shell); disk(x,y,9,0xa63b53);
            disk(x,y,7,white); disk(x,y,5,0xe02e55); disk(x,y,2,white);
            for(int i=0;i<g.health;++i) box(x-6+7*i,y-19,5,2,white);
        } else {
            y+=10;
            oval(x,y,13,12,0x4e2863);
            disk(x,y,10,0xa344fc); disk(x,y-1,8,0xed84ff);
            disk(x+2,y+1,5,0xb533e4); disk(x-3,y-4,3,white);
            glint(x+10,y-9,2+(g.tick/10%3),white);
        }
        if(g.impact) for (int i=0;i<8;++i) {
            int r=14+(9-g.impact)*2;
            glint(x+int(r*std::cos(i*.785)),y+int(r*std::sin(i*.785)),g.impact/3+1,i%2?white:gold);
        }
    }
};
}
int ep_practice_draw(const EPPractice *g,uint8_t *pixels,int length) {
    if(!g || !pixels || length<W*H*4) return 0;
    Screen screen{pixels};
    screen.backdrop(g->tick);
    auto first=&g->one;
    auto last=g->players==2 ? &g->two : nullptr;
    if (last && first->y>last->y) std::swap(first,last);
    if (g->y<first->y) screen.target(*g);
    screen.hero(*first,first==&g->one?1:2,g->tick);
    if (g->y>=first->y && (!last || g->y<last->y)) screen.target(*g);
    if (last) {
        screen.hero(*last,last==&g->one?1:2,g->tick);
        if (g->y>=last->y) screen.target(*g);
    }
    return 1;
}
