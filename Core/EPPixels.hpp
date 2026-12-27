#pragma once
#include "EPPractice.h"
#include <algorithm>
#include <cmath>

namespace ep {
using RGB=uint32_t;
constexpr RGB ink=0x0a0c23, white=0xfff9da, cyan=0x53ffef, gold=0xffb537;
struct PixelCanvas {
    int W,H;
    uint8_t *pixels;
    void plot(int x,int y,RGB c) {
        if (unsigned(x)>=unsigned(W) || unsigned(y)>=unsigned(H)) return;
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
};
}
