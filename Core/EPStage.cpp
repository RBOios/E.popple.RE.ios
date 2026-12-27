#include "EPStage.h"
#include "EPMap.hpp"
#include "EPPixels.hpp"
#include "EPFilm.h"
#include <cstdio>
#include <cstring>
#include <memory>
#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/sha.h>
#endif

namespace ep {
namespace {
using Hero=EPStagePlayer;
constexpr int SW=EP_STAGE_W, SH=EP_STAGE_H;
constexpr RGB violet=0xeab3ff, peach=0xff7461;
int sign(int x) {return (x>0)-(x<0);}
bool foe(Kind k) { return k==Kind::Disc || k==Kind::Trans || k==Kind::Stander; }

void verifyRetail(const Bytes &raw) {
    require(raw.size()==1578832,"이 버전의 Popple.exe를 지원하지 않습니다.");
    unsigned char hash[32];
#ifdef __APPLE__
    CC_SHA256(raw.data(),CC_LONG(raw.size()),hash);
#else
    SHA256(raw.data(),raw.size(),hash);
#endif
    std::string hex;
    for(auto value:hash) {
        const char *digits="0123456789abcdef";
        hex+=digits[value>>4]; hex+=digits[value&15];
    }
    require(hex=="f9bca6e1fa7f539f72d5d1064102050f05dc90ab06436f1e3665cc92a37f35c4",
            "Popple.exe가 지원하는 PC판과 다릅니다. 폴더를 다시 검증하세요.");
}

// Optional loose files use the PC development tree. The distributed build
// needs neither these files nor a writable directory.
fs::path loose(const fs::path &play,const char *name) {
    for (const char *folder:{"Remaster/assets/raw/da5","Remaster/assets/raw/DA5","Remaster/assets/maps",""}) {
        auto at=play;
        bool valid=true;
        for(const auto &part:fs::path(folder)) {
            at/=part;
            if(!fs::is_directory(fs::symlink_status(at))) { valid=false;break; }
        }
        if(valid && fs::is_regular_file(fs::symlink_status(at/name))) return at/name;
    }
    return {};
}

struct Unit {
    Kind type;
    int x,y,hp,started;
    int face=-1, flash=0, warning=0, cooldown=0, stun=0;
    int hitBy=-1;
};
struct Game {
    Layout layout;
    Floor floor;
    Bytes sky;
    Camera camera{};
    EPStageState view{};
    std::vector<Unit> units;
    unsigned held=0;
    int vz=0,swing=0,damageTimer=0;
    explicit Game(Layout map):layout(std::move(map)) { reset(); }
    void loadTerrain(const fs::path &play) {
        const auto map=loose(play,"MAP000.DAT");
        if(!map.empty()) {
            auto file=readFile(map,4*1024*1024);
            auto w=word(file,0),h=word(file,2);
            require(w>=200 && h>=75 && w<1024 && h<1024 &&
                    file.size()==4+2*size_t(w)*h,"MAP000.DAT 크기를 확인하세요.");
            layout.width=16*w; layout.height=16*h;
        }
        const auto dat=loose(play,"FLOOR0.DAT");
        if(!dat.empty()) {
            floor.load(readFile(dat,16*1024*1024));
            require(floor.cols*8>=layout.gate.x+50 && floor.rows*8>=1184,
                    "FLOOR0.DAT의 지형 범위가 맵과 맞지 않습니다.");
        }
        // Reuse the skyline from the user's opening film behind the board.
        auto path=play/"Scene.pop";
        if(fs::is_regular_file(fs::symlink_status(path))) {
            std::unique_ptr<void,decltype(&ep_film_close)> film(ep_film_open(path.c_str()),ep_film_close);
            if(film) {
                sky.resize(320*200*4);
                for(int i=0;i<=115;++i) {
                    if(ep_film_read(film.get(),sky.data(),int(sky.size()))!=1){sky.clear();break;}
                }
            }
        }
        reset();
    }
    void reset() {
        camera={layout.view.x,layout.view.y,layout.back.x,layout.back.y};
        held=0; vz=0; swing=0; damageTimer=0; view={};
        view.hero={layout.min.x,layout.min.y,0,1,0,0,0,8,0};
        view.gateX=layout.gate.x;view.gateY=layout.gate.y;
        view.hasFloor=!floor.data.empty();
        view.mapWidth=layout.width;view.mapHeight=layout.height;
        units.clear();
        for(auto p:layout.placed) {
            if(foe(p.type))++view.enemies;
            int hp=p.type==Kind::Stander?6:p.type==Kind::Trans?4:p.type==Kind::Disc?3:2;
            units.push_back({p.type,p.at.x,p.at.y,hp,hp});
        }
        sync();
    }
    void sync() {
        view.cameraX=camera.x;view.cameraY=camera.y;
        view.backX=camera.backX;view.backY=camera.backY;
        view.remaining=view.enemies-view.defeated;
    }
    int project(int x,int y) const {
        if(!view.hasFloor) return y;
        int z=floor.heightAt(x,y,layout);
        return y+std::clamp(floor.base-z,-360,160);
    }
    // Provisional corridor when the release contains no standalone FLOOR0.DAT.
    int center(int x) const {
        return layout.min.y-std::clamp((x-2200)*138/450,0,138)
                          -std::clamp((x-2800)*55/200,0,55);
    }
    bool pass(int x,int y,const Hero &hero) const {
        if(x<layout.view.x+18 || x>layout.width-20 || y<12 || y>=layout.height-10) return false;
        if(!view.hasFloor) return y>=center(x)-73 && y<=center(x)+50;
        const int z=floor.heightAt(x,y,layout), prev=floor.heightAt(hero.x,hero.y,layout);
        return z!=9999 && std::abs(z-prev)<=12+hero.z;
    }
    unsigned tick(unsigned input) {
        if(view.complete) return 0;
        int &time=view.tick;
        time=(time+1)%36000;
        unsigned ev=0, edge=input & ~held;
        held=input;
        auto &h=view.hero;
        if(h.hurt) --h.hurt;
        if(damageTimer) --damageTimer;
        if(h.punch) --h.punch;
        if((edge&EP_SWAP) && !damageTimer) {
            h.heavy^=1; h.punch=0;
            ev|=EP_SOUND_SWAP;
        }
        if((edge&EP_JUMP) && !h.z && !damageTimer) {
            vz=10; ev|=EP_SOUND_JUMP;
        }
        if(h.z || vz) {h.z=std::max(0,h.z+vz);vz=h.z?vz-1:0;}
        int dx=!!(input&EP_RIGHT)-!!(input&EP_LEFT);
        int dy=!!(input&EP_DOWN)-!!(input&EP_UP);
        if(damageTimer) dx=dy=0;
        if(dx && h.punch<7)h.face=dx;
        if(!h.punch && !damageTimer && (input&EP_HIT)){
            h.punch=h.heavy?23:16;
            swing=(swing+1)%100000;
            ev|=EP_SOUND_SWING;
        }
        // Keep the closest unengaged group in view until its encounter ends.
        int limit=layout.width-20;
        for(size_t i=0;i<units.size();++i) {
            const auto &e=units[i];
            if(!foe(e.type) || !e.hp)continue;
            limit=std::min(limit,layout.placed[i].at.x+120);
            if(!h.z && dx && sign(e.x-h.x)==dx && std::abs(e.x-h.x)<=27 &&
               std::abs(e.y-h.y)<17)dx=0;
        }
        int speed=(h.heavy || dy)?2:3;
        if(h.punch>=9 && !h.z)speed=1;
        if((input&EP_HIT) && !h.z) {
            int near=h.heavy?57:49;
            for(auto &e:units)if(e.hp && foe(e.type) && std::abs(h.y-e.y)<21 &&
                                  std::abs(e.x-h.x)<near && e.x!=h.x) {
                near=std::abs(e.x-h.x);
                if(h.punch>13 || h.punch<7)h.face=sign(e.x-h.x);
                if(dx && h.face!=dx)dx=0;
            }
        }
        int nextX=std::min(h.x+dx*speed,limit);
        int slope=view.hasFloor ? 0 : center(nextX)-center(h.x);
        if(pass(nextX,h.y+slope,h)) {
            h.x=nextX;
            h.y+=slope;
        }
        int nextY=h.y+dy*(1+(time%2));
        if(pass(h.x,nextY,h))h.y=nextY;
        h.walk=(dx || dy)?(h.walk+1)%24:0;
        view.phase=0;
        bool engaged=false;
        for(auto &e:units) {
            if(e.flash) --e.flash;
            if(e.stun) --e.stun;
            if(e.cooldown) --e.cooldown;
            if(!e.hp)continue;
            if(e.type==Kind::Belt && !h.z && h.y>=e.y && h.y<=e.y+43 && h.x>=e.x-40 && h.x<=e.x) {
                int x=h.x+(e.x<1900?1:-1);
                if(x<=limit && pass(x,h.y,h)) h.x=x;
            }
            if(!foe(e.type) && e.type!=Kind::Capacitor) continue;
            int diff=e.x-h.x,depth=e.y-h.y;
            int range=diff*h.face;
            if(h.punch>=9 && h.punch<=13 && e.hitBy!=swing && range>=-9 &&
               range<=(h.heavy?57:49) && std::abs(depth)<21 && h.z<24 && !damageTimer) {
                e.hitBy=swing;
                e.flash=10; e.stun=17; e.warning=0; e.cooldown=24;
                e.hp=std::max(0,e.hp-(h.heavy?2:1));
                ev|=EP_SOUND_HIT;
                if(!e.hp) {
                    ev|=EP_STAGE_BREAK; e.flash=21;
                    if(foe(e.type))++view.defeated;
                    else h.hp=std::min(8,h.hp+2);
                    continue;
                }
                if(foe(e.type))e.x=std::clamp(e.x+h.face*7,layout.view.x+18,layout.width-20);
            }
            if(!foe(e.type) || std::abs(diff)>178) continue;
            engaged=true;
            if(e.stun)continue;
            int reach=e.type==Kind::Disc?30:39;
            if(!e.warning) {
                e.face=sign(-diff);
                if(!e.face)e.face=-1;
                if(std::abs(depth)>4 && time%2==0) e.y-=sign(depth);
                bool crowded=false;
                for (const auto &other:units) {
                    if (&other==&e || !other.hp || !foe(other.type)) continue;
                    int space=(e.x-other.x)*sign(diff);
                    if(space>0 && space<33 && std::abs(e.y-other.y)<24)crowded=true;
                }
                if(!crowded && std::abs(diff)>reach-6 && (time%3 || e.type==Kind::Disc))e.x-=sign(diff);
                if(!e.cooldown && std::abs(diff)<=reach && std::abs(depth)<15)
                    e.warning=e.type==Kind::Stander?22:28;
            } else if(!--e.warning) {
                e.cooldown=54;
                if(!h.hurt && h.z<14 && std::abs(diff)<=reach+6 && std::abs(depth)<20) {
                    h.hp=std::max(0,h.hp-1);
                    damageTimer=8; h.hurt=64;
                    ev|=EP_STAGE_DAMAGE;
                    int x=h.x+e.face*8;
                    if(x<=limit && pass(x,h.y,h)) h.x=x;
                }
            }
        }
        if(engaged)view.phase=1;
        if(!h.hp)view.complete=-1;
        if(view.defeated==view.enemies && h.hp) {
            view.phase=2;
            int gx=h.x-layout.gate.x,gy=h.y-layout.gate.y;
            if(gx>2 && gx<50 && gy>7 && gy<16 && h.z==0) {
                view.complete=1;ev|=EP_SOUND_PICK;
            }
        }
        camera.follow(h.x,project(h.x,h.y),layout.width,layout.height);
        sync();
        return ev;
    }
};

// Compact native pixel renderer for the playable preview. The release has
// no loose stage artwork, so only the opening skyline comes from Scene.pop.
struct Board:PixelCanvas {
    const Game &g;
    int cx,cy,t;
    Board(const Game &game,uint8_t *out):PixelCanvas{SW,SH,out},g(game),
        cx(g.camera.x),cy(g.camera.y),t(g.view.tick) {}
    void line(int x,int y,int dx,int dy,int count,RGB c) {
        for(int i=0;i<count;++i)plot(x+i*dx,y+i*dy,c);
    }
    void screw(int x,int y) {
        disk(x,y,3,0x07182a);disk(x,y-1,2,0x91a6a4);
        line(x-1,y,1,-1,3,0x173043);
    }
    void capacitor(int x,int y,int w,int h,bool red) {
        RGB base=red?0x99313d:0x194356;
        RGB rim=red?0xf65941:0x377896;
        RGB shade=red?0x49162a:0x0d2638;
        int hh=w/3;
        oval(x,y,w,hh,ink);box(x-w,y-h,2*w+1,h,ink);
        oval(x,y-1,w-1,hh-1,shade);box(x-w+1,y-h,2*w-1,h,shade);
        box(x-w+3,y-h,w+2,h,base);
        box(x-w/2-2,y-h,5,h,rim);
        box(x-w/2-1,y-h,1,h,red?0xff9982:0x73d1d0);
        oval(x,y-h,w,hh,ink);oval(x,y-h,w-1,hh-1,rim);
        oval(x,y-h,w-2,hh-2,0x90a6ac);
        line(x-5,y-h+2,2,-1,6,0x30475a);line(x-5,y-h-3,2,1,6,0x51606d);
        for(int i=-6;i<=6;i+=2)box(x+5,y-h/2+i,w-8,1,ink);
        box(x-w+1,y-4,2*w-1,2,0x111c2c);
    }
    void backdrop() {
        int parallax=g.camera.backX;
        for(int y=0;y<SH;++y) {
            for(int x=0;x<SW;++x) {
                RGB rgb=0x171835;
                if(!g.sky.empty()) {
                    int u=(x+parallax+26)%320;
                    int v=std::clamp(y+(g.camera.backY-70),0,199);
                    auto p=&g.sky[4*(v*320+u)];
                    rgb=((p[0]*3/5+6)<<16)|((p[1]*3/5+8)<<8)|(p[2]*3/5+19);
                }
                plot(x,y,rgb);
            }
        }
        int lineY=g.center(cx+150)-cy-44;
        for(int i=-2;i<=5;++i) {
            int x=i*84-(cx/2)%84;
            int kind=(i+cx/168)%4;
            if(kind==0) {
                capacitor(x+24,lineY,23,90,false);
                capacitor(x+62,lineY,13,55,true);
            } else if(kind==1) {
                box(x,lineY-58,68,62,ink);box(x+2,lineY-56,64,50,0x334154);
                for(int k=0;k<10;++k) {
                    box(x+4+k*6,lineY-54,4,47,0x182135);
                    box(x+4+k*6,lineY-54,1,47,0x758390);
                }
                box(x+5,lineY-16,57,5,ink);
                for(int j=0;j<8;++j)box(x+8+j*7,lineY-15,4,2,((j+t/8)%8<3)?gold:0x694a36);
            } else if(kind==2) {
                for(int j=0;j<4;++j) {
                    int u=x+18*j;
                    box(u,lineY-33,15,33,ink);box(u+2,lineY-31,10,30,0x264256);
                    box(u+4,lineY-30,3,30,0x528fa4);disk(u+7,lineY-34,5,ink);
                    disk(u+7,lineY-34,4,(j+t/20)%3?0x702c3e:peach);
                }
            }
        }
        // Copper traces, chip contacts and raised edge follow the world,
        // while the distant towers and skyline move at different rates.
        for(int x=0;x<SW;++x) {
            int world=cx+x,edge=g.center(world)-cy-74;
            box(x,edge-10,1,14,ink);
            box(x,edge-9,1,2,world%16<13?0x627685:0x19263a);
            if(world%24<16)box(x,edge-5,1,2,(world/24+t/7)%9<2?cyan:0x356079);
            for(int y=std::max(0,edge);y<SH;++y) {
                int row=y-edge,block=(world+(row/32%2)*32)%64;
                RGB c=row>127?0x0d1b29:(row/32%2?0x174446:0x164042);
                if(block==0 || !(row%32))c=0x102838;
                if(block==1 || row%32==1)c=0x225353;
                if((block>6 && block<35 && (row%32==7 || row%32==10)) ||
                   (block>=35 && block<=44 && (row%32==block-28 || row%32==block-25)) ||
                   (block>=45 && block<62 && (row%32==16 || row%32==19))) c=0x357064;
                if(row>127) c=row<132?0x659085:0x0c1c29;
                if(row>=134 && row<146 && world%16<11)c=world%16<8?0x9c6735:0x412b29;
                plot(x,y,c);
            }
        }
        for(int u=cx/64*64;u<cx+SW;u+=64) {
            int y=g.center(u)-cy;
            screw(u-cx+3,y+46);
            for(int k:{-66,-2}) {
                disk(u-cx+6,y+k,3,0x092932);
                disk(u-cx+6,y+k,2,0xb38842);
                plot(u-cx+6,y+k,0x153441);
            }
        }
        for(int world=(cx/192)*192;world<cx+SW;world+=192) {
            int x=world-cx+58,y=g.center(world+58)-cy;
            for(int o=0;o<=16;o+=8)
                for(int i=-6;i<=6;++i)box(x+o-std::abs(i),y+i,3,1,0x8c9f5e);
        }
    }
    void signal(int x,int y,RGB color) {
        for(int i=0;i<5;++i) box(x-5+i,y+i,11-2*i,1,color);
    }
    void target(const Unit &e,int x,int y) {
        if(e.type==Kind::Disc) {
            int yy=y-18+int(std::sin((t+e.x)*.14)*2);
            oval(x,y,15,4,0x0a202d);
            for(int i:{-1,1}) {
                int s=x+12*i;
                box(s-2,yy+1,5,10,ink);
                disk(s,yy+9,4,ink);disk(s,yy+8,3,0xae4452);
                box(s-2,yy+8,4,1,0xffac75);
            }
            disk(x,yy,13,ink);disk(x,yy-1,12,0xc04853);
            disk(x,yy-2,10,0xf98b58);disk(x,yy-2,8,0x943443);
            for(int i=0;i<4;i++) {
                double a=t*.10+1.5708*i;
                box(x+int(9*std::cos(a))-1,yy+int(9*std::sin(a))-3,3,3,0xffe493);
            }
            box(x-9,yy-5,19,8,ink);
            for(int i:{-1,1}) {
                int ex=x+i*4+e.face;
                box(ex-1,yy-3,3,5,e.warning?white:gold);
                line(ex-2,yy-5-i,1,i,5,ink);
            }
        } else {
            bool elite=e.type==Kind::Stander;
            RGB paint=elite?0xe66266:0x9575ef;
            int yy=y-(elite?32:27)+(t/15)%2;
            oval(x,y,19,4,0x0b202d);
            for(int s:{-1,1}) {
                int u=x+s*9;
                box(u-4,yy+8,8,18,ink);
                box(u-6,y-6,14,8,ink);box(u-4,y-5,10,4,paint);
                box(u-2,yy-19,4,10,ink);disk(u,yy-19,3,gold);
                box(x+15*s-4,yy,9,18,ink);
                disk(x+16*s,yy+13,6,ink);disk(x+16*s,yy+12,5,paint);
            }
            box(x-15,yy-12,31,27,ink);box(x-13,yy-10,27,22,paint);
            box(x-12,yy-9,24,2,violet);box(x-11,yy-5,23,10,ink);
            for(int s:{-1,1}) {
                box(x+s*6+e.face-2,yy-3,5,6,e.warning?white:gold);
                line(x+s*2,yy, s,-1,7,ink);
            }
            for(int i=0;i<4;++i)box(x-7+i*4,yy+7,2,4,ink);
        }
        int bar=y-(e.type==Kind::Disc?40:58);
        box(x-13,bar,26,4,ink); box(x-12,bar+1,24*e.hp/e.started,2,peach);
        if(e.warning) {
            int u=x+e.face*12;
            box(u-2,bar-14,5,8,ink);box(u-1,bar-13,3,7,gold);box(u-1,bar-4,3,2,white);
            if(e.warning<8) {
                int reach=e.type==Kind::Disc?30:39;
                box(x+(e.face<0?-reach:0),y,reach,2,peach);
                disk(x+e.face*reach,y-12,7,peach);disk(x+e.face*reach,y-14,5,gold);
            }
        }
    }
    void unit(const Unit &e) {
        int x=e.x-cx,y=g.project(e.x,e.y)-cy;
        if(x < -72 || x>SW+72 || y< -24 || y>SH+112)return;
        if(e.hp && foe(e.type)) target(e,x,y);
        if(e.type==Kind::Capacitor && e.hp) {
            oval(x,y,19,5,0x08192a);
            capacitor(x,y,16,39,true);
            box(x-7,y-29,14,14,ink);
            box(x-2,y-27,5,10,cyan);box(x-5,y-24,11,4,cyan);
        }
        if(e.type==Kind::Scrap) {
            box(x-4,y-2,9,4,ink);
            for (int j=-3;j<=3;j+=2)plot(x+j,y+2,0xffc979);
            box(x-3,y-2,6,1,0x68817b);
        }
        if(e.type==Kind::Belt) {
            box(x-40,y,41,44,ink);
            for(int j=0;j<40;++j) {
                int shift=(e.x<1900?t:36000-t)/3;
                box(x-39+j,y+2,1,40,((j+shift)%7<2)?0x7d8e9c:0x303a51);
            }
            for(int j=0;j<4;++j)box(x-39+10*j,y,6,2,gold);
        }
        if(e.type==Kind::Gate) {
            const bool open=g.view.remaining==0;
            RGB glow=open?cyan:peach;
            box(x-4,y-64,61,72,ink); box(x,y-60,53,60,open?0x104851:0x425269);
            for(int i=0;i<6;++i) {
                if(!open)box(x,y-52+9*i,53,2,0x1b2035);
                else box(x,y-48+((i*8+t/3)%46),53,1,0x22787a);
                box(x+2+i*8,y-62,6,3,i<g.view.defeated?cyan:peach);
            }
            for(int j:{-6,50}) {
                box(x+j,y-64,9,77,0x364053);box(x+j+2,y-60,4,62,glow);
            }
            box(x+2,y+7,49,10,ink);
            box(x+3,y+8,47,8,glow);
            signal(x+26,y-30+(t/6)%5,white);
        }
        if(e.flash) {
            for(int i=0;i<9;++i) {
                double a=i*.698;
                int r=e.hp?23-e.flash:43-2*e.flash;
                glint(x+int(r*std::cos(a)),y-20+int(r*std::sin(a)),e.flash/6+1,i%2?white:gold);
            }
        }
    }
    void draw(bool transparent) {
        if(transparent)std::memset(pixels,0,SW*SH*4);
        else backdrop();
        const auto &h=g.view.hero;
        for(const auto &e:g.units)if(e.type==Kind::Belt || e.type==Kind::Scrap ||
                                e.type==Kind::Gate || e.y<=h.y)unit(e);
        const int x=h.x-cx, y=g.project(h.x,h.y)-cy;
        if(!h.hurt || (t/3)%3!=0)hero({x,y,h.z,0,h.face,h.heavy,h.punch,h.walk,0},1,t);
        if(h.hurt>54)glint(x-h.face*7,y-20,9,peach);
        for(const auto &e:g.units)if(e.type!=Kind::Belt && e.type!=Kind::Scrap &&
                                e.type!=Kind::Gate && e.y>h.y)unit(e);
        // Edge hint follows the next active group, then the exit.
        Point goal{g.layout.gate.x+26,g.layout.gate.y+11};
        for(const auto &e:g.units) if(foe(e.type) && e.hp) {goal={e.x,e.y};break;}
        int vx=goal.x-h.x,vy=goal.y-h.y;
        if((std::abs(vx)>65 || std::abs(vy)>18 || !g.view.remaining) && !g.view.complete) {
            double angle=std::atan2(vy,vx);
            int mx=std::clamp(x+int(51*std::cos(angle)),13,SW-13);
            int my=std::clamp(y-10+int(40*std::sin(angle)),25,SH-12);
            disk(mx,my,9,ink);
            for(int i=-5;i<=5;++i) {
                double l=4-std::abs(i);
                box(mx+int(l*std::cos(angle)-i*std::sin(angle))-1,
                    my+int(l*std::sin(angle)+i*std::cos(angle))-1,3,3,gold);
            }
        }
    }
};
}
}

void *ep_stage_open(const char *play,char *error,int capacity) {
    using namespace ep;
    auto fail=[&](const char *s){if(error && capacity>0)std::snprintf(error,size_t(capacity),"%s",s);};
    try {
        require(play && *play,"Play 폴더를 선택하세요.");
        auto path=fs::path(play);
        auto raw=readFile(path/"Popple.exe",1578832);
        verifyRetail(raw);
        auto game=std::make_unique<Game>(Retail(raw).load());
        game->loadTerrain(path);
        return game.release();
    } catch(const std::runtime_error &e) {fail(e.what());}
    catch(...) {fail("첫 맵을 읽을 수 없습니다. 데이터 폴더를 확인하세요.");}
    return nullptr;
}
void ep_stage_reset(void *handle) {if(handle)static_cast<ep::Game*>(handle)->reset();}
void ep_stage_close(void *handle) {delete static_cast<ep::Game*>(handle);}
unsigned ep_stage_tick(void *handle,unsigned keys) {
    return handle ? static_cast<ep::Game*>(handle)->tick(keys):0;
}
EPStageState ep_stage_state(const void *handle) {
    return handle?static_cast<const ep::Game*>(handle)->view:EPStageState{};
}
int ep_stage_draw(const void *handle,uint8_t *bytes,int length,int transparent) {
    if(!handle || !bytes || length<EP_STAGE_W*EP_STAGE_H*4)return 0;
    ep::Board(*static_cast<const ep::Game*>(handle),bytes).draw(transparent!=0);
    return 1;
}
