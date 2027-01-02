#include "EPStage.h"
#include "EPMap.hpp"
#include "EPControl.hpp"
#include "EPDisc.hpp"
#include "EPGuard.hpp"
#include "EPNorth.hpp"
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
bool foe(Kind k) { return k==Kind::Condens || k==Kind::Tracer || k==Kind::Diod || k==Kind::Disc || k==Kind::Trans || k==Kind::Stander; }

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
    DiscMotion disc{};
    GuardMotion guard{};
    Diod diod{};
};
// MAP002 DiskSaw slots from createObjects2. A full cycle consists of
// a rest, ten rising frames, a three-frame spin, then ten falling frames.
struct Blade {
    int x,y,drawY,spin,rest,rate;
    int frame(int clock) const {
        int tick=clock%(rest+1+10*rate+spin+1+9*rate);
        if(tick<=rest)return 2606;
        tick-=rest;
        if(tick<=10*rate)return 2606+tick/rate;
        tick-=10*rate;
        if(tick<=spin+1)return 2616+(tick/4)%3;
        return 2619+(tick-spin-1)/rate;
    }
    bool live(int clock) const {int f=frame(clock);return f>=2611 && f<2624;}
};
constexpr Blade blades[]={{761,1284,1163,90,150,2},{802,1275,1156,100,100,1},{850,1284,1164,100,150,2}};

// West bridge. DiskSaw uses the mirrored BACKST2 frames here.
constexpr Blade terminalBlades[]={{150,906,361,95,80,2},{182,906,361,80,70,1},
                                  {214,906,361,110,60,1},{246,906,361,125,50,2}};

struct Game {
    Layout layout;
    Floor floor;
    Bytes sky;
    std::unique_ptr<hd::Pack> pack;
    Control control;
    NorthBattle battle;
    int door=0,passAge=0,keyAge=0,liftDir=1,spawnDelay=0;
    Point walkFrom{},mine{};
    struct Roller {
        int start,y,period,initial;
        int age=0,x=0;
        bool live=false;
        void step() {
            if(++age==period)age=0;
            live=false;
            if(age<25)return;
            // Ramp acceleration in fixed-point units, capped on the flat.
            int n=age-25,accel=std::min(n,80);
            int travel=(initial*n+3*accel*(accel+1)+480*(n-accel))/256;
            x=start-travel;
            live=x>=1632;
        }
    };
    std::array<Roller,3> rollers{};
    void resetRollers() {
        // Keep the retail periods but stagger the first wave for legibility.
        rollers={{{1995,1008,300,96,105},{2010,1040,350,128,0},{2005,1019,250,96,185}}};
    }
    int bladeClock=0,mineAge=0,blast=0;
    int conversationAge=0,rewardAge=0;
    static constexpr int lines[6]={8,18,27,35,45,60};
    int pickupAge=0;
    bool pickupHeld=false;
    static constexpr Point energySpot{670,1350},mineSpot{700,1360};
    // MAP003. Keep the boss room and the entry deck as sibling swaps of
    // MAP002, so any checkpoint can unwind the terrain in reverse order.
    void swapRain() {
        std::swap(layout,pack->rainLayout);
        std::swap(floor,pack->rainFloor);
    }
    struct Hardware {
        int x,y,hp,delay;
        int face=-1,age=0,frame=0,attack=0,stun=0,flash=0,lane=0;
        bool struck=false,reachAttack=false;
        GuardMotion guard{};
    };
    std::array<Hardware,5> hardware{};
    void arriveRain() {
        if(view.bossPhase)swapBoss();
        swapRain();
        auto &h=view.hero;
        const Point p=h.heavy?layout.max:layout.min;
        h={p.x,p.y,0,1,h.heavy,0,0,h.hp,0};
        units.clear();hardware={};control=Control{};motion=MotionState{};
        control.ground=motion.ground=terrain(448).support(p.x,p.y);
        view.mapWidth=layout.width;view.mapHeight=layout.height;
        view.rainPhase=1;view.enemies=11;
        view.bossPhase=view.bossHP=view.defeated=view.crossing=view.passage=0;
        view.phase=view.gateX=view.gateY=view.liftHeight=view.bridgeAge=view.pickupNotice=0;
        damageTimer=passAge=door=0;pickupHeld=false;
        camera={0,710,16,67};
    }
    void rainWave(int phase) {
        view.rainPhase=phase;
        hardware={};
        // createObjects3 places two groups of five at (250,1100)
        // and (397,970). Stagger deployment to leave room to dodge.
        if(phase==4)hardware[0]={428,1096,12,18};
        else if(phase<4) {
            for(int i=0;i<5;++i) {
                hardware[i]={phase==2?250:397,phase==2?1100:970,3,16*i};
                hardware[i].lane=(i%3-1)*9;
            }
        }
    }
    int rideAge=0;
    Point rideStart{};
    void arriveBelts() {
        auto &h=view.hero;
        h={428,1060,0,1,h.heavy,0,0,h.hp,0};
        hardware={};damageTimer=0;control=Control{};
        control.ground=motion.ground=500;
        view.defeated=11;view.enemies=13;view.rainPhase=6;
        camera={286,722,87,67};
    }
    void arriveRainGate() {
        auto &h=view.hero;
        h={850,920,0,-1,h.heavy,0,0,h.hp,0};
        control=Control{};damageTimer=0;
        control.ground=motion.ground=floor.heightAt(h.x,h.y,layout);
        view.defeated=13;view.enemies=20;view.rainPhase=11;
        hardware={};hardware[0]={728,922,10,0,1};
        camera={704,342,192,67};
    }
    void boardRainBelt(int phase) {
        auto &h=view.hero;
        rideStart={h.x,h.y};rideAge=0;view.rainPhase=phase;
        h.face=1;h.walk=h.punch=0;
        control=Control{};control.ground=motion.ground;
    }
    unsigned rideRainBelt(unsigned input) {
        auto &h=view.hero;
        const bool upper=view.rainPhase==10;
        const int start=upper?480:448,end=upper?850:564,lane=upper?960:1048;
        unsigned ev=0;
        ++rideAge;
        if(rideAge<=20) {
            h.x=rideStart.x+(start-rideStart.x)*rideAge/20;
            h.y=rideStart.y+(lane-rideStart.y)*rideAge/20;
            h.z=rideAge*(20-rideAge)/5;
            control.frame=pack->moves[h.heavy].jump[rideAge-1];
        } else if(h.x<end) {
            const bool fast=(input&EP_RIGHT) && (input&EP_TOUCH_RUN);
            const int speed=input&EP_LEFT?0:fast?3:input&EP_RIGHT?2:1;
            h.x=std::min(end,h.x+speed);
            control.frame=fast?(h.heavy?120:124)+rideAge%(h.heavy?32:23):
                speed>1?(h.heavy?30:62)+rideAge%(h.heavy?44:30):0;
        } else {
            --h.y;
            control.frame=(h.heavy?75:93)+rideAge%(h.heavy?44:30);
            if(h.y==(upper?920:1024)) {
                control=Control{};
                if(upper) {
                    if(view.hasRainGate)arriveRainGate();
                    else {view.rainPhase=11;view.complete=1;}
                    ev|=EP_SOUND_PICK;
                } else {
                    view.rainPhase=8;
                    hardware[0]={634,992,4,0};hardware[1]={698,1022,4,0};
                    hardware[0].frame=hardware[1].frame=539;
                }
            }
        }
        if(rideAge>=20)control.ground=motion.ground=floor.heightAt(h.x,h.y,layout);
        camera.x=std::clamp(h.x-142,256,704);
        camera.y=std::clamp(heroY()-138,320,840);
        camera.backX=16+camera.x/4;
        return ev;
    }
    // The upper door is a later connection. The 0x3e disk lies east of
    // the ledge, past the two bolt commanders from ControlEvent3_1.
    void followRainKey() {
        camera.x=std::clamp(view.hero.x-144,960,1408);
        camera.y+=std::clamp(std::clamp(heroY()-138,256,456)-camera.y,-7,7);
        camera.backX=std::min(320,16+camera.x/4);
    }
    void arriveRainKey() {
        auto &h=view.hero;
        h={1120,911,0,1,h.heavy,0,0,h.hp,0};
        hardware={};control=Control{};damageTimer=rideAge=0;
        control.ground=motion.ground=floor.heightAt(h.x,h.y,layout);
        view.defeated=20;view.enemies=30;view.rainPhase=16;
        view.rainKey=view.picking=view.pickupNotice=0;pickupHeld=false;
        camera={976,293,260,67};
    }
    void arriveRainLower() {
        auto &h=view.hero;
        h={1467,865,0,-1,h.heavy,0,0,h.hp,0};
        hardware={};control=Control{};damageTimer=rideAge=0;
        control.ground=motion.ground=floor.heightAt(h.x,h.y,layout);
        view.defeated=view.enemies=30;view.rainPhase=27;
        view.rainKey=1;view.rainSecondKey=0;
        view.picking=view.pickupNotice=0;pickupHeld=false;
        camera={1323,295,320,67};
    }
    void followRainLower() {
        auto &h=view.hero;
        bool low=view.rainPhase>=32;
        int left=low?832:960,top=low?384:256;
        camera.x=std::clamp(h.x-155,left,left+448);
        camera.y=std::clamp(camera.y,top,low?904:456);
        int goal=heroY()-(view.rainPhase==36?115:134);
        camera.y+=std::clamp(std::clamp(goal,top,low?904:456)-camera.y,-9,9);
        camera.backX=std::min(320,16+camera.x/4);
    }
    // Walk on the three decks and the small shelf. Crossing a height
    // discontinuity requires a fresh jump, including the deep last drop.
    bool lowerJumpReady() const {
        int x=view.hero.x;
        switch(view.rainPhase) {
            case 27:return x<=1450;
            case 29:case 33:return true;
            case 31:return x<=1260;
            case 35:return x>=1096 && x<=1145;
            default:return false;
        }
    }
    unsigned lowerTick(unsigned input,unsigned edge) {
        auto &h=view.hero;
        int phase=view.rainPhase;
        if(view.picking)return pickupTick(view.picking);
        if(phase==37) {
            // Shortened lower-platform encounter. X skips the exchange
            // without also collecting the newly revealed key.
            if(++rideAge>=108 || (rideAge>=12 && (edge&EP_HIT))) {
                view.rainPhase=38;rideAge=0;return EP_SOUND_PICK;
            }
            followRainLower();
            return 0;
        }
        if((edge&EP_HIT) && !(edge&(EP_SWAP|EP_JUMP)) && pickupTarget()==9)return pickupTick(9);
        unsigned ev=0;
        if((edge&EP_JUMP) && lowerJumpReady() && !control.airborne()) {
            rideStart={h.x,h.y};rideAge=0;
            h.face=(phase==33 || phase==35)?1:-1;
            control=Control{};h.walk=h.punch=0;
            phase=++view.rainPhase;ev=EP_SOUND_JUMP;
        }
        if(phase>=28 && phase<=36 && !(phase&1)) {
            static constexpr Point landings[]={{1380,878},{1332,935},{1184,965},{1198,1012},{1156,1067}};
            Point end=landings[(phase-28)/2];
            int from=floor.heightAt(rideStart.x,rideStart.y,layout);
            int to=floor.heightAt(end.x,end.y,layout);
            int n=++rideAge,total=phase==36?56:32;
            h.x=rideStart.x+(end.x-rideStart.x)*n/total;
            h.y=rideStart.y+(end.y-rideStart.y)*n/total;
            h.z=n*(total-n)*40/(total*total/4);
            control.frame=pack->moves[h.heavy].jump[(n-1)*32/total];
            control.ground=motion.ground=from+(to-from)*n/total;
            if(n==total) {
                ++view.rainPhase;rideAge=0;
                control.interrupt(h);h.face=-1;
            }
        } else if(!control.airborne() && (edge&EP_SWAP)) {
            control.interrupt(h);h.heavy^=1;ev=EP_SOUND_SWAP;
        } else if(phase!=29 && phase!=33) {
            int dx=!!(input&EP_RIGHT)-!!(input&EP_LEFT);
            int dy=!!(input&EP_DOWN)-!!(input&EP_UP);
            auto deck=terrain(phase==27?1508:phase==31?1500:phase==35?1220:1156);
            deck.rainStairs=true;deck.rainRoute=phase;
            if(dx && !dy && phase==38)dy=h.y>1075?-1:h.y<1060?1:0;
            ev=control.step(h,deck,pack->moves[h.heavy],camera,dx,dy,input,edge);
            motion.ground=control.ground;
        }
        followRainLower();
        return ev;
    }
    // Two short belts lead from the silver key to the motor's platform.
    void arriveRainEast() {
        auto &h=view.hero;
        h={1091,1067,0,1,h.heavy,0,0,h.hp,0};
        hardware={};control=Control{};damageTimer=rideAge=0;
        control.ground=motion.ground=floor.heightAt(h.x,h.y,layout);
        view.defeated=30;view.enemies=38;view.rainPhase=39;
        view.rainKey=view.rainSecondKey=1;
        view.picking=view.pickupNotice=0;pickupHeld=false;
        camera={936,826,250,67};
    }
    void followRainEast() {
        auto &h=view.hero;
        camera.x=std::clamp(h.x-144,832,1984);
        camera.y+=std::clamp(std::clamp(heroY()-132,768,904)-camera.y,-4,4);
        camera.backX=std::min(320,16+camera.x/4);
    }
    unsigned crossRainEast(unsigned input,unsigned edge) {
        auto &h=view.hero;
        int phase=view.rainPhase;
        unsigned ev=0;
        if(phase&1) {
            if((edge&EP_JUMP) && !control.airborne() &&
               h.x>=(phase==39?1136:phase==41?1220:1414)) {
                rideStart={h.x,h.y};rideAge=0;h.face=1;
                control=Control{};h.punch=h.walk=0;
                phase=++view.rainPhase;ev=EP_SOUND_JUMP;
            } else if(!control.airborne() && (edge&EP_SWAP)) {
                control.interrupt(h);h.heavy^=1;ev=EP_SOUND_SWAP;
            } else if(phase==39) {
                auto deck=terrain(1156);
                deck.rainStairs=true;deck.rainRoute=38;
                int dx=!!(input&EP_RIGHT)-!!(input&EP_LEFT);
                int dy=!!(input&EP_DOWN)-!!(input&EP_UP);
                ev=control.step(h,deck,pack->moves[h.heavy],camera,dx,dy,input,edge);
                motion.ground=control.ground;
            } else {
                // Stop at the lip until a new A press. A held across a
                // landing cannot also launch the next jump.
                const int end=phase==41?1242:1434;
                int speed=input&EP_LEFT?0:input&EP_RIGHT?2:1;
                if(h.x==end)speed=0;
                h.x=std::min(end,h.x+speed);
                control.frame=speed?(h.heavy?30:62)+(++rideAge)%(h.heavy?44:30):0;
                control.ground=motion.ground=floor.heightAt(h.x,h.y,layout);
            }
        }
        if(!(phase&1)) {
            static constexpr Point land[]={{1172,1088},{1340,1088},{1570,1090}};
            Point dest=land[(phase-40)/2];
            int from=floor.heightAt(rideStart.x,rideStart.y,layout);
            int to=floor.heightAt(dest.x,dest.y,layout);
            int n=++rideAge,total=phase==44?42:32;
            h.x=rideStart.x+(dest.x-rideStart.x)*n/total;
            h.y=rideStart.y+(dest.y-rideStart.y)*n/total;
            h.z=4*n*(total-n)*46/(total*total);
            control.frame=pack->moves[h.heavy].jump[(n-1)*32/total];
            control.ground=motion.ground=from+(to-from)*n/total;
            if(n==total) {
                control.interrupt(h);++view.rainPhase;rideAge=0;
                if(phase==44)hardware[0]={1752,1114,14,0};
            }
        }
        followRainEast();
        return ev;
    }
    // The stair turn is narrow. Follow the tread centers while Up is held,
    // and leave the two landings free for normal movement and combat.
    // MAP004 is a sibling of the rain map. Swap through MAP002 so
    // resetting or attaching a different pack always unwinds in order.
    void swapCliff() {
        if(layout.cliff && view.cliffPhase>=66)swapTunnel();
        std::swap(layout,pack->cliffLayout);
        std::swap(floor,pack->cliffFloor);
    }
    void arriveCliff() {
        swapRain();swapCliff();
        auto &h=view.hero;
        h={80,2356,0,1,h.heavy,0,0,h.hp,0};
        view.rainPhase=view.upper=view.north=0;
        view.mapWidth=layout.width;view.mapHeight=layout.height;
        trail={};view.pressedMask=view.sinkTicks=0;
        view.cliffPhase=1;view.enemies=6;view.defeated=0;
        camera={0,2000,0,80};
        hardware={};damageTimer=rideAge=0;
        control=Control{};motion=MotionState{};
        control.ground=motion.ground=floor.heightAt(h.x,h.y,layout);
    }
    struct CliffRoute {
        int node=0,step=0,startHeight=0;
        Point start{};
        std::array<int,7> depth{};
        int rockFlash=0,brokenTicks=0;
        Point peel{};
        int peelTime=0,slip=0;
        bool struckRock=false,cell=false;
        int ghostX=285,ghostY=1566,ghostTime=0,repelled=0;
    } trail;
    static constexpr Point pistons[]={{676,2056},{580,2056},{556,1760},{444,1760},{348,1760},
                                      {395,1632},{461,1632}};
    // The two eastern platforms move above a void in FLOOR4.
    int pistonHeight(int i) const {
        return i>=5?747:floor.heightAt(pistons[i].x,pistons[i].y,layout);
    }
    static constexpr Point plates[]={{176,1606},{211,1565},{248,1606}};
    void beginTrail(bool inRoom) {
        auto &h=view.hero;
        view.cliffPhase=inRoom?27:13;
        view.enemies=5;view.defeated=inRoom?5:0;
        view.sinkTicks=view.pressedMask=0;
        if(inRoom)h={166,1647,0,1,h.heavy,0,0,h.hp,0};
        else {h.z=h.walk=h.punch=h.hurt=0;h.face=1;}
        control=Control{};hardware={};trail={};damageTimer=rideAge=0;
        motion.ground=control.ground=floor.heightAt(h.x,h.y,layout);
        camera=inRoom?Camera{46,1032,0,0}:Camera{std::clamp(h.x-130,0,832),2184,0,0};
    }
    void enterTrailPhase(int next) {
        view.cliffPhase=next;
        auto &h=view.hero;
        h.walk=h.punch=h.z=0;
        control=Control{};control.ground=motion.ground;
        trail.node=trail.step=rideAge=view.sinkTicks=damageTimer=0;
        hardware={};
        trail.peelTime=trail.slip=0;
        if(next==14 || next==18 || next==20 || next==40 || next==49 || next==52 || next==61)cliffWave(next);
    }
    // The narrow ledges overlap in projection. Keep their landing points
    // separate from the walkable path on either side of the climb.
    struct TrailNode {int x,y,height;};
    static constexpr TrailNode ascent[]={
        {922,2272,300}, {948,2262,388}, {990,2248,492}, {1036,2243,540},
        {1036,2200,577}, {1036,2160,577}, {996,2120,577}, {964,2104,600},
        {900,2060,626}, {860,2050,626}, {800,2056,600}
    };
    bool atPillars() const {
        return view.cliffPhase==13 && trail.node>=1 && trail.node<=4;
    }
    unsigned climbPillar(unsigned edge) {
        auto &h=view.hero;
        if(!trail.step) {
            h.walk=0;
            if(!(edge&EP_JUMP)) {
                control.frame=(view.tick/3)%(h.heavy?29:61);
                return 0;
            }
            trail.start={h.x,h.y};trail.startHeight=motion.ground;
        }
        const auto goal=ascent[trail.node];
        const int n=++trail.step, duration=36;
        h.x=trail.start.x+(goal.x-trail.start.x)*n/duration;
        h.y=trail.start.y+(goal.y-trail.start.y)*n/duration;
        motion.ground=control.ground=trail.startHeight+(goal.height-trail.startHeight)*n/duration;
        h.z=n*(duration-n)/6;
        control.frame=pack->moves[h.heavy].jump[(n-1)*32/duration];
        if(n==duration) {
            ++trail.node;trail.step=0;
            control.frame=0;
        }
        return n==1?EP_SOUND_JUMP:0;
    }
    template<size_t N>
    void followTrail(const TrailNode (&path)[N],unsigned input,int next) {
        auto &h=view.hero;
        // A small break in the ridge needs an assisted hop. Once launched
        // it finishes even if the player releases the directional control.
        bool hop=view.cliffPhase==19 && trail.node==5;
        if(!(input&(EP_UP|EP_LEFT|EP_RIGHT)) && !(hop && trail.step)) {
            control.frame=h.walk=0;return;
        }
        if(!trail.step) {
            trail.start={h.x,h.y};trail.startHeight=motion.ground;
        }
        auto end=path[trail.node];
        int dx=end.x-trail.start.x,dy=end.y-trail.start.y,dz=end.height-trail.startHeight;
        int length=std::max({1,std::abs(dx),std::abs(dy),std::abs(dy-dz)});
        int n=trail.step=std::min(length,trail.step+((input&EP_TOUCH_RUN)?3:2));
        h.x=trail.start.x+dx*n/length;h.y=trail.start.y+dy*n/length;
        motion.ground=control.ground=trail.startHeight+dz*n/length;
        if(dx)h.face=sign(dx);
        bool north=std::abs(dx)<std::abs(dy-dz) && dy<dz;
        h.walk=1+h.walk%(north?(h.heavy?44:30):30);
        control.frame=(north?(h.heavy?75:93):(h.heavy?30:62))+h.walk-1;
        if(hop) {
            h.z=4*n*(length-n)*33/(length*length);
            control.frame=pack->moves[h.heavy].jump[(n-1)*32/length];
        }
        if(n==length) {
            trail.step=0;
            if(++trail.node==int(N))enterTrailPhase(next);
        }
    }
    static int pistonAt(int phase) {
        return phase==16?0:phase==17?1:phase>=23 && phase<=25?phase-21:phase==31?5:phase==32?6:-1;
    }
    unsigned stepPistons(unsigned edge) {
        auto &h=view.hero;
        int p=view.cliffPhase,under=pistonAt(p),face=p>=30?1:-1;
        unsigned ev=0;
        if(!rideAge) {
            if(under>=0) {
                int elapsed=++view.sinkTicks;
                trail.depth[under]=std::min(50,elapsed/3);
                motion.ground=control.ground=pistonHeight(under)-trail.depth[under];
                if(elapsed>=165) {
                    bool lower=p<=17;
                    h.x=p>=30?325:lower?791:654;h.y=p>=30?1632:lower?2056:1760;
                    motion.ground=floor.heightAt(h.x,h.y,layout);
                    enterTrailPhase(p>=30?30:lower?15:22);
                    h.hurt=54;
                    if(--h.hp==0)view.complete=-1;
                    return EP_STAGE_DAMAGE;
                }
            }
            if(!(edge&EP_JUMP)) {
                h.face=face;control.frame=(view.tick/3)%(h.heavy?29:61);
                return 0;
            }
            rideStart={h.x,h.y};trail.startHeight=motion.ground;
            h.face=face;view.sinkTicks=0;ev=EP_SOUND_JUMP;
        }
        int target=pistonAt(p+1);
        Point goal=target>=0?pistons[target]:p==17?Point{470,2056}:p==25?Point{260,1760}:
                   p==32?Point{527,1620}:p==34?Point{508,1497}:p==36?Point{506,1218}:Point{564,1300};
        int n=++rideAge;
        h.x=rideStart.x+(goal.x-rideStart.x)*n/36;
        h.y=rideStart.y+(goal.y-rideStart.y)*n/36;
        int z=target>=0?pistonHeight(target):floor.heightAt(goal.x,goal.y,layout);
        motion.ground=control.ground=trail.startHeight+(z-trail.startHeight)*n/36;
        h.z=n*(36-n)/6;
        control.frame=pack->moves[h.heavy].jump[(n-1)*32/36];
        if(n==36)enterTrailPhase(p+1);
        return ev;
    }
    void beginCave(bool atPhone) {
        auto &h=view.hero;
        view.pressedMask=7;view.enemies=4;view.defeated=0;view.rockHP=4;
        if(atPhone)h={524,1562,0,1,h.heavy,0,0,h.hp,0};
        h.face=1;trail={};
        motion.ground=floor.heightAt(h.x,h.y,layout);
        enterTrailPhase(atPhone?34:29);
    }
    // Timed jumps across the two spike beds and between the small pillars.
    // Landing heights come from FLOOR4, even where both paths project to
    // the same screen coordinates. Direction input alone never starts a leap.
    struct UpperLeap {int phase;Point goal;int height;};
    static constexpr UpperLeap upperLeaps[]={
        {43,{853,1180},785},{45,{895,1056},828},{46,{881,1012},869},
        {47,{812,1028},927},{51,{477,1126},927},{54,{344,1032},970},{55,{391,995},987},
        {63,{748,916},1042}
    };
    static const UpperLeap *upperLeap(int phase) {
        for(const auto &leap:upperLeaps)if(leap.phase==phase)return &leap;
        return nullptr;
    }
    void beginHeights(bool onGallery,bool direct) {
        auto &h=view.hero;
        if(direct) {
            h=onGallery?Hero{812,1028,0,-1,h.heavy,0,0,8,0}:Hero{564,1300,0,1,h.heavy,0,0,8,0};
            camera={h.x-148,h.y+floor.base-floor.heightAt(h.x,h.y,layout)-124,0,0};
        }
        view.pressedMask=7;view.enemies=6;view.defeated=0;view.rockHP=0;
        trail={};
        motion.ground=floor.heightAt(h.x,h.y,layout);
        enterTrailPhase(onGallery?48:42);
    }
    unsigned climbHeights(const UpperLeap &leap,unsigned edge) {
        auto &h=view.hero;
        const Point goal=leap.goal;
        if(!rideAge) {
            if(goal.x!=h.x)h.face=sign(goal.x-h.x);
            if(!(edge&EP_JUMP)) {
                control.frame=(view.tick/3)%(h.heavy?29:61);
                return 0;
            }
            rideStart={h.x,h.y};trail.startHeight=motion.ground;
        }
        int n=++rideAge,d=(leap.phase==43 || leap.phase==51)?44:36;
        h.x=rideStart.x+(goal.x-rideStart.x)*n/d;
        h.y=rideStart.y+(goal.y-rideStart.y)*n/d;
        int z=floor.heightAt(goal.x,goal.y,layout);
        control.ground=motion.ground=trail.startHeight+(z-trail.startHeight)*n/d;
        h.z=n*(d-n)/6;
        control.frame=pack->moves[h.heavy].jump[(n-1)*32/d];
        if(n==d)enterTrailPhase(leap.phase+1);
        return n==1?EP_SOUND_JUMP:0;
    }
    // MAPBOSS3 starts with three destructible barriers. For each one,
    // approach, collapse and combat occupy three consecutive phases.
    static constexpr int tunnelRock[]={222,548,858};
    static constexpr int waveEnds[]={3,5,8};
    void swapTunnel() {
        std::swap(layout,pack->tunnelLayout);
        std::swap(floor,pack->tunnelFloor);
    }
    void beginTunnel(bool inner,bool direct) {
        auto &h=view.hero;
        swapTunnel();
        int x=inner?708:102;
        h={x,Control::tunnelY(x),0,1,h.heavy,0,0,direct?8:h.hp,0};
        view.mapWidth=layout.width;view.mapHeight=layout.height;
        view.enemies=8;view.defeated=inner?5:0;view.rockHP=4;
        view.dialogue=0;trail={};motion.ground=300;
        enterTrailPhase(inner?72:66);
        camera={std::max(0,x-128),std::min(104,h.y-141),0,0};
    }
    void tunnelCamera() {
        auto &h=view.hero;
        int x=std::clamp(h.x-128,0,1424);
        int y=std::clamp(h.y-141-h.z/4,16,104);
        camera.x+=std::clamp(x-camera.x,-6,6);
        camera.y+=std::clamp(y-camera.y,-4,4);
    }
    void tunnelWave(int group) {
        enterTrailPhase(68+3*group);
        int rock=tunnelRock[group];
        auto spawn=[&](int slot,int dx,int delay) {
            auto &e=hardware[slot];
            e={rock+dx,Control::tunnelY(rock+dx),5,delay};
            e.face=dx<0?1:-1;e.frame=282;e.reachAttack=slot==2;
        };
        spawn(0,68,0);
        spawn(1,155,54);
        if(group!=1)spawn(2,group==0?-86:217,group==0?145:130);
    }
    unsigned fightRoaches(int group,unsigned ev) {
        auto &h=view.hero;
        for(auto &e:hardware) {
            if(e.flash)--e.flash;
            if(!e.hp)continue;
            if(e.delay){--e.delay;continue;}
            int dx=h.x-e.x,dy=h.y-e.y;
            if(control.active && !damageTimer && !e.struck && h.z<38 &&
               -dx*h.face>=-8 && std::abs(dx)<=(h.heavy || control.airborne()?62:53) &&
               std::abs(dy)<=19) {
                e.struck=true;e.flash=8;control.confirm(h);ev|=EP_SOUND_HIT;
                if(control.chain>=3)ev|=EP_STAGE_HEAVY;
                e.hp=std::max(0,e.hp-(control.airborne()?3:control.damage+1));
                e.attack=0;e.stun=18;
                if(!e.hp) {
                    if(group!=3)++view.defeated;
                    e.flash=21;ev|=EP_STAGE_BREAK;continue;
                }
            }
            if(e.stun) {
                e.frame=804+(18-e.stun--);continue;
            }
            if(e.attack) {
                // Wind up facing the original target, then commit to a
                // single strike. The third roach has a longer reach.
                int n=e.attack++;
                bool longArm=e.reachAttack;
                if(n<=18)e.frame=282+(n-1)%8;
                else e.frame=longArm?1132+n-19:837+(n-19)/2;
                int live=longArm?33:28;
                if(n==live && !h.hurt && dx*e.face>=-6 && dx*e.face<=(longArm?80:43) &&
                   std::abs(dy)<14 && h.z<22) {
                    h.hurt=70;damageTimer=9;ev|=EP_STAGE_DAMAGE;
                    if(!control.airborne())control.interrupt(h);
                    if(!--h.hp){view.complete=-1;return ev;}
                }
                if(n==(longArm?66:42)) {
                    // Close in after the long strike instead of repeatedly
                    // attacking from just outside Min's punching distance.
                    e.attack=0;e.reachAttack=false;
                }
                continue;
            }
            if(dx)e.face=sign(dx);
            int range=e.reachAttack?61:30;
            if(std::abs(dx)<=range && std::abs(dy)<=5) {
                e.attack=1;e.frame=282;continue;
            }
            int nx=e.x+(std::abs(dx)>range?e.face:0);
            int ny=e.y+sign(dy);
            if(floor.heightAt(nx,ny,layout)!=300)ny=Control::tunnelY(nx);
            e.x=nx;e.y=ny;e.frame=19+(e.age++/2)%42;
        }
        if(group!=3 && view.defeated==waveEnds[group] && !control.airborne() && !h.punch &&
           std::none_of(hardware.begin(),hardware.end(),[](auto &e){return e.flash!=0;})) {
            enterTrailPhase(69+3*group);
            view.rockHP=group<2?4:0;
            ev|=EP_SOUND_PICK;
        }
        return ev;
    }
    // MAPBOSS3. All coordinates below are on the 320x200 PC projection.
    // The three sockets use the wall plane. The two rows of emitters use
    // the floor plane and share their projected endpoints with hit testing.
    struct Machine {
        int hp[3]={24,24,24},flash[3]={},ring[3]={};
        int age=0,wave=0,port=0,offset=0,zap=-1;
        bool struck=false;
        static constexpr Point socket[]={{1680,123},{1654,160},{1694,185}};
        static constexpr int rear=159,front=239;
        int beamX(int i,int y) const {
            return 1294+40*(port+i)+offset*(y-rear)/(front-rear);
        }
        bool contact(int x,int y) const {
            for(int i=0;i<2;++i)if(std::abs(x-beamX(i,std::min(front,y)))<=20)return true;
            return false;
        }
        void aim(const EPStagePlayer &h) {
            offset=(wave%2)?80:0;
            port=std::clamp((h.x-1294-offset*(std::min(front,h.y)-rear)/(front-rear)+20)/40,1,7);
            // Alternate which side of the player the second beam covers.
            if((wave/2)%2 && port>1)--port;
            zap=-1;
            if(wave%3==2) {
                zap=(wave/3)%3;
                while(!hp[zap])zap=(zap+1)%3;
            }
        }
        int cue() const {
            // A standing jump clears the full pulse if timed before firing.
            if(age>=60 && age<76)return 2;
            return age>=8 && age<60?1:0;
        }
    } machine;
    void beginMachine(bool retry) {
        machine=Machine{};
        auto &h=view.hero;
        h={retry?1510:1390,208,0,1,h.heavy,0,0,h.hp,0};
        view.enemies=3;view.defeated=0;view.bossHP=72;
        view.rockHP=view.dialogue=conversationAge=0;
        motion.ground=300;
        enterTrailPhase(retry?79:77);
        camera={retry?1424:1262,68,0,0};
    }
    void machineCamera() {
        auto &h=view.hero;
        int target=std::clamp(h.x-94,1248,1424);
        camera.x+=std::clamp(target-camera.x,-5,5);
        camera.y+=std::clamp(68-h.z/5-camera.y,-2,2);
    }
    unsigned machineTick(unsigned input,unsigned edge) {
        auto &h=view.hero;
        auto &m=machine;
        int p=view.cliffPhase;
        for(int &f:m.flash)if(f)--f;
        for(int &n:m.ring)if(n)--n;
        if(p==80) {
            int n=++trail.step;
            if(n==220)view.complete=1;
            return (n==45 || n==94 || n==143)?EP_STAGE_BREAK:0;
        }
        if(p==78) {
            ++conversationAge;
            control.frame=(view.tick/3)%(h.heavy?29:61);
            // Give the two alternating alarm bubbles shorter dwell times.
            bool alarm=view.dialogue>1 && view.dialogue<view.encounterLines;
            if(conversationAge>=(alarm?32:104) ||
               (conversationAge>=12 && (edge&(EP_HIT|EP_JUMP)))) {
                conversationAge=0;
                if(view.dialogue<view.encounterLines) {
                    ++view.dialogue;return EP_STAGE_TALK;
                }
                view.dialogue=0;enterTrailPhase(79);
                return EP_BOSS_ARRIVE;
            }
            return 0;
        }
        auto deck=terrain(1628);
        deck.cliffRoute=p;deck.tunnelLeft=1272;
        if(p==77) {
            control.step(h,deck,pack->moves[h.heavy],camera,1,0,EP_RIGHT,0);
            machineCamera();
            if(h.x<1510)return 0;
            enterTrailPhase(78);view.dialogue=1;
            return EP_STAGE_TALK;
        }
        unsigned ev=0;
        if(h.hurt)--h.hurt;
        if(damageTimer)--damageTimer;
        if(!damageTimer && (edge&EP_SWAP) && !control.airborne()) {
            control.interrupt(h);h.heavy^=1;ev|=EP_SOUND_SWAP;
        }
        int dx=!!(input&EP_RIGHT)-!!(input&EP_LEFT),dy=!!(input&EP_DOWN)-!!(input&EP_UP);
        if(!damageTimer || control.airborne()) {
            if(!h.punch && !control.airborne() && (input&EP_HIT) && dx)h.face=dx;
            bool running=control.running();
            ev|=control.step(h,deck,pack->moves[h.heavy],camera,damageTimer?0:dx,damageTimer?0:dy,
                             damageTimer?0:input,damageTimer?0:edge);
            if(!running && control.running())++view.runs;
            if(ev&EP_STAGE_RUN){if(control.longHop)++view.longJumps;else ++view.shortJumps;}
            motion.ground=control.ground;
        }
        machineCamera();
        if(ev&EP_SOUND_SWING) {
            m.struck=false;
            for(auto &e:hardware)e.struck=false;
        }
        if(++m.age==1)m.aim(h);
        if(m.age==60)ev|=EP_BOSS_SLAM;
        if(m.age>=(view.defeated?148:174)) {
            m.age=0;m.wave=(m.wave+1)%36;m.zap=-1;
        }
        // Air strikes reach the top fan. Ground attacks use the player's
        // depth, so a held combo cannot sweep through all three targets.
        int target=control.airborne()?0:h.y>=220?2:1;
        bool inReach=h.x>=1596 && h.face>0 && (target!=0 || (h.z>=12 && h.y<224));
        if(control.active && !damageTimer && !m.struck && inReach && m.hp[target]) {
            int damage=std::min(m.hp[target],target==0?3:control.damage+1);
            m.hp[target]-=damage;view.bossHP-=damage;
            m.struck=true;m.flash[target]=10;
            control.confirm(h);ev|=EP_SOUND_HIT;
            if(!m.hp[target]) {
                ev|=EP_STAGE_BREAK;m.ring[target]=42;
                if(m.zap==target)m.zap=-1;
                ++view.defeated;
                if(!view.bossHP) {
                    h.hurt=0;enterTrailPhase(80);machineCamera();
                    return ev|EP_BOSS_CLEAR;
                }
                if(view.defeated==2) {
                    for(int i=0;i<5;++i) {
                        auto &e=hardware[i];
                        e={std::max(1276,h.x-236-i*12),184+(i*29)%60,4,40*i};
                        e.face=1;e.frame=282;
                    }
                }
            }
        }
        bool arc=m.zap>=0 && h.x>=1582 && m.cue()==2;
        if(!h.hurt && h.z<20 && (arc || (m.cue()==2 && m.contact(h.x,h.y)))) {
            h.hurt=78;damageTimer=10;ev|=EP_STAGE_DAMAGE;
            if(!control.airborne())control.interrupt(h);
            if(!--h.hp){view.complete=-1;return ev;}
        }
        return fightRoaches(3,ev);
    }
    unsigned tunnelTick(unsigned input,unsigned edge) {
        auto &h=view.hero;
        int p=view.cliffPhase;
        if(h.hurt)--h.hurt;
        if(damageTimer)--damageTimer;
        if(trail.rockFlash)--trail.rockFlash;
        if(p==76) {
            if(++trail.step>=54) {
                if(view.hasMachine)beginMachine(false);
                else view.complete=1;
            }
            return 0;
        }
        int group=std::min(2,(p-66)/3),rock=tunnelRock[group];
        bool barrier=p<75 && (p-66)%3==0;
        if(p<75 && (p-66)%3==1) {
            if(++trail.step>=50)tunnelWave(group);
            return 0;
        }
        unsigned ev=0;
        if(!damageTimer && (edge&EP_SWAP) && !control.airborne()) {
            control.interrupt(h);h.heavy^=1;ev|=EP_SOUND_SWAP;
        }
        auto deck=terrain(p==75?1408:barrier?rock-41:rock+222);
        deck.cliffRoute=p;
        deck.tunnelLeft=barrier?(group?tunnelRock[group-1]-94:24):rock-94;
        int dx=!!(input&EP_RIGHT)-!!(input&EP_LEFT),dy=!!(input&EP_DOWN)-!!(input&EP_UP);
        if((input&EP_HIT) && !h.punch && !control.airborne()) {
            if(barrier)h.face=1;
            int near=66;
            for(auto &e:hardware)if(e.hp && !e.delay && h.x!=e.x && std::abs(h.x-e.x)<near) {
                near=std::abs(h.x-e.x);h.face=sign(e.x-h.x);
            }
        }
        if(!damageTimer || control.airborne()) {
            bool running=control.running();
            ev|=control.step(h,deck,pack->moves[h.heavy],camera,damageTimer?0:dx,damageTimer?0:dy,
                             damageTimer?0:input,damageTimer?0:edge);
            if(!running && control.running())++view.runs;
            if(ev&EP_STAGE_RUN){if(control.longHop)++view.longJumps;else ++view.shortJumps;}
            motion.ground=control.ground;
        }
        if(ev&EP_SOUND_SWING) {
            trail.struckRock=false;
            for(auto &e:hardware)e.struck=false;
        }
        if(barrier) {
            if(control.active && !trail.struckRock && h.face>0 && h.x>=rock-78 && h.z<55) {
                trail.struckRock=true;trail.rockFlash=9;
                control.confirm(h);ev|=EP_SOUND_HIT;
                if(!--view.rockHP) {
                    enterTrailPhase(p+1);ev|=EP_STAGE_BREAK;
                }
            }
        } else if(p==75) {
            if(!trail.cell && !control.airborne() && std::abs(h.x-1212)<19 && std::abs(h.y-210)<16) {
                trail.cell=true;h.hp=std::min(8,h.hp+2);ev|=EP_SOUND_PICK;
            }
            if(h.x>=1388 && !control.airborne() && !h.punch) {
                enterTrailPhase(76);ev|=EP_SOUND_PICK;
            }
        } else ev=fightRoaches(group,ev);
        tunnelCamera();
        return ev;
    }
    void beginEncounter(bool battle,bool direct) {
        auto &h=view.hero;
        if(direct) {
            h=Hero{battle?584:548,battle?1004:1008,0,1,h.heavy,0,0,8,0};
            camera={h.x-148,0,0,0};
        }
        view.pressedMask=7;view.rockHP=0;
        view.enemies=4;view.defeated=view.dialogue=conversationAge=0;
        trail={};motion.ground=floor.heightAt(h.x,h.y,layout);
        enterTrailPhase(battle?61:58);
        if(direct)camera.y=heroY()-124;
    }
    unsigned encounterTick(unsigned input,unsigned edge) {
        int p=view.cliffPhase;
        if(p==58) {
            static constexpr TrailNode approach[]={{584,1004,1002}};
            followTrail(approach,input&(EP_RIGHT|EP_TOUCH_RUN),59);
            if(view.cliffPhase==59) {
                view.dialogue=1;
                return EP_STAGE_TALK;
            }
        } else if(p==59) {
            // A held attack must not advance through multiple lines.
            conversationAge=std::min(120,conversationAge+1);
            control.frame=(view.tick/3)%(view.hero.heavy?29:61);
            if(conversationAge>=12 && (edge&(EP_HIT|EP_JUMP))) {
                conversationAge=0;
                if(view.dialogue<view.encounterLines) {
                    ++view.dialogue;return EP_STAGE_TALK;
                }
                view.dialogue=0;enterTrailPhase(60);
            }
        } else if(p==60) {
            if(++trail.step>=100) {
                enterTrailPhase(61);return EP_STAGE_AMBUSH;
            }
        } else if(p==62) {
            const TrailNode approach[]={{view.hero.x,1001,1002},{679,1001,1002},
                                        {713,975,1002},{690,945,1002}};
            followTrail(approach,input&(EP_UP|EP_TOUCH_RUN),63);
        } else if(p==64) {
            static constexpr TrailNode gate[]={{760,890,1042},{760,874,1042}};
            followTrail(gate,input&(EP_UP|EP_TOUCH_RUN),65);
            if(view.cliffPhase==65)return EP_SOUND_PICK;
        } else if(p==65 && ++trail.step>=50) {
            if(view.hasTunnel)beginTunnel(false,false);
            else view.complete=1;
        }
        return 0;
    }
    unsigned heightsTick(unsigned input,unsigned edge) {
        int p=view.cliffPhase;
        if(auto leap=upperLeap(p))return climbHeights(*leap,edge);
        unsigned run=input&EP_TOUCH_RUN;
        if(p==42) {
            static constexpr TrailNode east[]={{670,1300,785},{716,1260,785}};
            followTrail(east,run|(input&EP_RIGHT),43);
        } else if(p==44) {
            static constexpr TrailNode foot[]={{895,1130,789}};
            followTrail(foot,run|(input&EP_UP),45);
        } else if(p==48) {
            static constexpr TrailNode gallery[]={{775,1064,931},{701,1104,927}};
            followTrail(gallery,run|(input&EP_LEFT),49);
        } else if(p==50) {
            static constexpr TrailNode column[]={{614,1120,927}};
            followTrail(column,run|(input&EP_LEFT),51);
        } else if(p==53) {
            static constexpr TrailNode west[]={{360,1126,927}};
            followTrail(west,run|(input&EP_LEFT),54);
        } else if(p==56) {
            static constexpr TrailNode ridge[]={{457,1002,1002},{548,1008,1002}};
            followTrail(ridge,run|(input&EP_RIGHT),57);
            if(view.cliffPhase==57)return EP_SOUND_PICK;
        } else if(p==57 && ++trail.step==54) {
            if(view.hasEncounter)beginEncounter(false,false);
            else view.complete=1;
        } else if(p>=58)return encounterTick(input,edge);
        return 0;
    }
    unsigned trailTick(unsigned input,unsigned edge) {
        int p=view.cliffPhase;
        for(int i=0;i<7;++i)if((i!=pistonAt(p) || rideAge) && trail.depth[i])--trail.depth[i];
        unsigned ev=0;
        if(p==13) {
            if(atPillars())ev=climbPillar(edge);
            else followTrail(ascent,input,14);
        } else if(p==19) {
            static constexpr TrailNode bend[]={{406,2056,602},{370,2050,622},{338,2042,602},
                {313,2025,572},{291,2018,546},{261,1983,626},{268,1960,626},{285,1930,635},
                {296,1900,635},{350,1900,627},{440,1900,627},{480,1900,634},{552,1912,627}};
            followTrail(bend,input,20);
        } else if(p==21) {
            static constexpr TrailNode ridge[]={{633,1912,627},{653,1894,627},{654,1850,641},
                                                {654,1810,651},{654,1760,667}};
            followTrail(ridge,input,22);
        } else if(p==26) {
            static constexpr TrailNode climb[]={{242,1728,668},{206,1700,696},{136,1690,707},
                                                {95,1663,747},{109,1648,747},{166,1647,747}};
            followTrail(climb,input,27);
        } else if(p==28) {
            if(++trail.step==72) {
                if(view.hasCave)beginCave(false);
                else view.complete=1;
            }
        } else if(p==29) {
            static constexpr TrailNode exit[]={{282,1632,747},{325,1632,747}};
            followTrail(exit,input&EP_RIGHT,30);
        } else if(p==33) {
            static constexpr TrailNode phone[]={{524,1562,764}};
            followTrail(phone,input&EP_UP,34);
            if(view.cliffPhase==34)ev=EP_SOUND_PICK;
        } else if(p==35) {
            static constexpr TrailNode pass[]={{452,1440,785},{452,1400,785},{449,1340,785},{532,1304,785}};
            followTrail(pass,input&EP_UP,36);
        } else if(p==41) {
            if(++trail.step==54) {
                if(view.hasHeights)beginHeights(false,false);
                else view.complete=1;
            }
        } else if(p>=42)ev=heightsTick(input,edge);
        else ev=stepPistons(edge);
        cliffCamera();
        return ev;
    }
    unsigned switchTick() {
        auto &h=view.hero;
        unsigned ev=0;
        if(!control.airborne() && !h.z && !damageTimer)for(int i=0;i<3;++i) {
            if(!(view.pressedMask&(1<<i)) && std::abs(h.x-plates[i].x)<=15 &&
               std::abs(h.y-plates[i].y)<=11) {
                view.pressedMask|=1<<i;ev|=EP_SOUND_PICK;
                if(view.pressedMask==7) {
                    enterTrailPhase(28);
                    return ev;
                }
            }
        }
        // A translucent pursuer warns before contact. A punch drives it off
        // long enough to cross the room, without resetting any pressed plates.
        auto &s=trail;
        ++s.ghostTime;
        if(s.repelled) {--s.repelled;return ev;}
        int dx=h.x-s.ghostX,dy=h.y-s.ghostY;
        if(control.active && std::abs(dx)<58 && std::abs(dy)<22 && dx*h.face<9) {
            s.repelled=115;
            s.ghostX=std::clamp(s.ghostX+h.face*48,110,310);
            control.confirm(h);return ev|EP_SOUND_HIT;
        }
        if(s.ghostTime%2==0) {
            s.ghostX+=sign(dx);
            s.ghostY+=sign(dy);
        }
        if(s.ghostTime%144==0 && !h.hurt && std::abs(dx)<28 && std::abs(dy)<16 && h.z<18) {
            damageTimer=9;h.hurt=66;
            if(!control.airborne())control.interrupt(h);
            if(--h.hp==0)view.complete=-1;
            ev|=EP_STAGE_DAMAGE;
        }
        return ev;
    }
    void cliffCamera() {
        if(view.cliffPhase>=77){machineCamera();return;}
        if(view.cliffPhase>=66){tunnelCamera();return;}
        auto &h=view.hero;
        if(view.cliffPhase>=13) {
            int p=view.cliffPhase;
            bool west=(p>=14 && p<=18) || (p>=22 && p<=25) || (p>=47 && p<=54);
            bool room=p==27 || p==28;
            int x=room?46:std::clamp(h.x-(west?192:148),0,p>=42?704:832);
            int y=room?1032:std::clamp(heroY()-124-h.z/3,p>=42?0:p>=29?480:960,2200);
            if(p>=58 && p<=60) {x=484;y=116;}
            camera.x+=std::clamp(x-camera.x,-6,6);
            camera.y+=std::clamp(y-camera.y,-8,8);
            return;
        }
        camera.x+=std::clamp(std::clamp(h.x-130,0,832)-camera.x,-6,6);
        camera.y+=std::clamp(std::clamp(heroY()-124-h.z/2,1600,2200)-camera.y,-12,12);
    }
    int cliffBank(const Hardware &e) const {
        if(view.cliffPhase==49 || view.cliffPhase==52 || view.cliffPhase==61)return e.guard.stander?4:3;
        return view.cliffPhase==6 || view.cliffPhase==40?6:view.cliffPhase==8?8:3;
    }
    void cliffWave(int phase) {
        view.cliffPhase=phase;
        hardware={};
        if(phase==61) {
            hardware[0]={488,1006,6,0};hardware[1]={724,1009,6,48};
            hardware[2]={736,1003,6,140};hardware[3]={482,1013,7,228};
        } else if(phase==49) {
            hardware[0]={611,1106,6,0};hardware[1]={730,1128,5,66};hardware[2]={610,1126,6,145};
        } else if(phase==52) {
            hardware[0]={383,1121,6,0};hardware[1]={509,1108,6,64};hardware[2]={382,1130,6,135};
        }
        if(phase==40) {
            hardware[0]={648,1306,6,0};hardware[1]={451,1314,6,72};
            hardware[2]={657,1297,6,180};hardware[3]={433,1308,6,260};
        }
        if(phase==14)hardware[0]={763,2056,7,0};
        if(phase==18) {
            hardware[0]={416,2056,7,0};hardware[1]={408,2060,7,36};
        }
        if(phase==20) {
            hardware[0]={620,1916,8,0};hardware[1]={651,1921,8,35};
        }
        if(phase==3)hardware[0]={303,2362,8,0};
        if(phase==6)hardware[0]={536,2360,8,0};
        if(phase==8)hardware[0]={793,2242,10,0};
        if(phase==11)for(int i=0;i<3;++i)hardware[i]={994+10*i,2304+6*i,7,32*i};
        for(auto &e:hardware)if(e.hp) {
            bool guard=((phase==49 || phase==52 || phase==61) && &e==&hardware[1]) ||
                       (phase==61 && &e==&hardware[3]);
            e.guard.configure(guard?Kind::Stander:phase==6 || phase==40?Kind::Tracer:phase==8?Kind::Condens:Kind::Trans,e.x);
            e.frame=e.guard.frame;
        }
    }
    // Each jump starts on a fresh A press. The final drop is much
    // taller than the two gaps, so the camera gets a longer descent.
    void cliffFlight() {
        auto &h=view.hero;
        const int p=view.cliffPhase;
        Point goal=p==2?Point{268,2363}:p==5?Point{444,2363}:p==7?Point{620,2320}:Point{905,2308};
        if(!rideAge) {
            rideStart={h.x,h.y};control=Control{};h.face=1;h.walk=h.punch=0;
        }
        int n=++rideAge,d=p==10?54:36;
        int a=floor.heightAt(rideStart.x,rideStart.y,layout),b=floor.heightAt(goal.x,goal.y,layout);
        h.x=rideStart.x+(goal.x-rideStart.x)*n/d;
        h.y=rideStart.y+(goal.y-rideStart.y)*n/d;
        control.ground=motion.ground=a+(b-a)*n/d;
        h.z=4*n*(d-n)*(p==10?88:55)/(d*d);
        control.frame=pack->moves[h.heavy].jump[(n-1)*32/d];
        cliffCamera();
        if(n==d) {
            control.interrupt(h);rideAge=0;
            if(p==7)view.cliffPhase=12;
            else cliffWave(p+1);
        }
    }
    unsigned cliffTick(unsigned input,unsigned edge) {
        if(view.cliffPhase>=77)return machineTick(input,edge);
        if(view.cliffPhase>=66)return tunnelTick(input,edge);
        auto &h=view.hero;
        const int p=view.cliffPhase;
        if(h.hurt)--h.hurt;
        if(damageTimer)--damageTimer;
        if(trail.rockFlash)--trail.rockFlash;
        if(trail.brokenTicks)--trail.brokenTicks;
        if(p>=13 && p!=14 && p!=18 && p!=20 && p!=27 && p!=37 && p!=38 && p!=40 && p!=49 && p!=52 && p!=61)
            return trailTick(input,edge);
        if(p==37 || p==38) {
            input&=EP_LEFT|EP_RIGHT|EP_TOUCH_MOVE|EP_TOUCH_RUN|EP_HIT|EP_SWAP;
            edge&=input;
            if(p==37 && (input&EP_HIT))h.face=1;
        }
        if(p==2 || p==5 || p==7 || p==10) {cliffFlight();return 0;}
        if(p==12) {
            // Guide the bend around the stump, one step per tick.
            if(!(input&(EP_UP|EP_RIGHT))) {h.walk=control.frame=0;return 0;}
            static constexpr Point path[]={{644,2300},{664,2240},{739,2240}};
            auto goal=path[rideAge];
            h.x+=sign(goal.x-h.x);h.y+=sign(goal.y-h.y);
            h.walk=1+h.walk%(h.heavy?44:30);
            control.frame=(h.heavy?75:93)+h.walk-1;
            motion.ground=control.ground=floor.heightAt(h.x,h.y,layout);
            cliffCamera();
            if(h.x==goal.x && h.y==goal.y && ++rideAge==3) {
                rideAge=0;control.interrupt(h);cliffWave(8);
            }
            return 0;
        }
        bool ready=(p==1 && h.x>=112) || (p==4 && h.x>=284) ||
                   (p==6 && view.defeated==2 && h.x>=520) || (p==9 && h.x>=772);
        if(ready && (edge&EP_JUMP) && !h.punch && !damageTimer && !control.airborne()) {
            ++view.cliffPhase;cliffFlight();return EP_SOUND_JUMP;
        }
        int dx=!!(input&EP_RIGHT)-!!(input&EP_LEFT),dy=!!(input&EP_DOWN)-!!(input&EP_UP);
        int limit=p==1?151:p<=4?319:p<=6?552:p<=9?803:1016;
        if(p==14)limit=806;
        if(p==18)limit=486;
        if(p==20)limit=652;
        if(p==27)limit=314;
        if(p==37)limit=522;
        if(p==38)limit=590;
        if(p==40)limit=665;
        if(p==49)limit=731;
        if(p==52)limit=508;
        if(p==61)limit=744;
        auto deck=terrain(limit);
        deck.cliffRoute=p;
        unsigned ev=0;
        if(!damageTimer || control.airborne()) {
            if((input&EP_HIT) && !h.punch && !control.airborne()) {
                int near=65;
                for(auto &e:hardware) {
                    int gap=std::abs(h.x-e.x);
                    if(e.hp && !e.delay && gap && gap<near) {near=gap;h.face=sign(e.x-h.x);}
                }
            }
            bool running=control.running();
            ev=control.step(h,deck,pack->moves[h.heavy],camera,damageTimer?0:dx,damageTimer?0:dy,
                            damageTimer?0:input,damageTimer?0:edge);
            if(!running && control.running())++view.runs;
            if(ev&EP_STAGE_RUN) {if(control.longHop)++view.longJumps;else ++view.shortJumps;}
            if(ev&EP_SOUND_SWING)for(auto &e:hardware)e.struck=false;
            motion.ground=control.ground;
        }
        if(p==61 && h.y>=1009 && std::abs(h.x-638)<=25 && !h.hurt && h.z<10) {
            h.hurt=66;damageTimer=9;ev|=EP_STAGE_DAMAGE;
            if(!control.airborne())control.interrupt(h);
            if(!--h.hp){view.complete=-1;return ev;}
        }
        if(trail.peelTime) {
            --trail.peelTime;
            if(!control.airborne() && !h.hurt && std::abs(h.x-trail.peel.x)<=10 &&
               std::abs(h.y-trail.peel.y)<=7) {
                trail.peelTime=0;trail.slip=damageTimer=18;
                control.interrupt(h);
            }
        }
        if(trail.slip) {
            control.move(h,deck,h.face*trail.slip*25,0);
            control.frame=(h.heavy?30:62)+(18-trail.slip);
            motion.ground=control.ground;
            --trail.slip;
        }
        for(auto &e:hardware) {
            if(e.flash)--e.flash;
            if(!e.hp)continue;
            if(e.delay) {--e.delay;continue;}
            int gap=std::abs(h.x-e.x);
            if(control.active && !damageTimer && !e.struck && std::abs(h.y-e.y)<=18 &&
               (e.x-h.x)*h.face>=-8 && gap<=(h.heavy || control.airborne()?62:53) &&
               std::abs(motion.ground+h.z-floor.heightAt(e.x,e.y,layout))<42) {
                e.struck=true;e.flash=8;control.confirm(h);ev|=EP_SOUND_HIT;
                if(control.chain>=3)ev|=EP_STAGE_HEAVY;
                e.hp=std::max(0,e.hp-(control.airborne()?3:control.damage+1));
                if(!e.hp) {
                    if((p==49 || p==52) && !e.guard.stander) {
                        trail.peel={e.x,e.y};trail.peelTime=210;
                    }
                    ++view.defeated;ev|=EP_STAGE_BREAK;continue;
                }
                e.guard.enter(GuardMotion::State::Recoil);
            }
            bool hit=e.guard.step(e.x,e.y,e.face,floor,layout,pack->cast[cliffBank(e)],h,control.ground,true,false);
            e.frame=e.guard.frame;
            if(hit) {
                h.hurt=66;damageTimer=9;--h.hp;ev|=EP_STAGE_DAMAGE;
                if(!control.airborne())control.interrupt(h);
                if(!h.hp){view.complete=-1;break;}
            }
        }
        if(p==27)ev|=switchTick();
        if(p==37) {
            if(ev&EP_SOUND_SWING)trail.struckRock=false;
            if(control.active && !trail.struckRock && h.face>0 && h.x>=500) {
                trail.struckRock=true;trail.rockFlash=8;
                control.confirm(h);ev|=EP_SOUND_HIT;
                if(!--view.rockHP) {
                    trail.brokenTicks=32;
                    enterTrailPhase(38);ev|=EP_STAGE_BREAK;
                }
            }
        } else if(p==38 && h.x>=560 && !trail.brokenTicks) {
            h.hp=std::min(8,h.hp+2);
            enterTrailPhase(39);ev|=EP_SOUND_PICK;
        } else if(p==40 && view.defeated==view.enemies && !control.airborne() && !h.punch) {
            enterTrailPhase(41);ev|=EP_SOUND_PICK;
        } else if(((p==49 && view.defeated==3) || (p==52 && view.defeated==6) ||
                   (p==61 && view.defeated==4)) &&
                  !control.airborne() && !h.punch) {
            enterTrailPhase(p+1);ev|=EP_SOUND_PICK;
        }
        if(!control.airborne() && !h.punch && ((p==14 && view.defeated==1) ||
           (p==18 && view.defeated==3) || (p==20 && view.defeated==5)))enterTrailPhase(p+1);
        if(p==3 && view.defeated==1)view.cliffPhase=4;
        if(p==8 && view.defeated==3)view.cliffPhase=9;
        if(p==11 && view.defeated==6 && !control.airborne() && !h.punch) {
            if(view.hasSwitches)beginTrail(false);
            else view.complete=1;
            ev|=EP_SOUND_PICK;
        }
        cliffCamera();
        return ev;
    }
    void arriveSummit() {
        auto &h=view.hero;
        h={2104,1090,0,1,h.heavy,0,0,h.hp,0};
        hardware={};control=Control{};damageTimer=rideAge=0;
        control.ground=motion.ground=floor.heightAt(h.x,h.y,layout);
        view.rainPhase=50;view.enemies=47;view.defeated=38;
        view.rainKey=view.rainSecondKey=1;
        camera={1960,830,320,67};
    }
    void followSummit() {
        const auto &h=view.hero;
        camera.x+=std::clamp(std::clamp(h.x-144,1792,2240)-camera.x,-4,4);
        camera.y+=std::clamp(std::clamp(heroY()-129,256,900)-camera.y,-5,5);
        camera.backX=320;
    }
    unsigned climbSummit(unsigned input) {
        auto &h=view.hero;
        if(!(input&EP_UP)) {control.frame=h.walk=0;return 0;}
        static constexpr Point corners[]={{2150,1070},{2150,1020},{2112,996},{2000,996},{2000,938}};
        auto target=corners[rideAge];
        int dx=sign(target.x-h.x),dy=sign(target.y-h.y);
        if(h.x!=target.x) {h.x+=dx;h.face=dx;}
        if(h.y!=target.y)h.y+=dy;
        h.walk=1+h.walk%(h.heavy?44:30);
        control.frame=(h.heavy?75:93)+h.walk-1;
        control.ground=motion.ground=floor.heightAt(h.x,h.y,layout);
        followSummit();
        if(h.x==target.x && h.y==target.y && ++rideAge==5) {
            h.face=1;rideAge=0;control.interrupt(h);
            hardware[0]={2088,934,10,0};hardware[1]={2126,935,10,25};
            hardware[0].lane=-4;hardware[1].lane=4;
            view.rainPhase=51;
            return EP_SOUND_PICK;
        }
        return 0;
    }
    unsigned summitJump(unsigned edge) {
        const int phase=view.rainPhase;
        auto &h=view.hero;
        unsigned ev=0;
        if(phase==58 || phase==60) {
            if(!(edge&EP_JUMP))return 0;
            ++view.rainPhase;ev=EP_SOUND_JUMP;
        }
        if(!rideAge) {
            rideStart={h.x,h.y};h.face=1;h.walk=h.punch=0;
            control=Control{};
        }
        static constexpr Point land[]={{2170,876},{2272,876},{2320,876},{2360,876}};
        Point goal=land[view.rainPhase==54?0:1+(view.rainPhase-57)/2];
        const int n=++rideAge;
        int from=floor.heightAt(rideStart.x,rideStart.y,layout);
        int to=floor.heightAt(goal.x,goal.y,layout);
        h.x=rideStart.x+(goal.x-rideStart.x)*n/32;
        h.y=rideStart.y+(goal.y-rideStart.y)*n/32;
        control.ground=motion.ground=from+(to-from)*n/32;
        h.z=n*(32-n)*46/256;
        control.frame=pack->moves[h.heavy].jump[n-1];
        if(n==32) {
            rideAge=0;control.interrupt(h);
            if(++view.rainPhase==55) {
                hardware={};
                hardware[0]={2220,876,12,0};hardware[1]={2234,880,12,55};
            }
        }
        followSummit();
        return ev;
    }
    unsigned advanceSummit(int phase,unsigned input) {
        auto &h=view.hero;
        if(phase==51 && view.defeated==40) {
            hardware={};
            for(int i=0;i<5;++i) {
                hardware[i]={2150+12*i,934,3,18*i};
                hardware[i].lane=(i%3-1)*4;
            }
            view.rainPhase=52;
        }
        if(phase==52 && view.defeated==45)view.rainPhase=53;
        if(phase==55 && view.defeated==47)view.rainPhase=56;
        followSummit();
        if(phase==62 && h.x>=2410 && (input&EP_UP) && !control.airborne() &&
           !h.punch && view.rainKey && view.rainSecondKey) {
            if(view.hasCliff)arriveCliff();
            else {view.rainPhase=63;view.complete=1;}
            return EP_SOUND_PICK;
        }
        return 0;
    }
    unsigned advanceRainEast(int phase) {
        auto &h=view.hero;
        if(phase==45 && view.defeated==31)view.rainPhase=46;
        if(phase==46 && h.x>=1860) {
            view.rainPhase=47;hardware={};
            hardware[0]={2042,1088,10,0};hardware[1]={2074,1096,10,24};
            hardware[0].lane=-6;hardware[1].lane=6;
        }
        if(phase==47 && view.defeated==33) {
            view.rainPhase=48;
            for(int i=0;i<5;++i) {
                hardware[i]={2170,1064,3,16*i};
                hardware[i].lane=(i%3-1)*6;
            }
        }
        if(phase==48 && view.defeated==38)view.rainPhase=49;
        followRainEast();
        if(phase==49 && h.x>=2100 && !control.airborne() && !h.punch) {
            if(view.hasSummit)arriveSummit();
            else {view.rainPhase=50;view.complete=1;}
            return EP_SOUND_PICK;
        }
        return 0;
    }
    void summonRainBolts(int phase) {
        view.rainPhase=phase;
        for(int i=0;i<5;++i) {
            hardware[i]={phase==19?1426:1377,phase==19?876:859,3,i*16};
            hardware[i].lane=(i%3-1)*6;
        }
    }
    bool rainLaunchReady() const {
        auto &h=view.hero;
        return (view.rainPhase==16 && h.x>=1168) ||
               (view.rainPhase==21 && h.x>=1350 && h.x<=1410) ||
               view.rainPhase==23;
    }
    unsigned rainJump() {
        auto &h=view.hero;
        const int phase=view.rainPhase;
        const Point end=phase==17?Point{1240,932}:phase==22?Point{1380,878}:Point{1438,865};
        int from=floor.heightAt(rideStart.x,rideStart.y,layout);
        int to=floor.heightAt(end.x,end.y,layout);
        int n=++rideAge;
        h.x=rideStart.x+(end.x-rideStart.x)*n/32;
        h.y=rideStart.y+(end.y-rideStart.y)*n/32;
        h.z=n*(32-n)/6;
        control.frame=pack->moves[h.heavy].jump[n-1];
        control.ground=motion.ground=from+(to-from)*n/32;
        if(n==32) {
            control.interrupt(h);++view.rainPhase;rideAge=0;
        }
        followRainKey();
        return 0;
    }
    unsigned rainTick(unsigned input,unsigned edge) {
        auto &h=view.hero;
        unsigned ev=0;
        if(h.hurt)--h.hurt;
        if(damageTimer)--damageTimer;
        const int phase=view.rainPhase;
        const bool east=phase>=39 && view.hasRainEast;
        const bool summit=phase>=50 && view.hasSummit;
        if(summit) {
            if(phase==50)return climbSummit(input);
            if(phase==54 || (phase>=57 && phase<=61))return summitJump(edge);
            if(((phase==53 && h.x>=2096) || (phase==56 && h.x>=2210)) &&
               (edge&EP_JUMP) && !control.airborne() && !damageTimer && !h.punch) {
                ++view.rainPhase;rideAge=0;
                return EP_SOUND_JUMP|summitJump(edge);
            }
        }
        if(east && phase<=44)return crossRainEast(input,edge);
        if(!east && phase>=27 && view.hasRainLower)return lowerTick(input,edge);
        const bool keyRoute=!east && phase>=16;
        if(keyRoute) {
            if(phase==17 || phase==22 || phase==24)return rainJump();
            if(phase==25) {
                // E3_CONDENSER creates KeyDisk at age 44 of its 54-tick action.
                ++rideAge;
                if(rideAge>=54)view.rainPhase=26;
                followRainKey();
                return rideAge==44?EP_SOUND_PICK:0;
            }
            if(view.picking)return pickupTick(view.picking);
            if((edge&EP_HIT) && !(edge&(EP_JUMP|EP_SWAP)) && pickupTarget()==8)return pickupTick(8);
            if((edge&EP_JUMP) && rainLaunchReady() && !control.airborne() && !damageTimer) {
                rideStart={h.x,h.y};rideAge=0;h.face=1;
                control=Control{};h.punch=h.walk=0;
                ++view.rainPhase;
                return EP_SOUND_JUMP|rainJump();
            }
        }
        if(!damageTimer && (edge&EP_SWAP) && !control.airborne()) {
            control.interrupt(h);h.heavy^=1;ev|=EP_SOUND_SWAP;
        }
        if(phase==23) {followRainKey();return ev;}
        const bool guards=phase==8 || phase==9 || phase==55;
        const bool stairs=phase>=11;
        if(phase==6 || (phase==9 && h.x<=510 && h.y<=995 && !control.airborne())) {
            if(edge&EP_JUMP) {
                boardRainBelt(phase==6?7:10);
                return ev|EP_SOUND_JUMP|rideRainBelt(input);
            }
            if(phase==6)return ev;
        }
        if(phase==7 || phase==10)return ev|rideRainBelt(input);
        int dx=!!(input&EP_RIGHT)-!!(input&EP_LEFT);
        int dy=!!(input&EP_DOWN)-!!(input&EP_UP);
        if(phase==9 && dx<0 && !dy && h.y>980)dy=-1;
        // Route horizontal input out of the narrow doorway before turning
        // east. The wall beside it is 84 units higher than the landing.
        if(dx>0 && !dy && h.x<=112 && h.y<1082)dy=1;
        if(view.rainPhase==5 && dx>0 && !dy && h.x>=380 && h.y>1060)dy=-1;
        const bool motor=phase==45;
        const bool nut=phase==4 || phase==11 || phase==14 || phase==47 || phase==51;
        if(summit) {
            if(dx && !dy) {
                int lane=phase<=53?935:876;
                if(h.y<lane-2 || h.y>lane+2)dy=sign(lane-h.y);
            }
        } else if(east) {
            if(dx && !dy && h.y>1102)dy=-1;
            if(dx && !dy && h.y<1086)dy=1;
        } else if(keyRoute && dx && !dy) {
            if(phase==16 && h.y<922)dy=1;
            if(phase==26 && h.y>868)dy=-1;
        } else if(stairs && dx && !dy) {
            // Bring both directions back into the walkable strip across the steps.
            if(h.y>921)dy=-1;
            else if(h.y<912)dy=1;
        }
        int limit=phase<=2?310:phase<5?424:446;
        int keyLimit=phase==16?1196:phase==26?1508:1500;
        int eastLimit=phase==45?1840:phase<49?2060:2120;
        if(summit)eastLimit=phase<=52?2056:phase==53?2120:phase<=56?2236:2424;
        auto deck=terrain(east?eastLimit:keyRoute?keyLimit:stairs?(phase==11?886:1188):guards?650:limit);
        if(keyRoute || east)deck.rainRoute=phase;
        deck.rainStairs=stairs;
        deck.rainDeck=guards;
        if(!damageTimer || control.airborne()) {
            if(!control.airborne() && !h.punch && (input&EP_HIT)) {
                int nearest=65;
                for(auto &e:hardware) {
                    int gap=std::abs(e.x-h.x);
                    if(e.hp && !e.delay && gap && gap<nearest && std::abs(e.y-h.y)<=22) {
                        nearest=gap;h.face=sign(e.x-h.x);
                    }
                }
            }
            bool running=control.running();
            ev|=control.step(h,deck,pack->moves[h.heavy],camera,
                            damageTimer?0:dx,damageTimer?0:dy,damageTimer?0:input,damageTimer?0:edge);
            if(!running && control.running())++view.runs;
            if(ev&EP_STAGE_RUN) {
                if(control.longHop)++view.longJumps;else ++view.shortJumps;
            }
            if(ev&EP_SOUND_SWING)for(auto &e:hardware)e.struck=false;
            motion.ground=control.ground;
        }
        if(phase==1 && h.x>=162)rainWave(2);
        if(phase==18 && h.x>1270 && !control.airborne())summonRainBolts(19);
        for(auto &e:hardware) {
            if(e.flash)--e.flash;
            if(!e.hp)continue;
            if(e.delay) {--e.delay;continue;}
            ++e.age;
            if(keyRoute && e.y<920) {
                // Deploy from the two high platforms onto the combat lane.
                e.y=std::min(920,e.y+2);e.frame=e.age%24;
                continue;
            }
            // Lift the first nut from the lower ledge to the top of the belt.
            if(phase==11 && e.age<=32) {
                e.x=728+2*e.age;e.frame=(e.age/2)%20;
                continue;
            }
            int gap=std::abs(h.x-e.x),depth=std::abs(h.y-e.y);
            int base=stairs?floor.heightAt(e.x,e.y,layout):guards?556:500;
            if(!damageTimer && control.active && !e.struck && depth<=20 &&
               gap<=(h.heavy || control.airborne()?62:53) && (e.x-h.x)*h.face>=-8 &&
               std::abs(motion.ground+h.z-base)<42) {
                e.struck=true;control.confirm(h);ev|=EP_SOUND_HIT;
                if(control.chain>=3)ev|=EP_STAGE_HEAVY;
                e.hp=std::max(0,e.hp-(control.airborne()?3:control.damage+1));
                if(guards)e.guard.enter(GuardMotion::State::Recoil);
                else e.stun=motor?23:nut?14:19;
                e.flash=8;e.attack=0;
                if(!e.hp) {
                    ++view.defeated;ev|=EP_STAGE_BREAK;
                    continue;
                }
            }
            if(guards) {
                bool hit=e.guard.step(e.x,e.y,e.face,floor,layout,pack->cast[phase==55?7:3],h,control.ground,true,false);
                e.frame=e.guard.frame;
                if(hit) {
                    h.hurt=66;damageTimer=9;--h.hp;ev|=EP_STAGE_DAMAGE;
                    if(!control.airborne())control.interrupt(h);
                    if(!h.hp) {view.complete=-1;break;}
                }
                continue;
            }
            if(e.stun) {
                --e.stun;
                e.frame=motor?372+22-e.stun:nut?540+13-e.stun:380+(18-e.stun)/2;
                continue;
            }
            if(!e.attack) {
                if(gap)e.face=sign(h.x-e.x);
                if(gap<=(motor?46:nut?43:32) && depth<=12)e.attack=1;
                else {
                    // Approach from the open side of the raised screw head.
                    // Stay below the raised door posts until both actors
                    // reach the wide landing on the east side.
                    int targetY=summit?std::clamp(h.y+e.lane,930,941):east?std::clamp(h.y+e.lane,1083,1108):keyRoute?std::clamp(h.y+e.lane,922,945):stairs?std::clamp(h.y+e.lane,914,
                                     std::min(h.x,e.x)>=1100?940:926):
                                     std::clamp(h.y+e.lane,1056,1111);
                    if(std::abs(targetY-e.y)>2 && (!nut || e.age%2))e.y+=sign(targetY-e.y);
                    if(gap>23 && (stairs ? e.y>=912 && (e.y<928 || e.x>=1097) : e.y>=1056) && (!nut || e.age%3))
                        e.x+=e.face;
                    e.frame=nut?(e.age/2)%20:e.age%24;
                }
            }
            if(e.attack) {
                int age=e.attack++;
                e.frame=motor?265+age:30+(nut?std::min(90,age):std::min(50,age));
                if(age==(motor?43:nut?35:27) && !h.hurt && h.z<18 && depth<=16 &&
                   (!stairs || std::abs(motion.ground-base)<34) &&
                   gap<=(motor?60:nut?55:42) && (h.x-e.x)*e.face>=-6) {
                    h.hurt=66;damageTimer=9;--h.hp;ev|=EP_STAGE_DAMAGE;
                    if(!control.airborne())control.interrupt(h);
                    if(!h.hp) {view.complete=-1;break;}
                }
                if(age>=(motor?105:nut?91:51))e.attack=0;
            }
        }
        if(summit)return ev|advanceSummit(phase,input);
        if(east)return ev|advanceRainEast(phase);
        if(phase==2 && view.defeated==5)rainWave(3);
        if(phase==3 && view.defeated==10)rainWave(4);
        if(phase==4 && view.defeated==11)rainWave(5);
        if(phase==5 && h.x>=428 && h.y<=1063 && !control.airborne()) {
            if(view.hasRainBelts)arriveBelts();
            else view.complete=1;
            ev|=EP_SOUND_PICK;
        }
        if(phase==8 && view.defeated==13)view.rainPhase=9;
        if(keyRoute) {
            if(phase==19 && view.defeated==25)summonRainBolts(20);
            if(phase==20 && view.defeated==30)view.rainPhase=21;
            followRainKey();
            return ev;
        }
        if(stairs) {
            if(phase==11 && view.defeated==14)view.rainPhase=12;
            if(phase==12 && h.x>=946) {
                view.rainPhase=13;
                for(int i=0;i<5;++i) {
                    hardware[i]={1052,890,3,18*i};
                    hardware[i].lane=(i%3-1)*5;
                }
            }
            if(phase==13 && view.defeated==19) {
                view.rainPhase=14;hardware={};
                hardware[0]={1163,917,12,16};
            }
            if(phase==14 && view.defeated==20)view.rainPhase=15;
            if(phase==15 && h.x>=1100 && h.x<=1139 && h.y<=911 &&
               !control.airborne() && !h.punch) {
                if(view.hasRainKey) {
                    arriveRainKey();
                    return ev|EP_SOUND_PICK;
                }
                view.rainPhase=16;view.complete=1;ev|=EP_SOUND_PICK;
            }
            camera.x=std::clamp(h.x-146,640,1088);
            camera.y+=std::clamp(std::clamp(heroY()-138,192,392)-camera.y,-4,4);
            camera.backX=16+camera.x/4;
            return ev;
        }
        camera.x=std::clamp(h.x-142,0,guards?704:320);
        camera.y+=std::clamp(std::clamp(heroY()-138,guards?320:640,840)-camera.y,-3,3);
        camera.backX=16+camera.x/4;
        return ev;
    }
    void swapBoss() {
        std::swap(layout,pack->bossLayout);
        std::swap(floor,pack->bossFloor);
    }
    void swapEntry() {
        std::swap(layout,pack->entryLayout);
        std::swap(floor,pack->entryFloor);
    }
    void swapMap() {
        std::swap(layout,pack->otherLayout);
        std::swap(floor,pack->otherFloor);
        std::swap(pack->map,pack->otherMap);
    }
    bool detailed() const {return pack && pack->extended();}
    bool guardArt(Kind k) const {
        return pack && pack->stageEnemies && (k==Kind::Trans || k==Kind::Stander || k==Kind::Tracer || k==Kind::Condens);
    }
    int guardBank(const Unit &e) const {
        if(e.type==Kind::Condens)return 8;
        if(layout.third && e.type!=Kind::Stander)return e.type==Kind::Tracer?6:7;
        return e.type==Kind::Stander?4:3;
    }
    Control::Terrain terrain(int limit) const {
        return {floor,layout,limit,view.eastOpen!=0,view.upper,view.north,view.crossing,view.hasIsland!=0};
    }
    // Use the PC approach rectangle and ground check. The preview skips the
    // script and dialogue between the trigger and the stair installation.
    bool openEast() {
        const auto &h=view.hero;
        if(layout.second || view.eastOpen || control.airborne() || h.z || !h.hp ||
           h.x<2751 || h.x>=3100 || h.y<1091 || h.y>=1200)return false;
        view.eastOpen=1;
        control.ground=terrain(layout.width).support(h.x,h.y);
        return true;
    }
    struct MotionState {
        int air=-1,ground=300,jumpScale=1,chain=0,attack=0,window=0;
        Point launch;
    } motion;
    bool level(int x,int y,int rise=16) const {
        const int z=detailed()?terrain(layout.width).support(x,y):floor.heightAt(x,y,layout);
        return z>=250 && (z<800 || view.crossing>=50) && std::abs(z-motion.ground)<=rise;
    }
    bool foeStep(const Unit &e,int x,int y) const {
        if(!pack) return true;
        int z=floor.heightAt(x,y,layout),prev=floor.heightAt(e.x,e.y,layout);
        return z>=250 && z<800 && std::abs(z-prev)<=16;
    }
    int heroFrame() const {
        if(view.picking && pack->pickupFrames)return 846+(pickupAge-1)/2;
        if(detailed())return control.frame;
        const auto &h=view.hero;
        const auto &m=pack->moves[h.heavy];
        if(h.punch) {
            const auto &a=m.attacks[motion.attack];
            return a.first+int(a.flags.size())-h.punch;
        }
        if(motion.air>=0)return m.jump[motion.air];
        if(h.walk)return (h.heavy?30:62)+h.walk-1;
        return view.tick%(h.heavy?29:61);
    }
    int heroY() const {return view.hero.y+floor.base-motion.ground;}
    void moveHD(int dx,int dy,int limit) {
        auto &h=view.hero;
        auto &m=motion;
        const int beforeX=h.x,beforeY=h.y;
        if(m.air>=0) {
            // Hold the launch plane over empty cells. Scale the same curve
            // for the two raised platforms until we have the PC jump rules.
            int nextX=std::clamp(h.x+dx*(m.launch.x>=2450 && m.launch.x<2664?5:4),
                                 layout.view.x+18,limit);
            int nextY=std::clamp(h.y+dy*2,904,1183);
            if(floor.heightAt(nextX,h.y,layout)<800)h.x=nextX;
            if(floor.heightAt(h.x,nextY,layout)<800)h.y=nextY;
            int z=floor.heightAt(h.x,h.y,layout);
            if(m.air>=17 && z>=250 && z<800 && z<=m.ground+48*m.jumpScale &&
               z>=m.ground+h.z) {
                m.ground=z; h.z=0; m.air=-1;
            } else if(m.air==31) {
                if(z<250 || z>m.ground+48*m.jumpScale) {
                    h.x=m.launch.x; h.y=m.launch.y;
                } else m.ground=z;
                h.z=0; m.air=-1;
            }
            h.walk=0;
            return;
        }
        int speed=h.punch?1:((h.heavy || dy)?2:3);
        int nx=std::clamp(h.x+dx*speed,layout.view.x+18,limit);
        int ny=h.y+dy*(1+view.tick%2);
        if(level(nx,h.y))h.x=nx;
        if(level(h.x,ny))h.y=ny;
        h.walk=(h.x!=beforeX || h.y!=beforeY)?h.walk%30+1:0;
        m.ground=floor.heightAt(h.x,h.y,layout);
    }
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
        if(layout.cliff)swapCliff();
        if(layout.rain)swapRain();
        if(view.bossPhase)swapBoss();
        if(layout.third)swapEntry();
        if(layout.second)swapMap();
        resetRollers();
        door=passAge=keyAge=spawnDelay=0;
        liftDir=1;bladeClock=mineAge=blast=0;mine={};
        camera={layout.view.x,layout.view.y,layout.back.x,layout.back.y};
        motion=MotionState{};
        control=Control{};
        conversationAge=rewardAge=0;pickupAge=0;pickupHeld=false;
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
            if(guardArt(p.type))units.back().guard.configure(p.type,p.at.x);
            if(detailed() && p.type==Kind::Disc && p.at.x==1516) {
                units.back().disc.speedX=80;
                units.back().disc.speedY=60;
            }
        }
        sync();
    }
    struct Guide {int hint; Point at;};
    Guide upperGuide() const {
        const auto &h=view.hero;
        const int z=control.ground;
        if(layout.third) {
            if(view.crossing==5 && view.hasSaws) {
                if(view.picking || view.pickupTarget)return {EP_GUIDE_FIGHT,{}};
                if(view.drops&1)return {EP_GUIDE_PAD,energySpot};
                if(view.drops&2)return {EP_GUIDE_PAD,mineSpot};
                if(h.x<734)return {EP_GUIDE_ALIGN,{745,h.y}};
                return {EP_GUIDE_CLIMB,{h.x,1284}};
            }
            if(view.crossing==6)return {EP_GUIDE_CROSS,{940,1270}};
            if(view.hasIsland && (view.crossing==8 || view.crossing==14)) {
                if(h.x>=1392)return {EP_GUIDE_EAST,{1503,1340}};
                if(h.y<1296 || h.y>1311)
                    return {h.y<1296?EP_GUIDE_DOWN:EP_GUIDE_UP,{h.x,1304}};
                return {EP_GUIDE_EAST,{h.x<1280?1318:1440,1304}};
            }
            if(view.crossing>=7)return {EP_GUIDE_FIGHT,{}};
            if(view.crossing==2) {
                if(h.y>1375 && !control.airborne())return {EP_GUIDE_GAP,{h.x,1368}};
                return {EP_GUIDE_GAP,{600,h.y}};
            }
            if(view.crossing==3)return {EP_GUIDE_APPROACH,{676,1368}};
            if(view.crossing==4 || (view.crossing==1 && z>=343))return {EP_GUIDE_FIGHT,{}};
            if(h.y<1370 && z<343)return {EP_GUIDE_DESCEND,{h.x,1376}};
            return {EP_GUIDE_LANDING,{334,h.y}};
        }
        if(view.north==1)return {EP_GUIDE_FIGHT,{}};
        if(view.north==5)return {EP_GUIDE_EXIT,{88,729}};
        if(view.north==4 && (control.airborne() || z==view.liftHeight) && h.x>=144 && h.x<200 && h.y<760)
            return {EP_GUIDE_RIDE,{172,725}};
        if(view.north>=3) {
            if(h.x>780 || (z>=580 && h.x>760)) {
                if(h.y<713)return {EP_GUIDE_DESCEND,{h.x,721}};
                if(h.y>737)return {EP_GUIDE_UP,{h.x,721}};
                return {EP_GUIDE_ALIGN,{750,h.y}};
            }
            if(h.x<730 && h.y<767 && z>=580)return {EP_GUIDE_ALIGN,{750,h.y}};
            if(h.x>230 && h.y<784)return {EP_GUIDE_DESCEND,{h.x,790}};
            if(h.x>180 || h.x<164)return {EP_GUIDE_WEST,{172,h.y}};
            return {EP_GUIDE_BOARD,{172,744}};
        }
        if(view.north==2) {
            if(z<610)return {EP_GUIDE_PAD,{895,678}};
            return {EP_GUIDE_KEY,{836,662}};
        }
        if(view.upper<2 || (view.upper==2 && z>=459))return {EP_GUIDE_FIGHT,{}};
        // The three broad screw heads overlap on screen. Aim at the next
        // reachable rim using world coordinates, not the projected sprite Y.
        if(z<508) {
            if(z<459 && (h.x<285 || h.x>360))return {EP_GUIDE_CENTER,{329,h.y}};
            if(z>=459 && (h.x<210 || h.x>390 || z==459))return {EP_GUIDE_CENTER,{253,h.y}};
            return {EP_GUIDE_CLIMB,{h.x,h.y-40}};
        }
        if(z<580) {
            if(h.x<580)return {EP_GUIDE_CROSS,{620,786}};
            if(h.x>=732 && z>=546)return {EP_GUIDE_NORTH,{h.x,714}};
            if(h.y<778 && z<546)return {EP_GUIDE_DOWN,{h.x,786}};
            if(h.y>=800)return {EP_GUIDE_UP,{h.x,786}};
            return {EP_GUIDE_STEP,{760,h.y}};
        }
        if(h.y>735)return {EP_GUIDE_NORTH,{h.x,712}};
        if(h.x<984)return {EP_GUIDE_EAST,{1000,712}};
        return {EP_GUIDE_ENTRY,{h.x,670}};
    }
    void sync() {
        // MAP002's 1312-pixel skyline has 336 logical pixels of travel.
        // Avoid both the older 320-unit wrap and an exposed right edge.
        if(layout.third && pack && pack->island)camera.backX=std::min(336,16+camera.x/4);
        view.cameraX=camera.x;view.cameraY=camera.y;
        view.backX=camera.backX;view.backY=camera.backY;
        view.remaining=view.enemies-view.defeated;
        view.pcMotion=detailed();
        view.hasNext=pack && pack->linked();
        view.hasNorth=pack && pack->north;
        view.hasThird=pack && pack->entry.w!=0;
        view.hasCrossing=pack && pack->crossing;
        view.hasSaws=pack && pack->saws;
        view.hasIsland=pack && pack->island;
        view.hasTrade=pack && pack->trade;
        view.hasWestRoute=pack && pack->westRoute;
        view.hasUpperRoute=view.hasWestRoute && pack->upperStrip.w!=0;
        view.hasEastRoute=view.hasUpperRoute && pack->eastStrip.w!=0;
        view.hasRamp=view.hasEastRoute && pack->ramp.w!=0;
        view.hasDiskLift=view.hasRamp && pack->diskTop.w!=0;
        view.hasTerminal=view.hasDiskLift && pack->terminalMap.w!=0;
        view.routeJump=view.hasUpperRoute && !control.airborne() && !view.picking &&
                       !view.hero.punch && !damageTimer && routeLanding().next!=0;
        view.jumpWarning=0;
        if(view.crossing==50 && !control.airborne() && !damageTimer) {
            for(const auto &roller:rollers) {
                int gap=roller.x-view.hero.x;
                if(roller.live && gap>=32 && gap<=(control.running()?145:95) &&
                   std::abs(roller.y-view.hero.y)<=11)view.jumpWarning=1;
            }
        }
        if((view.crossing==89 || view.crossing==90) && !control.airborne()) {
            for(auto &s:terminalBlades) {
                int gap=(s.x-view.hero.x)*view.hero.face;
                if(gap>=12 && gap<=58 && s.live(bladeClock+gap/3))view.jumpWarning=1;
            }
        }
        view.tradeAction=tradeAction();
        view.hasBoss1=view.hasTerminal && pack->bossMap.w!=0;
        view.hasMap3=view.hasBoss1 && pack->rainMap.w!=0;
        view.hasRainBelts=view.hasMap3 && pack->rainBelts.w!=0;
        view.hasRainGate=view.hasRainBelts && pack->rainGate.w!=0;
        view.hasRainKey=view.hasRainGate && pack->rainKeyMap.w!=0;
        view.hasRainLower=view.hasRainKey && pack->rainLowerMap.w!=0;
        view.hasRainEast=view.hasRainLower && pack->rainEastMap.w!=0;
        view.hasSummit=view.hasRainEast && pack->rainSummit.w!=0;
        view.hasCliff=view.hasSummit && pack->cliffMap.w!=0;
        view.hasHeights=view.hasCliff && pack->heightsMap.w!=0;
        view.hasEncounter=view.hasHeights && pack->summitGate.w!=0;
        view.hasTunnel=view.hasEncounter && pack->tunnelMap.w!=0;
        int p=view.cliffPhase;
        view.tunnelReach=p>=66 && p<=72 && (p-66)%3==0 && view.hero.x>=tunnelRock[(p-66)/3]-78;
        view.hasMachine=view.hasTunnel && !pack->machineTalk.frames.empty();
        view.machineMask=p>=77?int(machine.hp[0]>0)+2*(machine.hp[1]>0)+4*(machine.hp[2]>0):0;
        view.beamCue=p==79?machine.cue():0;
        if(view.beamCue==1 && machine.zap>=0)view.beamCue=3;
        view.encounterLines=p>=77?int(std::size(hd::Pack::machineLines)):int(std::size(hd::Pack::summitLines));
        view.upperFlight=view.cliffPhase>=42 && rideAge>0;
        view.hasCave=view.hasCliff && pack->caveMap.w!=0;
        view.pillarJump=atPillars()?(trail.step?2:1):0;
        view.hasSwitches=view.hasCliff && pack->switchMap.w!=0;
        view.mapIndex=layout.cliff?4:layout.rain?3:view.bossPhase?5:layout.third?2:int(layout.second);
        view.pickupTarget=pickupTarget();
        view.guide=upperGuide().hint;
        view.stageEnemies=pack && pack->stageEnemies;
        view.running=control.running();
        view.longJumpReady=control.longJumpReady();
        view.hop=control.state==Control::Action::Hop?(control.longHop?2:1):0;
    }
    int project(int x,int y) const {
        if(!view.hasFloor) return y;
        int z=detailed()?terrain(layout.width).height(x,y):floor.heightAt(x,y,layout);
        // MAP004 actors share the hero's full elevation, including the
        // plaza where a capped projection places opponents below the screen.
        if(layout.cliff)return y+floor.base-z;
        // MAP002's upper shelf is above the old 360-unit projection cap.
        if((layout.third && view.crossing>=50) || (layout.rain && view.rainPhase>=11))return y+floor.base-z;
        if(layout.third && view.hasUpperRoute && z>=672 && z<=837)return y+floor.base-z;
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
    bool strike(const Unit &e,int range,int depth) const {
        const auto &h=view.hero;
        if(!detailed())return range>=-9 && range<=(h.heavy?57:49) && std::abs(depth)<21 && h.z<24;
        // MFM offsets are signed bytes in the original contact calculation.
        // Disc uses the original 11 x 39 x 8 half-width, height and depth.
        const bool prop=e.type==Kind::Capacitor;
        const bool disc=e.type==Kind::Disc;
        const bool second=h.heavy || (control.state==Control::Action::Jump && !control.movingStrike);
        const auto &parts=pack->cast[h.heavy].frames.at(control.frame);
        if(parts.size()<size_t(1+second))return false;
        const auto &part=parts[parts.size()-1-second];
        const int start=h.x+h.face*(int(int8_t(part.x))-4);
        const int end=start+h.face*(second?(h.heavy?25:36):18);
        const int top=h.y+int(int8_t(part.y))-control.ground-h.z;
        const int bottom=e.y-floor.heightAt(e.x,e.y,layout);
        const bool guard=guardArt(e.type),stand=guard && e.guard.stander;
        const int width=prop?30:disc?11:stand?12:16,height=prop?51:disc?39:stand?38:guard?34:48;
        if(prop?(depth<=-8 || depth>=18):std::abs(depth)>=(stand?13:(disc || guard)?16:20))return false;
        // On the narrow shelf, a disc can move inside the glove's first
        // active pose while approaching along the depth axis.
        if(layout.third && disc && !control.airborne() && range>=0 && range<=32 &&
           std::abs(depth)<=12 && std::abs(control.ground-floor.heightAt(e.x,e.y,layout))<=6)return true;
        return top<bottom && top+(second && h.heavy?22:24)>bottom-height &&
               (std::abs(start-e.x)<width || std::abs(end-e.x)<width);
    }
    // A gate takes over input during its two walks. Keep life, the active
    // character and counters, but never carry attacks or run taps across maps.
    void beginPassage() {
        auto &h=view.hero;
        control.interrupt(h);
        h.hurt=0;
        walkFrom={h.x,h.y};
        passAge=0;
        view.passage=1;
    }
    void arrive() {
        auto &h=view.hero;
        swapMap();
        std::copy(pack->initialFloor.begin(),pack->initialFloor.end(),floor.data.begin());
        Point p=h.heavy?layout.max:layout.min;
        h={p.x,p.y,0,h.heavy?-1:1,h.heavy,0,0,h.hp,0};
        view.gateX=layout.gate.x;view.gateY=layout.gate.y;
        view.eastOpen=view.phase=view.defeated=0;
        view.enemies=1;
        view.passage=2;
        camera={layout.view.x,layout.view.y,16,18};
        motion=MotionState{};control=Control{};
        damageTimer=swing=door=passAge=0;
        walkFrom=p;
        units.clear();
        spawnDelay=27; // DiscSpawn age 14975 through 15001 after arrival
    }
    void arriveThird() {
        swapEntry();
        auto &h=view.hero;
        auto p=h.heavy?layout.max:layout.min;
        h={p.x,p.y,0,1,h.heavy,0,0,h.hp,0};
        view.passage=4;view.upper=view.north=view.keyPhase=view.liftHeight=0;
        view.gateX=layout.gate.x;view.gateY=layout.gate.y;
        view.mapWidth=layout.width;view.mapHeight=layout.height;
        view.defeated=view.enemies=view.phase=0;
        control=Control{};motion=MotionState{};
        walkFrom=p;units.clear();
        passAge=damageTimer=swing=door=0;
        camera={layout.view.x,layout.view.y,16,18};
    }
    unsigned passageTick() {
        auto &h=view.hero;
        const bool arriving=view.passage==2 || view.passage==4;
        ++passAge;
        door=std::clamp(passAge/2,0,24);
        if(view.passage==5) {
            int n=std::clamp(passAge-48,0,30);
            h.y=walkFrom.y-9*n/30;
            control.frame=n>0 && n<30?(h.heavy?75:93)+n:0;
            if(passAge>78)door=102-passAge;
            if(passAge>=102) {arriveBoss();return EP_BOSS_ARRIVE;}
            return 0;
        }
        if(passAge>48) {
            int step=std::min(30,passAge-48);
            Point to=layout.third?(h.heavy?Point{138,1376}:Point{128,1376}):arriving?(h.heavy?Point{48,1129}:Point{73,1122}):
                Point{view.gateX+(h.heavy?28:20),view.gateY-5};
            h.x=walkFrom.x+(to.x-walkFrom.x)*step/30;
            h.y=walkFrom.y+(to.y-walkFrom.y)*step/30;
            h.face=to.x<walkFrom.x?-1:1;
            control.frame=(arriving?(h.heavy?30:62):(h.heavy?75:93))+step-1;
            if(passAge>78) {
                door=std::max(0,102-passAge);
                control.frame=0;
            }
        }
        if(passAge<102)return 0;
        if(view.passage==3) {arriveThird();return EP_STAGE_THIRD;}
        if(!arriving) {arrive();return EP_STAGE_ARRIVE;}
        view.passage=0;
        if(layout.third) {
            if(pack->crossing)firstBank();
            h.face=1;
            control.ground=motion.ground=terrain(layout.width).support(h.x,h.y);
            return 0;
        }
        // Close both rows of the entrance behind the player (ground + 84).
        for(int row:{137,138})for(int col=4;col<10;++col)writeHeight(col,row,0x8000+384);
        h.face=1;
        control.ground=motion.ground=terrain(layout.width).support(h.x,h.y);
        return 0;
    }
    void writeHeight(int col,int row,int value,int half=0) {
        size_t i=12+7*(row*floor.cols+col)+half*2;
        floor.data[i]=uint8_t(value);
        floor.data[i+1]=uint8_t(value>>8);
    }
    void moveLift(bool west=false) {
        auto &h=view.hero;
        // createObjects1 installs identical 7 by 3 platforms at (448,1080)
        // and (144,736). Each replaces only the two halves it actually covers.
        int left=west?144:448,top=west?736:1080;
        bool riding=!control.airborne() && control.ground==view.liftHeight &&
                    h.x>=left-8 && h.x<left+64 && h.y>=top && h.y<top+24;
        int z=view.liftHeight+=liftDir;
        if(z==(west?533:342) || z==(west?572:382))liftDir=-liftDir;
        for(int y=0;y<3;++y)for(int x=0;x<7;++x) {
            int col=left/8+x,row=top/8+y;
            if(y==2 && (x==0 || x==6)) {
                int a=word(floor.data,12+7*(row*floor.cols+col))&0x3fff;
                writeHeight(col,row,a+(x==6?0x4000:0));
                writeHeight(col,row,z,1);
            } else if(!y && (x==0 || x==6))writeHeight(col,row,z+(x?0:0x4000));
            else writeHeight(col,row,0x8000+z);
        }
        if(riding)control.ground=motion.ground=z;
    }
    void addDisc(Point at,int vx,int vy) {
        units.push_back({Kind::Disc,at.x,at.y,3,3});
        auto &disc=units.back().disc;
        disc.speedX=vx;disc.speedY=vy;
    }
    void upperLanding() {
        view.upper=1;
        units.clear();
        // createObjects1: two discs below the broad screw heads, one above.
        // Keep the third on its original shelf until the lower pair is gone.
        addDisc({315,1006},108,32);
        addDisc({238,995},90,40);
        addDisc({375,843},110,50);
        view.enemies=view.defeated+3;
        view.phase=0;
    }
    void startUpper(bool heavy) {
        reset();
        arrive();
        view.hero={475,1064,0,-1,int(heavy),0,0,8,0};
        view.passage=spawnDelay=0;
        view.keyPhase=4;keyAge=83;
        view.liftHeight=342;
        writeHeight(62,135,404,1);
        writeHeight(63,135,0x8000+404);
        moveLift();
        control.ground=motion.ground=404;
        camera={255,832,79,29};
        upperLanding();
        sync();
    }
    static bool northEntry(const Camera &cam) {
        // Native north battle controller 0x7b3a0 reads view X and Y.
        return cam.x>750 && cam.x<920 && cam.y<280;
    }
    void beginNorth() {
        battle={};
        view.north=1;
        view.enemies=16;view.defeated=0;
        units.clear();
        view.phase=0;
    }
    void startNorth(bool heavy) {
        startUpper(heavy);
        view.hero={1012,687,0,1,int(heavy),0,0,8,0};
        control.ground=motion.ground=580;
        view.upper=3;
        camera={792,279,214,75};
        beginNorth();
        sync();
    }
    void startReturn(bool heavy) {
        startNorth(heavy);
        view.hero={836,670,0,-1,int(heavy),0,0,8,0};
        control.ground=motion.ground=644;
        view.north=3;view.defeated=16;
        camera={676,198,185,82};
        sync();
    }
    void firstBank() {
        units.clear();
        view.crossing=1;view.defeated=0;view.enemies=2;
        // createObjects2 (0x1dbe3, 0x1dc18), velocities in 1/256 px per tick.
        auto tracer=[&](int x,int y,int vx,int vy) {
            units.push_back({Kind::Tracer,x,y,5,5});
            auto &guard=units.back().guard;
            guard.configure(Kind::Tracer,x);
            guard.speedX=vx;guard.speedY=vy;
        };
        tracer(426,1357,80,60);
        tracer(342,1372,60,50);
    }
    void startCrossing(bool heavy,bool farBank) {
        startUpper(heavy);
        arriveThird();
        view.passage=0;
        firstBank();
        auto &h=view.hero;
        h.x=farBank?600:278;h.y=1370;
        if(farBank) {
            units.clear();view.defeated=2;view.crossing=3;
        }
        control.ground=motion.ground=terrain(layout.width).support(h.x,h.y);
        camera={h.x-160,1224,16+(h.x-160)/4,18};
        sync();
    }
    void startIsland(bool heavy) {
        startCrossing(heavy,true);
        view.crossing=8;view.defeated=view.enemies=8;
        view.hero.x=1168;view.hero.y=1304;
        camera={1008,1073,268,18};
        control.ground=motion.ground=terrain(layout.width).support(1168,1304);
        sync();
    }
    // Title shortcut and explicit links for packs before 0.8.1.
    void candyCheckpoint(bool returning) {
        auto &h=view.hero;
        control=Control{};
        h.x=returning?1168:947;h.y=returning?1304:1044;
        h.walk=h.punch=h.z=0;h.face=1;
        view.crossing=returning?14:12;
        view.westEnergy=view.bridgeAge=0;units.clear();
        camera=returning?Camera{1008,1073,268,18}:Camera{787,500,212,55};
        control.ground=motion.ground=terrain(layout.width).support(h.x,h.y);
        pickupHeld=true;view.pickupNotice=0;
        sync();
    }
    int tradeAction() const {
        if(!view.hasTrade || control.airborne() || view.picking || view.complete)return 0;
        auto &h=view.hero;
        if((view.crossing==11 && !view.hasWestRoute && h.x<=1232) || (view.crossing==30 && !view.hasUpperRoute))return 1;
        if(view.crossing==13 && view.candy && !view.hasUpperRoute)return 2;
        if(view.crossing==89 && view.centerDisk && control.ground==844 &&
           h.x>=24 && h.x<56 && h.y>=912 && h.y<920) {
            size_t cell=12+7*size_t(h.y/8*floor.cols+h.x/8);
            if((floor.data[cell+6]>>2)==7)return 7;
        }
        if(view.crossing==66 && view.eastDisk)return 5;
        if(view.crossing==68 && view.eastDisk && control.ground==730 &&
           h.x>=1024 && h.x<1048 && h.y>=1016 && h.y<1024) {
            size_t cell=12+7*size_t(h.y/8*floor.cols+h.x/8);
            if((floor.data[cell+6]>>2)==6)return 6;
        }
        if(view.crossing==19 && view.specialKey && view.hasEastRoute && h.x<=1232)return 4;
        if(view.crossing==14 && view.candy && h.x>=1392 && h.x<floor.cols*8 &&
           h.y>=0 && h.y<floor.rows*8) {
            // ItemSelectScreen uses KeyDisk 0x3d on warp attribute 8.
            size_t cell=12+7*size_t(h.y/8*floor.cols+h.x/8);
            if((floor.data[cell+6]>>2)==8)return 3;
        }
        return 0;
    }
    void startPosts(bool heavy) {
        startIsland(heavy);
        view.crossing=30;view.enemies=view.defeated=11;view.bridgeAge=45;
        auto &h=view.hero;
        h.x=1180;h.y=1102;h.face=-1;
        control.ground=motion.ground=terrain(layout.width).support(h.x,h.y);
        camera={1000,706,266,40};
        sync();
    }
    // Rejoin the cleared bridge on an explicit press. This is not a key use.
    void eastRoad() {
        auto &h=view.hero;
        control=Control{};h.x=1172;h.y=1116;h.face=1;h.z=h.hurt=damageTimer=0;
        control.interrupt(h);pickupHeld=true;view.pickupNotice=0;
        view.crossing=42;view.bridgeAge=45;
        camera={1012,720,269,38};
        control.ground=motion.ground=terrain(layout.width).support(h.x,h.y);
        units.clear();view.enemies=view.defeated+1;
        // Bring the Tracer off its raised starting tile onto the walkable road.
        units.push_back({Kind::Tracer,1340,1116,5,5});
        auto &e=units.back();e.face=-1;e.guard.configure(e.type,e.x);
        e.guard.eastRoad=true;e.guard.speedX=80;e.guard.speedY=40;
        sync();
    }
    void startEast(bool heavy) {
        startIsland(heavy);
        view.specialKey=1;view.defeated=13;
        eastRoad();
    }
    void startRamp(bool heavy) {
        startIsland(heavy);
        view.specialKey=1;view.enemies=view.defeated=17;
        view.crossing=49;view.bridgeAge=45;
        auto &h=view.hero;h.x=1592;h.y=1064;h.face=1;
        control.ground=motion.ground=terrain(layout.width).support(h.x,h.y);
        camera={1432,562,336,52};
        sync();
    }
    void returnToDiskLift() {
        auto &h=view.hero;
        units.clear();control=Control{};
        h.x=1100;h.y=1056;h.z=h.hurt=damageTimer=0;h.face=-1;
        control.interrupt(h);view.pickupNotice=0;pickupHeld=true;
        view.crossing=67;view.liftHeight=730;
        control.ground=motion.ground=terrain(layout.width).support(h.x,h.y);
        camera={940,472,251,59};
        sync();
    }
    void startDisk(bool heavy,bool byLift) {
        startRamp(heavy);
        view.eastDisk=1;
        if(byLift) {
            view.defeated=view.enemies=21;
            returnToDiskLift();return;
        }
        view.crossing=63;
        auto &h=view.hero;h.x=1965;h.y=854;
        control.ground=motion.ground=terrain(layout.width).support(h.x,h.y);
        camera={1805,-93,336,105};
        sync();
    }
    void startTerminal(bool heavy,bool powered) {
        startDisk(heavy,true);
        view.crossing=powered?90:76;
        view.centerDisk=!powered;
        view.defeated=view.enemies=powered?27:23;
        view.liftHeight=powered?878:770;
        auto &h=view.hero;
        h.x=powered?40:1124;h.y=powered?914:957;h.face=powered?1:-1;
        control.ground=motion.ground=terrain(layout.width).support(h.x,h.y);
        camera={powered?0:964,heroY()-124,16,60};
        sync();
    }
    void terminalBattle() {
        units.clear();
        view.enemies=view.defeated+4;
        int color=0;
        for(Point p:{Point{638,938},Point{699,938},Point{623,977},Point{716,977}}) {
            const int hp=color==0?3:2;
            units.push_back({Kind::Diod,p.x,p.y,hp,hp});
            auto &e=units.back();
            e.diod.init(-1,color++);e.face=p.x<view.hero.x?1:-1;
        }
    }
    void diskWave(int phase) {
        units.clear();view.crossing=phase;
        view.enemies=view.defeated+2;
        auto spawn=[&](Kind kind,int x,int y) {
            units.push_back({kind,x,y,4,4});
            auto &e=units.back();e.face=sign(view.hero.x-x);
            e.guard.configure(kind,x);
            e.guard.speedX=128;e.guard.speedY=80;
        };
        if(phase==73) {
            // KeyProcess creates two Trans1. Keep their chase on the same
            // walkable tier as the hero instead of trapping them on posts.
            spawn(Kind::Trans,942,984);spawn(Kind::Trans,1056,986);
        } else {
            // ControlKey1Stage2, left and right portals on the east deck.
            spawn(phase==64?Kind::Trans:Kind::Condens,1907,898);
            spawn(Kind::Condens,2022,898);
        }
    }
    unsigned eastTick() {
        if(control.airborne())return 0;
        if(view.crossing==83 && view.defeated==view.enemies) {
            control.interrupt(view.hero);units.clear();pickupHeld=true;
            view.crossing=84;return EP_SOUND_PICK;
        }
        if((view.crossing==64 || view.crossing==65 || view.crossing==73) &&
           view.defeated==view.enemies) {
            control.interrupt(view.hero);units.clear();pickupHeld=view.crossing!=64;
            if(view.crossing==64) {diskWave(65);return EP_STAGE_AMBUSH;}
            ++view.crossing;
            return EP_SOUND_PICK;
        }
        if((view.crossing==42 || view.crossing==47) && view.defeated==view.enemies) {
            ++view.crossing;control.interrupt(view.hero);units.clear();pickupHeld=true;
            return EP_SOUND_PICK;
        }
        if(view.crossing==48 && view.hero.x>=1584 && view.hero.y<=1072) {
            control.interrupt(view.hero);
            view.crossing=49;view.complete=!view.hasRamp;
            return EP_SOUND_PICK;
        }
        return 0;
    }
    struct Landing {Point at;int height,next;};
    Landing routeLanding() const {
        auto &h=view.hero;
        switch(view.crossing) {
        case 76: if(view.hasTerminal)return {{1000,984},907,77};break;
        case 77: return {{947,1010},837,78};
        case 78: return {{947,1024},763,79};
        case 79: return {{947,1044},691,80};
        case 80: return {{868,1040},715,81};
        case 81: return {{800,1040},739,82};
        case 82: return {{737,974},803,83};
        case 84: if(h.x<=610)return {{546,908},844,85};break;
        case 85: return {{490,906},844,86};
        case 86: return {{396,906},845,87};
        case 87: return {{298,906},844,88};
        case 88: return {{282,914},844,89};
        case 90: if(h.x>=264)return {{298,906},844,91};break;
        case 91: return {{396,906},845,92};
        case 92: return {{490,906},844,93};
        case 93: return {{546,908},844,94};
        case 94: return {{586,908},844,95};
        case 95: return {{644,900},878,96};
        case 97: return {{750,904},948,98};
        case 63: if(view.hasDiskLift)return {{1965,904},1076,64};break;
        case 67: if(std::abs(h.x-1032)<=30 && h.y<=1068)return {{1032,1020},730,68};break;
        case 69: if(view.liftHeight==770)return {{1082,1022},813,70};break;
        case 70: return {{1074,1006},845,71};
        case 71: return {{1032,1000},885,72};
        case 72: return {{1000,984},907,73};
        case 74: if(h.x>=1040)return {{1124,957},923,75};break;
        case 49: if(view.hasRamp)return {{1588,1016},732,50};break;
        case 50: if(h.x>=2032 && h.y>=1024)return {{2120,1018},922,51};break;
        case 51: return {{2096,1004},956,52};
        case 52: return {{2092,984},973,53};
        case 53: return {{2092,968},989,54};
        case 54: return {{2092,950},1005,55};
        case 55: return {{2092,936},1021,56};
        case 56: return {{2092,922},1037,57};
        case 57: return {{2092,908},1053,58};
        case 58: return {{2092,890},1068,59};
        case 59: return {{2056,884},1076,61};
        case 61: if(std::abs(h.x-1965)<=28 && h.y<=904)return {{1965,854},1123,62};break;
        case 43: if(h.x>=1370 && h.y>=1108)return {{1430,1135},588,44};break;
        case 44: return {{1472,1135},605,45};
        case 45: return {{1514,1135},645,46};
        case 46: return {{1514,1102},678,47};
        case 30: if(h.x<=1208 && h.y<=1112)return {{1172,1070},605,31};break;
        case 31: return {{1172,1054},629,32};
        case 32: return {{1172,1038},645,33};
        case 33: return {{1122,1056},691,34};
        case 35: if(std::abs(h.x-947)<=32 && h.y<=1064)return {{947,1024},763,12};break;
        case 12:
            if(control.ground==691)return {{947,1024},763,12};
            if(control.ground==763)return {{947,1010},837,12};
            break;
        case 13: return {{947,1024},763,41};
        case 41: return {{947,1044},691,36};
        case 36: if(h.x>=1096)return {{1172,1038},645,37};break;
        case 37: return {{1172,1054},629,38};
        case 38: return {{1172,1070},605,39};
        case 39: return {{1172,1100},572,40};
        case 40: if(h.y>=1116)return {{1168,1304},407,14};break;
        }
        return {};
    }
    Landing destination{};
    void constrainRouteCamera() {
        if(view.crossing>=76 && view.hasTerminal) {
            camera.x=std::clamp(camera.x,0,1088);
            camera.y=std::clamp(camera.y,0,472);
        } else if(view.crossing>=67) {
            camera.x=std::clamp(camera.x,704,1088);
            camera.y=std::clamp(camera.y,0,472);
        } else if(view.crossing>=50) {
            // The disk is only 31 pixels below the top of the map. Leave
            // space above the platform for the hero and the pickup animation.
            camera.x=std::clamp(camera.x,1472,2048);
            camera.y=std::clamp(camera.y,-94,568);
        } else {
            camera.x=std::clamp(camera.x,704,view.crossing>=42?1472:1088);
            camera.y=std::clamp(camera.y,view.crossing>=42?448:288,1224);
        }
    }
    // Latch the target until landing so leaving a trigger cannot cancel a jump.
    unsigned routeStep(unsigned edge) {
        auto &h=view.hero;
        unsigned ev=0;
        if(view.routeJump && (edge&EP_JUMP)) {
            destination=routeLanding();
            auto p=destination.at;
            if(terrain(layout.width).support(p.x,p.y)!=destination.height)return 0;
            control.interrupt(h);control.launch={h.x,h.y};
            control.enter(Control::Action::Vault);control.rx=control.ry=0;
            if(p.x!=h.x)h.face=p.x>h.x?1:-1;
            ev=EP_SOUND_JUMP;
        }
        if(control.state==Control::Action::Vault) {
            auto p=destination.at;
            bool drop=destination.next==14;
            int length=drop?64:32;
            control.frame=pack->moves[h.heavy].jump[control.age*32/length];
            int n=++control.age;
            h.x=control.launch.x+(p.x-control.launch.x)*n/length;
            h.y=control.launch.y+(p.y-control.launch.y)*n/length;
            h.z=(destination.height-control.ground)*n/length+n*(length-n)/(drop?22:6);
            if(n==length) {
                control.land(h,destination.height,false);motion.ground=control.ground;
                view.crossing=destination.next;
                if(view.crossing==12)h.face=1;
                if(view.crossing==83) {terminalBattle();ev|=EP_STAGE_AMBUSH;}
                if(view.crossing==89)bladeClock=0;
                if(view.crossing==98) {view.complete=!view.hasBoss1;ev|=EP_SOUND_PICK;}
                if(view.crossing==64 || view.crossing==73) {
                    diskWave(view.crossing);ev|=EP_STAGE_AMBUSH;
                }
                if(view.crossing==47) {
                    view.enemies=view.defeated+3;
                    for(Point pos:{Point{1580,1072},Point{1436,1060}}) {
                        units.push_back({Kind::Trans,pos.x,pos.y,4,4});
                        auto &e=units.back();e.guard.configure(e.type,e.x);
                        e.guard.speedX=128;e.guard.speedY=64;e.face=sign(h.x-e.x);
                    }
                    addDisc({1520,1060},50,40);
                    ev|=EP_STAGE_AMBUSH;
                }
                if(view.crossing==34) {
                    // createObjects2 places a pair of Trans1 on the upper shelf.
                    units.clear();view.enemies=view.defeated+2;
                    for(Point pos:{Point{917,1043},Point{909,1061}}) {
                        units.push_back({Kind::Trans,pos.x,pos.y,4,4});
                        auto &e=units.back();e.guard.configure(e.type,e.x);
                        e.guard.speedX=128;e.guard.speedY=64;e.face=1;
                    }
                    ev|=EP_STAGE_AMBUSH;
                }
                if(view.crossing==14) {
                    h.face=1;camera={1008,1073,268,18};
                    view.bridgeAge=0;ev|=EP_SOUND_PICK;
                }
            }
        } else control.frame=view.tick%(h.heavy?29:61);
        camera.x+=std::clamp(h.x-160-camera.x,-5,5);
        camera.y+=std::clamp(heroY()-h.z-124-camera.y,-10,10);
        constrainRouteCamera();
        camera.backY=std::max(18,98-camera.y/12);
        sync();
        return ev;
    }
    unsigned climbCandy(unsigned edge) {
        // Two assisted jumps up the narrow posts beneath the lollipop.
        auto &h=view.hero;
        unsigned ev=0;
        if(!control.airborne() && control.ground<837 && (edge&EP_JUMP)) {
            control.launch={h.x,h.y};
            control.enter(Control::Action::Vault);
            ev=EP_SOUND_JUMP;
        }
        if(control.airborne()) {
            int target=control.ground==691?1024:1010;
            int z=terrain(layout.width).support(947,target);
            control.frame=pack->moves[h.heavy].jump[control.age];
            int n=++control.age;
            h.y=control.launch.y+(target-control.launch.y)*n/32;
            h.z=(z-control.ground)*n/32+n*(32-n)/6;
            if(n==32) {control.land(h,z,false);motion.ground=z;}
        } else control.frame=view.tick%(h.heavy?29:61);
        camera.y+=std::clamp(heroY()-h.z-126-camera.y,-5,5);
        camera.y=std::clamp(camera.y,300,500);
        sync();
        return ev;
    }
    // ControlStage2Event1. The PC exits this first conversation without
    // awarding a key. The exchange is a separate, later event.
    unsigned conversation(unsigned edge) {
        auto &h=view.hero;
        unsigned ev=0;
        bool exchange=view.crossing>=15;
        if(view.crossing==17) {
            control.frame=view.tick%(h.heavy?29:61);
            if(++rewardAge>=143) {view.crossing=18;ev=EP_SOUND_PICK;}
        } else if(view.crossing==9 || view.crossing==15) {
            auto approach=[](int &v,int target,int speed){
                v+=std::clamp(target-v,-speed,speed);
            };
            approach(camera.x,1360,3);approach(camera.y,1056,2);
            bool walking=h.x!=1503 || h.y!=1340;
            h.face=h.x>1503?-1:1;
            approach(h.x,1503,2);approach(h.y,1340,1);
            control.frame=walking?(h.heavy?30:62)+view.tick%30:0;
            if(!walking && camera.x==1360 && camera.y==1056) {
                view.crossing=exchange?16:10;view.dialogue=1;conversationAge=0;
                ev=EP_STAGE_TALK;
            }
        } else {
            control.frame=view.tick%(h.heavy?29:61);
            conversationAge=std::min(144,conversationAge+1);
            if(exchange && view.dialogue==6)rewardAge=std::min(143,rewardAge+1);
            if(conversationAge>=12 && (edge&(EP_HIT|EP_JUMP))) {
                if(view.dialogue==6) {
                    view.crossing=exchange?17:11;view.complete=!view.hasTrade;view.dialogue=0;
                    pickupHeld=true;
                    ev=EP_SOUND_PICK;
                } else {
                    ++view.dialogue;conversationAge=0;ev=EP_STAGE_TALK;
                }
            }
        }
        sync();
        return ev;
    }
    int bubbleFrame() const {
        int i=view.dialogue-1;
        constexpr int starts[]={0,10,20,28,40,50};
        if(view.crossing==16) {
            constexpr int begin[]={65,75,85,95,125,135};
            constexpr int end[]={71,80,92,115,130,152};
            return std::min(end[i],begin[i]+conversationAge/2);
        }
        int start=starts[i];
        return std::min(lines[i],start+conversationAge/2);
    }
    void startRewards(bool heavy) {
        startCrossing(heavy,true);
        view.crossing=5;view.defeated=view.enemies=5;view.drops=3;
        view.hero.x=635;view.hero.y=1360;
        camera={475,1224,134,18};
        control.ground=motion.ground=terrain(layout.width).support(635,1360);
        sync();
    }
    // The retail attack press checks scanItem before starting a punch.
    // Give touch controls a symmetric reach, and pick just the closest drop.
    int pickupTarget() const {
        const auto &h=view.hero;
        if(!view.picking && !control.airborne() && h.hp && !h.z) {
            if(view.rainPhase==38 && view.rainKey && !view.rainSecondKey && control.ground==407 &&
               std::abs(h.x-1091)<=20 && std::abs(h.y-1067)<=16)return 9;
            if(view.rainPhase==26 && !view.rainKey && control.ground==732 &&
               std::abs(h.x-1467)<=20 && std::abs(h.y-865)<=16)return 8;
            if(view.crossing==75 && !view.centerDisk && control.ground==923)return 7;
            if(view.crossing==62 && !view.eastDisk && control.ground==1123)return 6;
            if(view.crossing==22 && view.westEnergy && std::abs(h.x-689)<=29 &&
               std::abs(h.y-1264)<=21)return 5;
            if(view.crossing==12 && !view.candy && control.ground==837)return 3;
            if(view.crossing==18 && !view.specialKey && std::abs(h.x-1566)<=29 &&
               std::abs(h.y-1300)<=20)return 4;
        }
        if(view.crossing!=5 || !view.hasSaws || !view.drops || view.picking ||
           !h.hp || h.z || damageTimer || control.airborne() || control.ground!=332)return 0;
        int best=0,distance=2000;
        auto consider=[&](int id,Point spot) {
            int dx=h.x-spot.x,dy=h.y-spot.y;
            if(!(view.drops&id) || std::abs(dx)>29 || std::abs(dy)>20)return;
            int d=dx*dx+dy*dy;
            if(d<distance) {best=id;distance=d;}
        };
        consider(1,energySpot);consider(2,mineSpot);
        return best;
    }
    unsigned pickupTick(int target) {
        auto &h=view.hero;
        if(!view.picking) {
            view.picking=target;pickupAge=0;pickupHeld=true;
            control.interrupt(h);
            int dx=(target==9?1091:target==8?1467:target==7?1124:target==6?1965:target==5?689:target==4?1566:target==3?947:target==1?energySpot.x:mineSpot.x)-h.x;
            if(dx)h.face=sign(dx);
            view.pickupNotice=0;
        }
        // A_PickUpItem uses frames 846..862, each held for two ticks.
        ++pickupAge;
        unsigned event=0;
        if(pickupAge==15) {
            if(view.picking<=2)view.drops&=~view.picking;
            if(view.picking==1 || view.picking==5) {
                if(view.picking==5)view.westEnergy=0;
                view.healed=std::min(view.picking==5?2:4,8-h.hp);
                h.hp+=view.healed;
            } else if(view.picking==3) {
                view.candy=1;view.crossing=13;
            } else if(view.picking==4) {
                view.specialKey=1;
            } else if(view.picking==6) {
                view.eastDisk=1;
            } else if(view.picking==7) {
                view.centerDisk=1;
            } else if(view.picking==8) {
                view.rainKey=1;
            } else if(view.picking==9) {
                view.rainSecondKey=1;
            } else {
                view.mines=1;view.healed=-1;
            }
            view.pickupNotice=72;
            event=EP_SOUND_PICK;
        }
        if(pickupAge>34) {
            if(view.picking==8) {
                if(view.hasRainLower)arriveRainLower();
                else {view.rainPhase=27;view.complete=1;}
            }
            if(view.picking==9) {
                if(view.hasRainEast)arriveRainEast();
                else {view.rainPhase=39;view.complete=1;}
            }
            if(view.picking==7) {view.crossing=76;view.complete=!view.hasTerminal;}
            if(view.picking==6) {view.crossing=63;view.complete=!view.hasDiskLift;}
            if(view.picking==4) {view.crossing=19;view.complete=!view.hasEastRoute;}
            view.picking=0;
        }
        sync();
        return event;
    }
    void resetBridge() {
        auto &h=view.hero;
        view.crossing=28;view.bridgeAge=0;
        h.x=998;h.y=1116;h.z=h.punch=h.walk=0;h.face=1;
        control=Control{};
        control.ground=motion.ground=572;
        camera={862,720,231,38};
    }
    void startWest(bool heavy,bool atBridge) {
        startIsland(heavy);
        view.crossing=20;view.hero.face=-1;
        if(atBridge) {
            view.defeated=view.enemies=10;
            resetBridge();
        }
        sync();
    }
    static constexpr Point westSteps[]={{666,1276},{708,1205},{751,1116},
                                        {843,1116},{931,1116},{958,1116},{998,1116}};
    // A fresh A press commits to one landing, including the narrow post at
    // (843,1116). Sample the destination on FLOOR2 before leaving the ledge.
    unsigned westJump(unsigned edge) {
        auto &h=view.hero;
        int phase=view.crossing;
        Point goal=westSteps[phase==20?0:phase-21];
        int z=terrain(layout.width).support(goal.x,goal.y);
        unsigned ev=0;
        if(!control.airborne() && (edge&EP_JUMP) && z>=452 && z<=572) {
            control.interrupt(h);control.launch={h.x,h.y};
            control.enter(Control::Action::Vault);control.rx=control.ry=0;
            h.face=phase==20?-1:1;
            ev=EP_SOUND_JUMP;
        }
        if(control.airborne()) {
            control.frame=pack->moves[h.heavy].jump[control.age];
            int n=++control.age;
            h.x=control.launch.x+(goal.x-control.launch.x)*n/32;
            h.y=control.launch.y+(goal.y-control.launch.y)*n/32;
            h.z=(z-control.ground)*n/32+n*(32-n)/6;
            if(n==32) {
                control.land(h,z,false);motion.ground=z;
                ++view.crossing;
                if(phase==20) {
                    units.clear();view.enemies=10;view.westEnergy=1;
                    addDisc({577,1230},80,40);addDisc({638,1265},60,30);
                    ev|=EP_STAGE_AMBUSH;
                }
                if(phase==22)view.westEnergy=0;
            }
        } else control.frame=view.tick%(h.heavy?29:61);
        camera.x+=std::clamp(h.x-(phase==20?186:136)-camera.x,-6,6);
        camera.y+=std::clamp(heroY()-h.z-124-camera.y,-6,6);
        camera.backY=std::max(18,98-camera.y/12);
        sync();
        return ev;
    }
    unsigned westTick() {
        auto &h=view.hero;
        if(view.crossing==34 && view.defeated==view.enemies && !control.airborne()) {
            view.crossing=35;control.interrupt(h);units.clear();pickupHeld=true;
            return EP_SOUND_PICK;
        }
        if(view.crossing==21 && view.defeated==10 && !control.airborne()) {
            view.crossing=22;control.interrupt(h);units.clear();
            pickupHeld=true;
            return EP_STAGE_LOOT;
        }
        // ControlStage2Event5 opens after 33 ticks. Give the player the
        // stair checkpoint on a miss instead of replaying the entire route.
        if(view.crossing==28) {
            if(!view.bridgeAge && h.x>=1072 && !control.airborne())view.bridgeAge=1;
            else if(view.bridgeAge && view.bridgeAge<80)++view.bridgeAge;
            if(h.x>=1152 && !control.airborne()) {
                if(!view.bridgeAge)view.bridgeAge=1;
                view.crossing=29;view.enemies=11;
                units.push_back({Kind::Stander,1216,1094,6,6});
                auto &guard=units.back().guard;
                guard.configure(Kind::Stander,1216);
                guard.speedX=90;guard.speedY=34;
                return EP_STAGE_AMBUSH;
            }
            if(view.bridgeAge>=34 && !control.airborne()) {
                control.interrupt(h);h.z=-5*(view.bridgeAge-33);
                return EP_STAGE_BREAK;
            }
        } else if(view.crossing>=29 && view.bridgeAge && view.bridgeAge<45)++view.bridgeAge;
        if(view.crossing==29 && view.defeated==11 && !control.airborne()) {
            view.crossing=30;control.interrupt(h);units.clear();pickupHeld=true;
            return EP_SOUND_PICK;
        }
        return 0;
    }
    unsigned rewardsTick() {
        auto &h=view.hero;
        unsigned ev=0;
        if(view.crossing==11 && view.hasWestRoute && !control.airborne() && h.x<=1232)view.crossing=20;
        if(view.crossing>=42)return eastTick();
        if(view.crossing>=20)return westTick();
        if(view.crossing==5 && !control.airborne()) {
            if(control.ground==407) {
                view.crossing=6;view.drops=0;bladeClock=110; // Middle blade visible on approach.
                ev|=EP_STAGE_SAWS;
            }
        }
        if(view.crossing==6 && h.x>=900 && !control.airborne()) {
            units.clear();view.enemies=8;view.crossing=7;
            addDisc({1080,1254},50,30);
            addDisc({1158,1320},60,60);
            addDisc({1214,1278},40,40);
            ev|=EP_STAGE_AMBUSH;
        }
        if(view.crossing==7 && view.defeated==8 && !control.airborne()) {
            view.crossing=8;
            if(view.hasIsland) {
                control.interrupt(h);
                units.clear();view.planted=0;
                ev|=EP_STAGE_ISLAND;
            } else {view.complete=1;ev|=EP_SOUND_PICK;}
        }
        if(view.crossing==8 && view.hasIsland && !control.airborne() &&
           h.x>1430 && h.x<1661 && h.y>1284 && h.y<1372) {
            control.interrupt(h);h.hurt=damageTimer=0;
            control.ground=motion.ground=407;
            view.crossing=9;
        }
        return ev;
    }
    unsigned crossingTick() {
        auto &h=view.hero;
        if(!h.hp)return 0;
        if(view.crossing==1 && view.defeated==2) {
            view.crossing=2;
            return EP_STAGE_GAP;
        }
        if(view.crossing==2 && !control.airborne() && h.x>=512 && control.ground==332)
            view.crossing=3;
        // Control3Stage2 (0x83a60): arm all three slots when the camera
        // reaches the far bank. Retain the player's HP and active character.
        if(view.crossing==3 && camera.x>430 && camera.y>1160) {
            view.crossing=4;view.enemies=5;spawnDelay=27;
            units.clear();
            return EP_STAGE_AMBUSH;
        }
        if(view.crossing==4 && spawnDelay && !--spawnDelay) {
            for(Point p:{Point{704,1330},Point{734,1350},Point{722,1378}}) {
                units.push_back({Kind::Trans,p.x,p.y,4,4});
                auto &e=units.back();
                e.guard.configure(e.type,e.x);
                e.guard.speedX=128;e.guard.speedY=64;
            }
        }
        if(view.crossing==4 && view.defeated==5 && !control.airborne()) {
            view.crossing=5;
            if(view.hasSaws) {
                view.drops=3;
                return EP_STAGE_LOOT;
            }
            view.complete=1;
            return EP_SOUND_PICK;
        }
        return view.hasSaws && view.crossing>=5?rewardsTick():0;
    }
    unsigned returnTick() {
        auto &h=view.hero;
        if(view.north==4)moveLift(true);
        if(control.airborne() || !h.hp || h.z)return 0;
        if(view.north==3 && (floor.data[18+7*(h.y/8*floor.cols+h.x/8)]>>2)==3) {
            view.north=4;view.liftHeight=533;liftDir=1;
            moveLift(true);
            control.ground=motion.ground=terrain(layout.width).support(h.x,h.y);
            return EP_STAGE_WEST_LIFT;
        }
        if(view.north==4 && control.ground>=597 && h.x<196 && h.y<760) {
            view.north=5;
            return EP_STAGE_UPPER;
        }
        if(view.north==5 && h.x>64 && h.x<112 && h.y<736) {
            if(view.hasThird) {
                view.gateX=62;view.gateY=720;
                beginPassage();
                view.passage=3;
            } else view.complete=1;
        }
        return 0;
    }
    void spawnNorth() {
        battle.step([&](int i,NorthBattle::Slot s) {
            int hp=s.color==0?3:2;
            units.push_back({Kind::Diod,s.x,s.y,hp,hp});
            units.back().diod.init(i,s.color);
            units.back().face=s.x<view.hero.x?1:-1;
        });
    }
    unsigned entranceTick() {
        const auto &h=view.hero;
        if(spawnDelay && !--spawnDelay) {
            addDisc(layout.placed.front().at,110,40);
        }
        if(!view.keyPhase && camera.x>150)view.keyPhase=1;
        if(view.keyPhase>0 && keyAge<83)++keyAge;
        if(view.keyPhase==1 && keyAge>=61)view.keyPhase=2;
        if(view.keyPhase==4)moveLift();
        if(control.airborne() || h.z || !h.hp || view.remaining)return 0;
        if(view.keyPhase==2 && std::abs(h.x-300)<=19 && std::abs(h.y-1160)<=14) {
            view.keyPhase=3;
            return EP_SOUND_PICK;
        }
        if(view.keyPhase==3 && (floor.data[18+7*(h.y/8*floor.cols+h.x/8)]>>2)==2) {
            view.keyPhase=4;
            view.liftHeight=342;
            writeHeight(62,135,404,1);
            writeHeight(63,135,0x8000+404);
            moveLift();
            control.ground=motion.ground=terrain(layout.width).support(h.x,h.y);
            return EP_STAGE_LIFT;
        }
        return 0;
    }
    // MAPBOSS1 uses the PC arena, body parts and 120 HP. The native combat
    // clock is independent of the MAP002 checkpoints and the enemy counter.
    struct Boss {
        int x=340,y=306,z=0,face=-1,frame=0,age=0;
        int rounds=0,hits=0,flash=0,shaking=0;
        int targetX=0,targetY=0,startX=0,startY=0;
        bool broken=false,connected=false;
    } boss;
    void arriveBoss() {
        auto &h=view.hero;
        swapBoss();
        boss=Boss{};units.clear();
        Point p=h.heavy?layout.max:layout.min;
        h={p.x,p.y,450,1,h.heavy,0,0,h.hp,0};
        control=Control{};motion=MotionState{};
        control.ground=motion.ground=terrain(456).support(p.x,p.y);
        control.frame=pack->moves[h.heavy].jump[20];
        view.crossing=view.passage=view.phase=view.defeated=view.liftHeight=0;
        view.gateX=view.gateY=view.bridgeAge=view.pickupNotice=0;
        view.mapWidth=layout.width;view.mapHeight=layout.height;
        view.bossPhase=1;view.bossHP=120;view.enemies=1;
        pickupHeld=false;damageTimer=door=passAge=0;
        camera={0,118,16,90};
    }
    void bossAction(int next) {
        view.bossPhase=next;
        boss.age=0;boss.connected=false;
    }
    unsigned bossTick(unsigned input,unsigned edge) {
        auto &h=view.hero;
        auto &b=boss;
        unsigned ev=0;
        int n=b.age++;
        int phase=view.bossPhase;
        if(b.flash)--b.flash;
        if(b.shaking)--b.shaking;
        if(h.hurt)--h.hurt;
        if(damageTimer)--damageTimer;
        if(phase==1) {
            h.z=std::max(0,450-n*n/5);
            if(!h.z)control.frame=0;
            if(n==48)ev|=EP_BOSS_SLAM;
            if(n>=64)bossAction(2);
            return ev;
        }
        if(phase==7) {
            b.frame=1388+std::min(57,n);
            if(n>=54)control.frame=h.heavy?2097+std::min(100,n-54):2104+std::min(106,n-54);
            if(n>=176) {
                if(view.hasMap3) {arriveRain();return EP_MAP3_ARRIVE;}
                view.complete=1;
            }
            return 0;
        }
        if((edge&EP_SWAP) && !control.airborne() && !damageTimer) {
            control.interrupt(h);h.heavy^=1;ev|=EP_SOUND_SWAP;
        }
        int dx=!!(input&EP_RIGHT)-!!(input&EP_LEFT);
        int dy=!!(input&EP_DOWN)-!!(input&EP_UP);
        if(!control.airborne() && (input&EP_HIT) && std::abs(b.x-h.x)<67 &&
           b.x!=h.x && !h.punch)h.face=sign(b.x-h.x);
        if(!control.airborne() && std::abs(b.y-h.y)<20 && std::abs(b.x-h.x)<34 &&
           dx==sign(b.x-h.x) && !b.z)dx=0;
        if(!damageTimer || control.airborne()) {
            bool running=control.running();
            ev|=control.step(h,terrain(455),pack->moves[h.heavy],camera,
                             damageTimer?0:dx,damageTimer?0:dy,damageTimer?0:input,damageTimer?0:edge);
            if(!running && control.running())++view.runs;
            if(ev&EP_STAGE_RUN) {
                if(control.longHop)++view.longJumps;else ++view.shortJumps;
            }
            if(ev&EP_SOUND_SWING)b.hits=0;
            motion.ground=control.ground;
        }
        int gap=std::abs(h.x-b.x),depth=std::abs(h.y-b.y);
        if(!damageTimer && control.active && !b.hits && phase!=6 && depth<=21 &&
           gap<=((h.heavy || control.airborne())?63:55) && (b.x-h.x)*h.face>=-8 &&
           h.z-b.z<68 && b.z-h.z<38) {
            control.confirm(h);b.hits=1;b.flash=9;
            int damage=3+2*control.damage+(phase==5?3:0);
            view.bossHP=std::max(0,view.bossHP-damage);
            ev|=EP_SOUND_HIT;
            if(control.chain>=3)ev|=EP_STAGE_HEAVY;
            if(!view.bossHP) {
                view.defeated=1;bossAction(7);b.z=0;b.frame=1388;
                h.z=0;control=Control{};h.punch=h.walk=0;
                control.ground=motion.ground=terrain(455).support(h.x,h.y);
                return ev|EP_BOSS_CLEAR;
            }
            if(!b.broken && view.bossHP<=60) {
                bossAction(6);b.z=0;b.frame=592;
                return ev|EP_STAGE_BREAK;
            }
        }
        auto hurt=[&]() {
            if(h.hurt || b.connected)return;
            b.connected=true;h.hurt=64;damageTimer=8;
            h.hp=std::max(0,h.hp-1);ev|=EP_STAGE_DAMAGE;
            if(!control.airborne()) {
                control.interrupt(h);
                control.move(h,terrain(455),b.face*8*256,0);
                motion.ground=control.ground;
            }
            if(!h.hp)view.complete=-1;
        };
        int offset=b.broken?1100:0;
        if(phase==2) {
            if(gap)b.face=sign(h.x-b.x);
            if(gap>42)b.x+=b.face*(b.broken || n%3?2:1);
            if(depth>3)b.y+=sign(h.y-b.y);
            b.y=std::clamp(b.y,284,380);
            b.frame=offset+37+n%34;
            if((gap<=44 && depth<=8) || n>=176) {
                ++b.rounds;
                if(b.rounds%2==0 || n>=176) {
                    // Land beside the captured target so the prone HDD never
                    // obscures a stationary hero during recovery.
                    b.startX=b.x;b.startY=b.y;
                    b.targetX=h.x-b.face*38;b.targetY=h.y;
                    if(b.targetX<32 || b.targetX>448)b.targetX=h.x+b.face*38;
                    bossAction(4);
                } else bossAction(3);
            }
        } else if(phase==3) {
            // A wind-up commits the facing direction, leaving room to sidestep.
            b.frame=offset+209+std::min(36,n*37/60);
            if(n>=28 && n<=38 && (h.x-b.x)*b.face>=-3 && gap<72 && depth<16 && h.z<31)hurt();
            if(n>=59)bossAction(5);
        } else if(phase==4) {
            b.frame=offset+448+n;
            int t=std::clamp(n-18,0,36);
            b.x=b.startX+(b.targetX-b.startX)*t/36;
            b.y=b.startY+(b.targetY-b.startY)*t/36;
            b.z=t*(36-t)/4;
            if(n==54) {
                ev|=EP_BOSS_SLAM;b.shaking=12;
                if(std::abs(h.x-b.x)<90 && std::abs(h.y-b.y)<36 && h.z<18)hurt();
            }
            if(n>=114) {
                b.face=h.x<b.x?-1:1;
                if(std::abs(b.x-h.x)<27 && depth<18)
                    b.x=std::clamp(h.x-b.face*32,32,448);
                bossAction(5);
            }
        } else if(phase==5) {
            b.frame=offset+(b.flash?247+9-b.flash:n%36);
            if(n>=(b.broken?26:42))bossAction(2);
        } else if(phase==6) {
            b.frame=592+n;
            if(n>=67) {b.broken=true;bossAction(2);}
        }
        int focus=h.x+std::clamp((b.x-h.x)/2,-88,88);
        camera.x+=std::clamp(std::clamp(focus-160,0,160)-camera.x,-4,4);
        camera.y+=std::clamp(std::clamp(std::max(h.y,b.y)-166,118,200)-camera.y,-3,3);
        return ev;
    }
    unsigned tick(unsigned input) {
        if(view.complete) return 0;
        int &time=view.tick;
        time=(time+1)%36000;
        unsigned ev=0, edge=input & ~held;
        held=input;
        if(view.crossing==9 || view.crossing==10 ||
           (view.crossing>=15 && view.crossing<=17))return conversation(edge);
        if(view.passage) {
            ev=passageTick();
            sync();
            return ev;
        }
        if(layout.cliff) {ev=cliffTick(input,edge);sync();return ev;}
        if(layout.rain) {ev=rainTick(input,edge);sync();return ev;}
        if(view.bossPhase) {
            ev=bossTick(input,edge);sync();return ev;
        }
        if(view.crossing==98 && view.hasBoss1) {
            if(input&EP_UP) {
                view.gateX=726;view.gateY=904;
                beginPassage();view.passage=5;
            }
            sync();return 0;
        }
        if(view.north==1)spawnNorth();
        if(view.north>=3) {
            ev|=returnTick();
            if(view.complete || view.passage) {sync();return ev;}
        }
        if(layout.second && !layout.third && !view.north)ev|=entranceTick();
        auto &h=view.hero;
        if(h.hurt) --h.hurt;
        if(damageTimer) --damageTimer;
        if(!detailed() && h.punch) --h.punch;
        if(motion.window) --motion.window;
        if(!motion.window) motion.chain=0;
        if(view.pickupNotice)--view.pickupNotice;
        if(!(input&EP_HIT))pickupHeld=false;
        if(pickupHeld)input&=~EP_HIT;
        if(view.picking)return pickupTick(view.picking);
        if((edge&EP_HIT) && !(edge&(EP_JUMP|EP_SWAP))) {
            if(int target=pickupTarget())return pickupTick(target);
            if(int action=tradeAction()) {
                if(action==5) {returnToDiskLift();return EP_SOUND_PICK;}
                if(action==7) {
                    view.centerDisk=0;view.crossing=90;view.liftHeight=878;
                    control.interrupt(h);h.face=1;pickupHeld=true;sync();
                    return EP_STAGE_WEST_LIFT;
                }
                if(action==6) {
                    view.eastDisk=0;view.crossing=69;
                    pickupHeld=true;control.interrupt(h);sync();
                    return EP_STAGE_LIFT;
                }
                if(action==4) {eastRoad();return EP_STAGE_AMBUSH;}
                if(action==3) {
                    view.candy=0;view.crossing=15;
                    control.interrupt(h);
                    return conversation(0);
                }
                candyCheckpoint(action==2);
                return EP_SOUND_PICK;
            }
        }
        // Sequential pole jumps accept held A. The first jump and the
        // jump onto the disk still require a new press.
        if(view.crossing>=51 && view.crossing<=59 && (input&EP_JUMP))edge|=EP_JUMP;
        if(view.crossing==96) {
            control.ground=motion.ground=++view.liftHeight;
            control.frame=view.tick%(h.heavy?29:61);
            camera.y=heroY()-124;
            if(view.liftHeight==918)view.crossing=97;
            sync();return view.crossing==97?EP_SOUND_PICK:0;
        }
        const int phase=view.crossing;
        if(view.hasTerminal && ((phase>=76 && phase<=82) || (phase>=85 && phase<=88) ||
                               (phase>=91 && phase<=95) || phase==97)) {
            if(input&EP_JUMP)edge|=EP_JUMP;
            return routeStep(edge);
        }
        if(view.crossing==69 && view.liftHeight<770) {
            control.ground=motion.ground=++view.liftHeight;
            control.frame=view.tick%(h.heavy?29:61);
            camera.y=heroY()-124;sync();
            return view.liftHeight==770 ? EP_SOUND_PICK:0;
        }
        if(view.crossing>=69 && view.crossing<=72 && (input&EP_JUMP))edge|=EP_JUMP;
        if(view.hasUpperRoute && (view.crossing==63 || view.crossing==68 || view.crossing==75 ||
           (view.crossing>=69 && view.crossing<=72) || view.crossing==49 || view.crossing==62 ||
           (view.crossing>=51 && view.crossing<=59) || view.crossing==12 || view.crossing==13 ||
           view.crossing==41 || (view.crossing>=44 && view.crossing<=46) || (view.crossing>=31 && view.crossing<=33) ||
           (view.crossing>=37 && view.crossing<=39) ||
           (view.crossing>=30 && control.state==Control::Action::Vault) ||
           (view.routeJump && (edge&EP_JUMP))))return routeStep(edge);
        if(view.crossing==12 || view.crossing==13)return climbCandy(edge);
        if(view.crossing==28 && h.z<0 && !control.airborne()) {
            if(++view.bridgeAge>=60)resetBridge();
            else h.z-=6;
            sync();
            return 0;
        }
        if((edge&EP_SWAP) && !damageTimer && (!detailed() || !control.airborne())) {
            control.interrupt(h);
            h.heavy^=1; h.punch=0; motion.chain=0;
            ev|=EP_SOUND_SWAP;
        }
        int dx=!!(input&EP_RIGHT)-!!(input&EP_LEFT);
        int dy=!!(input&EP_DOWN)-!!(input&EP_UP);
        if(view.crossing==28 || view.crossing==89 || view.crossing==90)dy=0;
        if((view.crossing>=23 && view.crossing<=27) ||
           ((view.crossing==20 || view.crossing==22) &&
            (control.state==Control::Action::Vault ||
             (!control.airborne() && !damageTimer && (edge&EP_JUMP) &&
              (view.crossing==20?h.x<=780:h.x>=642)))))return ev|westJump(edge);
        if(damageTimer) dx=dy=0;
        if(view.crossing>=6)bladeClock=(bladeClock+1)%(280*221);
        if(blast)--blast;
        if(view.crossing==7 && view.mines && dy>0 && (edge&EP_HIT) &&
           !damageTimer && !control.airborne() && !h.punch) {
            mine={h.x,h.y};mineAge=0;view.planted=1;view.mines=0;
            input&=~EP_HIT;edge&=~EP_HIT;ev|=EP_STAGE_MINE;
        }
        if(view.planted && (mineAge>=30 || ++mineAge==30)) {
            for(const auto &e:units)if(e.hp && std::abs(e.x-mine.x)<23 && std::abs(e.y-mine.y)<15) {
                view.planted=0;blast=16;ev|=EP_STAGE_BREAK;
                for(auto &victim:units)if(victim.hp && std::abs(victim.x-mine.x)<40 && std::abs(victim.y-mine.y)<22) {
                    victim.hp=0;victim.flash=21;++view.defeated;
                }
                break;
            }
        }
        bool active=false;
        if(!detailed()) {
            if((edge&EP_JUMP) && !h.z && motion.air<0 && !damageTimer) {
                if(pack) {
                    motion.air=0; motion.launch={h.x,h.y}; h.punch=0;
                    motion.jumpScale=dy<0 && h.x>=2600 ? 2:1;
                } else vz=10;
                ev|=EP_SOUND_JUMP;
            } else if(motion.air>=0)++motion.air;
            if(pack && motion.air>=0)h.z+=motion.jumpScale*pack->moves[h.heavy].rise[motion.air];
            if(!pack && (h.z || vz)) {h.z=std::max(0,h.z+vz);vz=h.z?vz-1:0;}
            if(dx && h.punch<7)h.face=dx;
            if(!h.punch && !damageTimer && (input&EP_HIT)){
                if(pack) {
                    auto &moves=pack->moves[h.heavy].attacks;
                    motion.attack=motion.air>=0?0:1+motion.chain%(int(moves.size())-1);
                    motion.chain=motion.attack;
                    h.punch=int(moves[motion.attack].flags.size());
                    motion.window=h.punch+12;
                } else h.punch=h.heavy?23:16;
                swing=(swing+1)%100000;
                ev|=EP_SOUND_SWING;
            }
            active=h.punch>=9 && h.punch<=13;
            if(pack && h.punch) {
                const auto &flags=pack->moves[h.heavy].attacks[motion.attack].flags;
                active=flags[flags.size()-h.punch]==3;
            }
        }
        // Keep the closest unengaged group in view until its encounter ends.
        int limit=layout.third?(view.crossing>=8?1640:view.crossing>=6?1240:view.crossing?755:390):view.north?1190:layout.second?(view.upper==3?1060:550):layout.width-20;
        if(view.crossing>=50)limit=2152;
        for(size_t i=0;i<units.size();++i) {
            const auto &e=units[i];
            if(!foe(e.type) || !e.hp || e.diod.fall)continue;
            if(!layout.second)limit=std::min(limit,layout.placed[i].at.x+120);
            if(!h.z && !control.airborne() && dx && (!detailed() || std::abs(control.ground-floor.heightAt(e.x,e.y,layout))<=16) && sign(e.x-h.x)==dx && std::abs(e.x-h.x)<=27 &&
               std::abs(e.y-h.y)<17)dx=0;
        }
        int speed=(h.heavy || dy)?2:3;
        if(h.punch>=9 && !h.z)speed=1;
        if((input&EP_HIT) && !h.z && !control.airborne() && (!detailed() || !h.punch)) {
            int near=h.heavy?57:49;
            for(auto &e:units)if(e.hp && !e.diod.fall && foe(e.type) && std::abs(h.y-e.y)<21 &&
                                  std::abs(e.x-h.x)<near && e.x!=h.x) {
                near=std::abs(e.x-h.x);
                if(h.punch>13 || h.punch<7)h.face=sign(e.x-h.x);
                if(dx && h.face!=dx)dx=0;
            }
        }
        if(detailed()) {
            if(!damageTimer || control.airborne()) {
                const bool wasRunning=control.running();
                ev|=control.step(h,terrain(limit),pack->moves[h.heavy],camera,dx,dy,
                                 damageTimer?0u:input,damageTimer?0u:edge);
                if(!wasRunning && control.running())++view.runs;
                if(ev&EP_STAGE_RUN) {
                    if(control.longHop)++view.longJumps;
                    else ++view.shortJumps;
                }
                if(ev&EP_SOUND_SWING)swing=(swing+1)%100000;
                active=control.active;
            }
            // A missed jump can return to a lift which moved during flight.
            if(layout.second && view.keyPhase==4 && !control.airborne() &&
               h.y>=1080 && h.y<1104 && h.x>=448 && h.x<504)
                control.ground=terrain(limit).support(h.x,h.y);
            if(view.north==4 && !control.airborne() && h.y>=736 && h.y<760 &&
               h.x>=136 && h.x<208)control.ground=terrain(limit).support(h.x,h.y);
            if(openEast())ev|=EP_STAGE_STAIRS;
            motion.ground=control.ground;
            motion.air=control.airborne()?control.age:-1;
        } else if(pack) moveHD(dx,dy,limit);
        else {
            int nextX=std::min(h.x+dx*speed,limit);
            int slope=view.hasFloor ? 0 : center(nextX)-center(h.x);
            if(pass(nextX,h.y+slope,h)) {
                h.x=nextX;
                h.y+=slope;
            }
            int nextY=h.y+dy*(1+(time%2));
            if(pass(h.x,nextY,h))h.y=nextY;
            h.walk=(dx || dy)?(h.walk+1)%24:0;
        }
        auto receiveHit=[&](int direction) {
            h.hp=std::max(0,h.hp-1);
            damageTimer=8; h.hurt=64;
            ev|=EP_STAGE_DAMAGE;
            int x=h.x+direction*8;
            if(detailed() && motion.air<0) {
                control.interrupt(h);
                control.move(h,terrain(limit),direction*8*256,0);
                motion.ground=control.ground;
            } else if(x<=limit && motion.air<0 && pass(x,h.y,h)) h.x=x;
        };
        if(view.crossing==50) {
            for(auto &roller:rollers) {
                roller.step();
                if(!roller.live || h.hurt || std::abs(roller.x-h.x)>23 ||
                   std::abs(roller.y-h.y)>11)continue;
                // Use local elevation for both actors on the slope.
                if(h.z<26-std::abs(roller.x-h.x)/3)receiveHit(-1);
            }
        }
        view.phase=0;
        if((view.crossing==89 || view.crossing==90) && !h.hurt && h.z<22) {
            for(auto &s:terminalBlades)if(s.live(bladeClock) && std::abs(h.x-s.x)<12) {
                receiveHit(h.x<s.x?-1:1);break;
            }
        }
        if(view.crossing>=6 && !h.hurt && control.ground+h.z<427) {
            for(auto &b:blades)if(b.live(bladeClock) && std::abs(h.x-b.x)<18 &&
                std::abs(h.y-b.drawY-107-(h.x-b.x))<15 && std::abs(h.y-b.y)<22) {
                receiveHit(h.x<b.x?-1:1);break;
            }
        }
        bool engaged=false;
        for(auto &e:units) {
            if(e.flash) --e.flash;
            if(e.stun) --e.stun;
            if(e.cooldown) --e.cooldown;
            if(!e.hp)continue;
            if(!detailed() && e.type==Kind::Belt && !h.z && h.y>=e.y && h.y<=e.y+43 && h.x>=e.x-40 && h.x<=e.x) {
                int x=h.x+(e.x<1900?1:-1);
                if(x<=limit && motion.air<0 && pass(x,h.y,h)) h.x=x;
            }
            if(!foe(e.type) && e.type!=Kind::Capacitor) continue;
            int diff=e.x-h.x,depth=e.y-h.y;
            int range=diff*h.face;
            if(active && !e.diod.fall && e.hitBy!=swing && !damageTimer && strike(e,range,depth)) {
                if(detailed()) {
                    control.confirm(h);
                    if(control.airborne() || control.chain==2)ev|=EP_STAGE_MEDIUM;
                    else if(control.chain==3)ev|=EP_STAGE_HEAVY;
                    else if(control.chain>3)ev|=EP_STAGE_FINISH;
                }
                e.hitBy=swing;
                e.flash=10; e.stun=17; e.warning=0; e.cooldown=24;
                e.hp=std::max(0,e.hp-(detailed()?control.damage:(h.heavy?2:1)));
                ev|=EP_SOUND_HIT;
                if(!e.hp) {
                    ev|=EP_STAGE_BREAK; e.flash=21;
                    if(e.type==Kind::Diod)battle.defeated(e.diod.id);
                    if(foe(e.type))++view.defeated;
                    else h.hp=std::min(8,h.hp+2);
                    continue;
                }
                if(e.type==Kind::Diod) {
                    e.face=-h.face;
                    e.x=layout.third?std::clamp(e.x+4*h.face,580,754):std::clamp(e.x+4*h.face,870,1180);
                } else if(detailed() && e.type==Kind::Disc) {
                    e.face=-h.face;
                    e.disc.struck();
                    e.stun=28;
                } else if(guardArt(e.type)) {
                    e.face=-h.face;
                    e.guard.enter(GuardMotion::State::Recoil);
                } else if(foe(e.type) && foeStep(e,e.x+h.face*7,e.y))e.x=std::clamp(e.x+h.face*7,layout.view.x+18,layout.width-20);
            }
            if(e.type==Kind::Diod) {
                if(e.diod.step(e.x,e.y,e.face,e.warning,e.cooldown,e.stun,h,control.ground,layout.third))
                    receiveHit(e.face);
                if(std::abs(diff)<80)engaged=true;
                continue;
            }
            if(detailed() && e.type==Kind::Disc) {
                if(view.upper==1 && e.y<900) {
                    e.disc.frame=550+time%31;
                    continue;
                }
                if(std::abs(diff)<=178 && std::abs(depth)<=78)engaged=true;
                if(e.disc.step(e.x,e.y,e.face,floor,layout,pack->cast[2],h,control.ground))
                    receiveHit(e.face);
                e.warning=e.disc.warning()?1:0;
                continue;
            }
            if(guardArt(e.type)) {
                bool nearby=std::abs(diff)<=178 && std::abs(depth)<=78 &&
                            std::abs(control.ground-floor.heightAt(e.x,e.y,layout))<=54;
                engaged|=nearby;
                bool blocked=false;
                for(const auto &other:units) {
                    if(!other.hp || !foe(other.type) || std::abs(other.y-e.y)>=24)continue;
                    int gap=(e.x-other.x)*sign(diff);
                    if(gap>0 && gap<33 && std::abs(floor.heightAt(e.x,e.y,layout)-
                                                    floor.heightAt(other.x,other.y,layout))<=6)blocked=true;
                }
                if(e.guard.step(e.x,e.y,e.face,floor,layout,pack->cast[guardBank(e)],
                                h,control.ground,nearby,blocked))receiveHit(e.face);
                e.warning=e.guard.warning;
                continue;
            }
            if(!foe(e.type) || std::abs(diff)>178) continue;
            if(pack && (std::abs(depth)>78 || std::abs(motion.ground-floor.heightAt(e.x,e.y,layout))>54))continue;
            engaged=true;
            if(e.stun)continue;
            int reach=e.type==Kind::Disc?30:39;
            if(!e.warning) {
                e.face=sign(-diff);
                if(!e.face)e.face=-1;
                if(std::abs(depth)>4 && time%2==0 && foeStep(e,e.x,e.y-sign(depth))) e.y-=sign(depth);
                bool crowded=false;
                for (const auto &other:units) {
                    if (&other==&e || !other.hp || !foe(other.type)) continue;
                    int space=(e.x-other.x)*sign(diff);
                    if(space>0 && space<33 && std::abs(e.y-other.y)<24)crowded=true;
                }
                if(!crowded && std::abs(diff)>reach-6 && foeStep(e,e.x-sign(diff),e.y) && (time%3 || e.type==Kind::Disc))e.x-=sign(diff);
                if(!e.cooldown && std::abs(diff)<=reach && std::abs(depth)<15)
                    e.warning=e.type==Kind::Stander?22:28;
            } else if(!--e.warning) {
                e.cooldown=54;
                if(!h.hurt && (detailed()?std::abs(control.ground+h.z-floor.heightAt(e.x,e.y,layout))<14:h.z<14) && std::abs(diff)<=reach+6 && std::abs(depth)<20) {
                    receiveHit(e.face);
                }
            }
        }
        if(engaged)view.phase=1;
        if(pack && motion.air<0 && h.x<2664 && !level(h.x+18,h.y))view.phase=3;
        if(pack && h.x>=2664 && h.y>=1088)view.phase=4;
        if(!h.hp)view.complete=-1;
        if(layout.second) {
            view.phase=engaged?1:0;
            if(!view.upper && view.keyPhase==4 && h.hp && !control.airborne() &&
               h.y<1080 && control.ground>=404) {
                upperLanding();
                ev|=EP_SOUND_PICK|EP_STAGE_UPPER;
            }
            if(view.upper==1 && view.enemies-view.defeated==1)view.upper=2;
            if(view.upper==2 && view.enemies==view.defeated)view.upper=3;
        } else if(view.defeated==view.enemies && h.hp) {
            view.phase=2;
            int gx=h.x-layout.gate.x,gy=h.y-layout.gate.y;
            if(gx>2 && gx<50 && gy>7 && gy<16 && h.z==0 && motion.air<0) {
                if(view.hasNext)beginPassage();
                else view.complete=1;
                ev|=EP_SOUND_PICK;
            }
        }
        if(view.crossing>=50) {
            camera.x+=std::clamp(h.x-146-camera.x,-5,5);
            camera.y+=std::clamp(heroY()-h.z-124-camera.y,-6,6);
            camera.backY=std::max(18,98-camera.y/12);
        } else camera.follow(h.x,pack?heroY():project(h.x,h.y),layout.width,layout.height,layout.second);
        if(pack && (h.x>=2600 || (layout.second && view.keyPhase==4))) {
            int target=std::clamp(heroY()-128,0,layout.height-SH);
            camera.y+=std::clamp(target-camera.y,-4,4);
            if(layout.second)camera.backY=std::max(18,98-camera.y/12);
        }
        if(layout.third) {
            if(view.crossing<50 && (control.state==Control::Action::Vault || view.crossing>=6)) {
                int target=heroY()-h.z-124;
                camera.y+=std::clamp(target-camera.y,-5,5);
                camera.backY=std::max(18,98-camera.y/12);
            }
            if(view.hasUpperRoute && view.crossing>=30) {
                constrainRouteCamera();
            } else if(view.crossing>=20) {
                camera.x=std::clamp(camera.x,384,1088);
                camera.y=std::clamp(camera.y,672,1224);
            } else camera.y=std::clamp(camera.y,1024,1224);
            if(view.crossing)ev|=crossingTick();
            else if(h.hp && !control.airborne() && control.ground>=343 && h.x>=334) {
                view.complete=1;ev|=EP_SOUND_PICK;
            }
        }
        if(view.upper==3 && !view.north && h.hp && !control.airborne() &&
           control.ground>=580 && northEntry(camera)) {
            if(view.hasNorth) {beginNorth();ev|=EP_STAGE_NORTH;}
            else view.complete=1;
            ev|=EP_SOUND_PICK;
        }
        if(view.north==1 && view.defeated==16 && h.hp) {
            view.north=2;ev|=EP_STAGE_KEY;
        }
        if(view.north==2 && h.hp && !control.airborne() && control.ground>=640 &&
           std::abs(h.x-836)<=18 && std::abs(h.y-662)<=16) {
            view.north=3;ev|=EP_SOUND_PICK|EP_STAGE_RETURN;
        }
        sync();
        return ev;
    }
};

// The HD map and actors share one camera and one depth-ordered compositor.
// The output is opaque. Only the small camera window is blended each frame.
struct HDView:PixelCanvas {
    const Game &g;
    const hd::Pack &pack;
    int cx,cy,t;
    HDView(const Game &game,uint8_t *out):PixelCanvas{EP_HD_W,EP_HD_H,out},
        g(game),pack(*g.pack),cx(g.camera.x),cy(g.camera.y),t(g.view.tick) {}
    void blit(const hd::Image &im,int x,int y,bool flip=false,bool light=false,int trimTop=0,int trimBottom=0) {
        const int endX=std::min(x+im.w,W),endY=std::min(y+im.h-trimBottom,H);
        for(int j=std::max(0,y+trimTop);j<endY;++j) {
            auto row=im.pixels.data()+4*(j-y)*im.w;
            for(int i=std::max(0,x);i<endX;++i) {
                auto src=row+4*(flip?im.w-1-(i-x):i-x);
                int a=src[3];
                if(!a)continue;
                auto dst=pixels+4*(j*W+i);
                if(a==255 && !light)std::memcpy(dst,src,4);
                else for(int k=0;k<3;++k) {
                    int c=light?(src[k]+2*a)/3:src[k];
                    dst[k]=uint8_t(c+((255-a)*dst[k]+127)/255);
                }
            }
        }
    }
    void actor(int bank,int frame,int x,int y,int face,bool light) {
        const auto &b=pack.cast[bank];
        for(auto &p:b.frames.at(frame)) {
            auto &im=b.images.at(p.id);
            int left=x+face*2*p.x-(face<0?im.w:0);
            blit(im,left,y+2*p.y,face<0,light);
        }
    }
    void shadow(int x,int y) {
        for(int j=-6;j<=6;++j)for(int i=-29;i<=29;++i) {
            if(unsigned(x+i)>=unsigned(W) || unsigned(y+j)>=unsigned(H))continue;
            int d=i*i+22*j*j;
            if(d>840)continue;
            auto p=pixels+4*((y+j)*W+x+i);
            for(int k=0;k<3;++k)p[k]=uint8_t(p[k]*(126+d/8)/256);
        }
    }
    // The face and arrows on the MAP002 belt use the first BACKST2 images.
    void belt(int ox=0,int oy=0) {
        auto draw=[&](int i,int x,int y) {blit(pack.conveyor[i],2*(x+ox-cx),2*(y+oy-cy));};
        auto &h=g.view.hero;
        for(int side=0;side<2;++side) {
            int x=950+56*side,y=1100-2*side;
            double angle=std::atan2(double(y+oy-g.heroY()+h.z+25),double(h.x-x-ox));
            int frame=(int(std::round(angle*7/3.14159265))+14)%14;
            draw(frame,x-5+int(std::cos(angle)*7),y-4-int(std::sin(angle)*5));
            int blink=(t+3*side)%168;
            if(blink<12)draw(23+2*(std::min(blink,11-blink)/2)+side,934+57*side,1089-side);
        }
        for(int phase:{6,156,306}) {
            int age=(t*3+phase)%450;
            int i=age<330?14:age<339?15:age<346?16:age<357?17:
                  age<366?18:age<375?19:age<384?20:21;
            if(age<390)draw(i,966+age/4,1130+age/4);
        }
        draw(22,955,1110);
    }
    void islandEvent() {
        int x=2*(1570-cx),y=2*(1180-cy);
        shadow(x,y+3);
        const int phase=g.view.crossing,page=g.view.dialogue;
        int frame=page>=3 || phase>=11?74+t/4%16:t/4%15;
        if(phase>=18 || (phase==16 && page>=4))frame=55+t/4%18;
        if(phase==17 || (phase==16 && page==6))frame=16+g.rewardAge/4;
        for(auto &p:pack.kid.frames.at(frame))
            blit(pack.kid.images.at(p.id),x+2*p.x,y+2*p.y);
        if(phase==18 && !g.view.specialKey) {
            for(auto &p:pack.items.frames.at(1547))
                blit(pack.items.images.at(p.id),2*(1566+p.x-cx),2*(1204+p.y-cy));
            glint(2*(1566-cx),2*(1178-cy)-t/6%4,6,gold);
        }
        if(phase!=10 && phase!=16)return;
        bool player=phase==16?page==2:page==3 || page==5;
        // Keep the PC bubble and all of its glyphs together above the actors.
        int bx=player?304:210,by=player?212:248;
        for(auto &p:pack.talk.frames.at(g.bubbleFrame()))
            blit(pack.talk.images.at(p.id),bx+2*p.x,by+2*p.y);
    }
    // MAP003's short belts are seen obliquely. Across the belt, x and y
    // increase together, so each diagonal x-y is one point along the belt.
    // Invert the projected circular arc to sample the same moving material
    // on both the flat run and the rollers. Distances are in HD pixels.
    void eastBelt(int left,int right,int first,int pitch) {
        const auto &im=pack.rainArrows[0];
        if(!im.w || !im.h)return;
        constexpr int radius=48,top=1969;
        // About 105 original pixels per second at 60 ticks/s. Round the
        // number of full pitches over the game clock's ten-minute cycle
        // so the material advances normally across the 35999 -> 0 tick.
        constexpr int cycle=36000;
        const int repeats=(cycle*7/2+pitch/2)/pitch;
        float phase=float((t%cycle)*repeats%cycle)*pitch/cycle;
        // At 45 degrees the outgoing surface turns behind the front rim.
        const int last=right+19;
        if(last+top+24<2*cx || first+top-10>=2*cx+W)return;
        for(int q=first;q<=last;++q) {
            int roll=q-std::clamp(q,left,right);
            float height=0,travel=float(q);
            if(roll) {
                constexpr float quarterPi=0.7853981634f;
                float angle=std::asin((radius+roll)/(radius*std::sqrt(2.f)))-quarterPi;
                height=radius*(1-std::cos(angle));
                travel+=radius*angle-roll;
            }
            // The incoming edge is partly hidden behind the platform.
            int light=std::min(256,(q-first+1)*24);
            light=light*int(256-std::min(90.f,height*2))/256;
            for(int row=int(height)-8;row<=int(height)+8;++row) {
                int y=top+row-2*cy,x=top+row+q-2*cx;
                if(unsigned(x)>=unsigned(W) || unsigned(y)>=unsigned(H))continue;
                float v=row+0.5f-height;
                float u=travel+v-phase-left;
                u-=pitch*std::floor((u+pitch/2)/pitch);
                if(u< -9.5f || u>=9.5f || v< -8.5f || v>=8.5f)continue;
                // Filter fractional texels on the turn. Treat samples
                // outside the stamp as transparent, including its outline.
                // Reuse the uphill stamp. Map its upper right, upper left
                // and lower left corners onto (0,0), (18,5), (15,16).
                // Invert that basis before sampling the premultiplied art.
                const float a=u+9,b=v+8;
                float fx=(1-(11*a+3*b)/213)*im.w-0.5f;
                float fy=(18*b-5*a)/213*im.h-0.5f;
                int sx=int(std::floor(fx)),sy=int(std::floor(fy));
                int wx=int((fx-sx)*256),wy=int((fy-sy)*256);
                int rgba[4]={};
                for(int j=0;j<=1;++j)for(int i=0;i<=1;++i) {
                    if(unsigned(sx+i)>=unsigned(im.w) || unsigned(sy+j)>=unsigned(im.h))continue;
                    int weight=(i?wx:256-wx)*(j?wy:256-wy);
                    auto src=im.pixels.data()+4*((sy+j)*im.w+sx+i);
                    for(int c=0;c<4;++c)rgba[c]+=src[c]*weight;
                }
                auto dst=pixels+4*(y*W+x);
                int alpha=((rgba[3]+32768)>>16)*light/255;
                for(int c=0;c<3;++c)
                    dst[c]=uint8_t((((rgba[c]+32768)>>16)*light+dst[c]*(256-alpha))>>8);
            }
        }
    }
    void eastArrows() {
        // The left roller of the first belt is obscured by the ledge.
        // In the 320-wide reference the runs have different spacing.
        eastBelt(342,519,294,154);
        eastBelt(701,903,594,172);
    }
    void summitDetails() {
        const auto &h=g.view.hero;
        const int phase=g.view.rainPhase;
        if(phase>=39)blit(pack.warningSign,2*(1538-cx),2*(908-cy));
        if(phase<50)return;
        for(int i=0;i<16;++i)
            blit(pack.fence,2*(2052+16*i-cx),2*(672-cy));
        const auto &door=pack.summitDoor;
        int blink=std::max(0,4-std::abs((t%163)/3-4));
        for(int i=0;i<2;++i) {
            int x=2*(2396+53*i-cx),y=2*(413-cy);
            int look=std::clamp((h.x-2422)/4,-15,15);
            blit(door[0],x+look-9,y-8);
            auto &lid=door[1+i*4+std::max(0,blink-1)];
            blit(lid,x-lid.w/2,y-24);
        }
        int opening=phase==63?38:phase==62?std::clamp(h.x-2376,0,38):0;
        int x=2*(2394-cx);
        blit(door[9],x,2*(421-cy)-opening,false,false,opening);
        blit(door[10],x,2*(449-cy)+opening,false,false,0,opening);
        // Keep the cue above the actor and clear it during combat or flight.
        Point p{};
        switch(phase) {
        case 50:p={2146,938};break;
        case 53:p={2108,718};break;
        case 56:p={2220,604};break;
        case 58:p={2320,532};break;
        case 60:p={2360,508};break;
        case 62:p={2424,486};break;
        default:return;
        }
        int u=2*(p.x-cx),v=2*(p.y-cy)-72+std::abs(t%36-18)/2;
        if(std::abs(p.x-h.x)<40)v=std::min(v,2*(g.heroY()-cy)-124);
        for(int i=-12;i<=12;++i)box(u+i,v-std::abs(i),2,5,gold);
    }
    void drawSwitches() {
        int p=g.view.cliffPhase;
        for(int i=0;i<(p>=29?7:5);++i) {
            auto pos=Game::pistons[i];
            int x=2*(pos.x-cx),y=2*(pos.y+g.floor.base-g.pistonHeight(i)-cy+g.trail.depth[i]);
            blit(pack.piston,x-54,y-20);
            if(i==Game::pistonAt(p) && !g.rideAge) {
                int left=165-g.view.sinkTicks;
                box(x-43,y+74,86,9,ink);
                box(x-41,y+76,82*left/165,5,left<55?0xff485b:cyan);
            }
        }
        blit(pack.warning,2*(452-cx),2*(1698-cy));
        for(int i=0;i<3;++i) {
            auto pos=Game::plates[i];
            int x=2*(pos.x-16-cx),y=2*(pos.y-462-cy);
            bool pressed=g.view.pressedMask&(1<<i);
            blit(pressed?pack.glow[i]:pack.raised,x,y);
            if(p==27 && !pressed) {
                int top=y-26+std::abs(t%40-20)/2;
                for(int j=-8;j<=8;++j)box(x+32+j,top-std::abs(j),2,4,gold);
            }
        }
        if(p>=28 && cx<332) {
            static constexpr Point ring[]={{148,1110},{212,1091},{276,1110},{300,1142},
                                            {276,1174},{212,1191},{148,1174},{124,1142}};
            for(int i=0;i<8 && (p>28 || g.trail.step>=5*i);++i) {
                auto &im=pack.numerals[i];
                blit(im,2*(ring[i].x-cx)-im.w/2,2*(ring[i].y-cy),false,t%24<8);
            }
        }
        if(p==27) {
            auto &s=g.trail;
            int x=2*(s.ghostX-cx),y=2*(s.ghostY-447-cy)-std::abs(t%48-24)/2;
            int frame=s.repelled?39+s.ghostTime%60:s.ghostTime%144>=116?191+s.ghostTime%24:s.ghostTime%23;
            actor(15,frame,x,y,g.view.hero.x>=s.ghostX?1:-1,false);
            if(!s.repelled && s.ghostTime%144>=116) {
                disk(x,y-110,11,ink);box(x-2,y-117,5,9,gold);box(x-2,y-106,5,4,gold);
            }
        }
    }
    void drawCave() {
        const auto &s=g.trail;
        const int phase=g.view.cliffPhase;
        int bx=2*(550-cx),by=2*(1083-cy);
        blit(pack.booth,bx-53,by-128);
        blit(pack.phoneSign,bx-62,by-154,false,phase==34 && t%48<6);
        if(phase==34) {
            disk(bx,by-174,13,ink);
            for(int i=-7;i<=7;++i)box(bx+i,by-174+std::abs(i)-5,2,4,cyan);
        }
        if(phase>=30 && phase<=32 && !g.rideAge) {
            int x=2*((phase==30?395:phase==31?461:527)-cx);
            int y=2*((phase<32?1185:1173)-cy)-55+std::abs(t%36-18)/2;
            disk(x,y,15,ink);
            for(int j=-8;j<=8;++j)box(x+4-std::abs(j),y+j,5,3,gold);
        }
        // Cluster the supplied rock fragments into a breakable wall, then
        // keep the same pieces in motion as they separate on the final hit.
        int u=2*(563-cx),v=2*(696-cy);
        if(g.view.rockHP || s.brokenTicks) {
            static constexpr Point offsets[]={{-18,-99},{16,-99},{35,-72},{-43,-64},
                {-21,-68},{6,-72},{40,-48},{52,-30},{-54,-39},{-30,-26},
                {0,-30},{26,-16},{-2,-54},{-26,-47},{39,-26},{1,-13}};
            int n=s.brokenTicks?32-s.brokenTicks:0;
            for(int i=0;i<16;++i) {
                auto &im=pack.boulder[i];
                int x=offsets[i].x,y=offsets[i].y;
                if(n) {
                    x+=(x<0?-1:1)*n*(2+i%4);
                    y+=n*(n-21-i%9)/4;
                    if(y>26)continue;
                } else if(s.rockFlash)x+=s.rockFlash%2?3:-3;
                blit(im,u+x-im.w/2,v+y-im.h/2,false,s.rockFlash>5);
            }
            if(phase==37) {
                box(u-42,v-145,84,12,ink);
                for(int j=0;j<g.view.rockHP;++j)box(u-39+j*20,v-142,18,6,gold);
                if(s.rockFlash)glint(u-68,v-38,2*s.rockFlash,white);
            }
        }
        if(phase==38 && !s.brokenTicks) {
            const auto &cell=pack.items.images.at(10+t/4%14);
            int x=2*(574-cx),y=2*(704-cy);
            shadow(x,y);
            blit(cell,x-cell.w/2,y-cell.h-6-std::abs(t%36-18)/2);
            glint(x+16,y-50,2+t%5,cyan);
        }
    }
    void drawEncounter() {
        int p=g.view.cliffPhase;
        if(p<58 || !g.view.hasEncounter)return;
        int lift=p==65?std::min(128,4*g.trail.step):0;
        blit(pack.summitGate,2*(760-cx)-64,2*(107-cy)-128-lift,false,false,lift);
        if(p<=60) {
            int x=2*(714-cx),y=2*(g.project(714,924)-cy);
            int frame=p==60?281+std::min(93,g.trail.step):
                      g.view.dialogue<3?461+t%99:t%98;
            if(frame<335)shadow(x,y);
            actor(16,frame,x,y,-1,false);
        }
        if(p==62 || p==64) {
            int x=2*((p==62?690:760)-cx);
            int y=std::max(22,2*((p==62?243:107)-cy)-24)+std::abs(t%36-18)/2;
            disk(x,y,15,ink);
            for(int i=-8;i<=8;++i)box(x+i,y-5+std::abs(i),2,4,gold);
        }
    }
    void drawSummitLine() {
        auto line=hd::Pack::summitLines[g.view.dialogue-1];
        auto &bank=pack.summitTalk;
        const auto &parts=bank.frames.at(std::min(line.y,line.x+g.conversationAge));
        auto bubble=parts.front();
        // Keep each original text layer at its relative offset. Anchor the
        // border inside the viewport even while the approach camera settles.
        int left=bubble.id==215?244:bubble.id==220?72:96;
        int top=bubble.id==215?177:12;
        for(auto &part:parts)
            blit(bank.images.at(part.id),left+2*(part.x-bubble.x),top+2*(part.y-bubble.y));
    }
    void drawHeights() {
        int phase=g.view.cliffPhase;
        auto spikes=[&](int x,int y) {
            int u=2*(x-cx),v=2*(y-cy);
            blit(pack.spikeSide,u-64,v-64,true);
            blit(pack.spikeFace,u-23,v-64,true);
        };
        drawEncounter();
        spikes(776,756);
        spikes(549,516);
        blit(pack.crate,2*(751-cx)-53,2*(517-cy)-64);
        const auto &s=g.trail;
        if(s.peelTime && (s.peelTime>48 || s.peelTime%12<8))
            blit(pack.peel,2*(s.peel.x-cx)-25,2*(g.project(s.peel.x,s.peel.y)-cy)-17);
        if(auto leap=Game::upperLeap(phase)) {
            if(g.rideAge)return;
            int x=2*(leap->goal.x-cx);
            int y=std::max(22,2*(g.project(leap->goal.x,leap->goal.y)-cy)-33+std::abs(t%42-21)/2);
            disk(x,y,15,ink);
            for(int i=-8;i<=8;++i)box(x+i,y+3-std::abs(i),2,4,gold);
        }
    }
    void machinePart(int id,int x,int y) {
        const auto &im=pack.machineParts.at(id-25);
        blit(im,x-im.w/2,y-im.h/2);
    }
    void drawMachine() {
        const auto &v=g.view;
        const auto &m=g.machine;
        int p=v.cliffPhase,a=m.age;
        const int pulse=t/3%3;
        if(p==78 || (p==79 && m.cue()==1))machinePart(45+pulse,2*(1641-cx),2*(89-cy));
        for(int i=0;i<3;++i) {
            int x=2*(m.socket[i].x-cx),y=2*(m.socket[i].y-cy);
            bool red=m.zap==i && m.cue()!=0;
            if(m.hp[i]) {
                machinePart((m.flash[i]?74:red?77:71)+pulse,x,y);
                if(p==79 && (m.hp[i]<24 || v.hero.x>=1570)) {
                    box(x-20,y+45,40,9,ink);
                    box(x-18,y+47,(m.hp[i]*3+1)/2,5,red?0xff3866:gold);
                }
                if(red && a>=60) {
                    int last=x;
                    for(int j=0;j<y+36;++j) {
                        int u=x-j/5+((j/13+t/3)%2?1:-1)*(j%13-6)*2;
                        box(std::min(last,u)-2,y-j,std::abs(u-last)+5,2,0x688cee);
                        box(std::min(last,u),y-j,std::abs(u-last)+2,1,white);
                        last=u;
                    }
                }
            }
            if(m.flash[i]) {
                int r=11-m.flash[i];
                for(int k=0;k<9;++k)glint(x-21+(k%3-1)*4*r,y+((k*7)%13-6)*r,3+r/2,k%2?gold:white);
            }
            if(m.ring[i]) {
                int n=42-m.ring[i];
                machinePart(80+(n/2)%16,x-n*4,y+n*(n-25)/3);
            }
        }
        if(p!=79)return;
        int rise=std::clamp(std::min(a,94-a)/2,0,8);
        if(!rise)return;
        for(int i=0;i<2;++i) {
            int x=2*(m.beamX(i,m.rear)-cx),y=2*(m.rear-cy);
            int u=2*(m.beamX(i,m.front)-cx),w=2*(m.front-cy);
            machinePart(24+rise,x,y+16-rise*2);
            machinePart(32+rise,u,w+26-rise*2);
            if(m.cue()==1) {
                // Project the exact firing path onto the floor before discharge.
                for(int j=8;j<80;j+=8) {
                    int q=(j+a/2)%80;
                    machinePart(50+pulse,x+(m.offset?2*q:0),y+2*q);
                }
                machinePart(45+pulse,x,y);
            }
            if(m.cue()==2) {
                for(int j=0;j<4;++j) {
                    int d=20+40*j;
                    machinePart((m.offset?59:68)+pulse,x+(m.offset?d:0),y+d);
                }
                machinePart((m.offset?53:62)+pulse,x,y);
                machinePart((m.offset?56:65)+pulse,u,w);
            }
        }
    }
    void machineOverlay() {
        if(g.view.cliffPhase==78) {
            auto &bank=pack.machineTalk;
            auto line=hd::Pack::machineLines[g.view.dialogue-1];
            auto &parts=bank.frames.at(std::min(line.y,line.x+g.conversationAge));
            int x=2*(g.view.hero.x-cx)+32;
            for(auto &part:parts)
                blit(bank.images.at(part.id),x+2*part.x,274+2*part.y);
        }
        if(g.view.cliffPhase!=80)return;
        // Stagger expanding plumes across the room, then dim the last frame.
        int age=g.trail.step;
        for(int i=0;i<W*H;++i) {
            auto d=pixels+4*i;
            int red=std::min(44,age);
            d[0]=uint8_t(std::min(255,d[0]+red));
            for(int k=1;k<3;++k)d[k]=uint8_t(d[k]*(96-red)/96);
        }
        for(int i=0;i<15;++i) {
            int n=age-16-i*10;
            if(n<0 || n>=54)continue;
            int x=555-(i*157)%500,y=88+(i*113)%245-n;
            int r=std::min(n*4,54-n)+3;
            for(int k=0;k<10;++k) {
                int u=x+((k*37+i*11)%17-8)*r/9,w=y+((k*53+i*13)%19-9)*r/10;
                int size=r*(6+k%4)/10;
                // Feather each rolling tongue of fire into the previous one.
                for(int dy=-size;dy<=size;++dy)for(int dx=-size;dx<=size;++dx) {
                    if(unsigned(u+dx)>=unsigned(W) || unsigned(w+dy)>=unsigned(H))continue;
                    int noise=((dx*79+dy*41+i*147+k*235+n*7)&63)-32;
                    int heat=220-210*(dx*dx+dy*dy)/(size*size)+noise;
                    if(heat<=0)continue;
                    int alpha=std::min(230,heat*3)*(54-n)/54;
                    heat=heat*(64-n)/52;
                    auto d=pixels+4*((w+dy)*W+u+dx);
                    int rgb[]={std::min(255,heat*3),heat*heat/255+8,heat*heat/640+9};
                    for(int c=0;c<3;++c)
                        d[c]=uint8_t((d[c]*(255-alpha)+std::min(255,rgb[c])*alpha)/255);
                }
            }
            for(int k=0;k<8;++k)glint(x+(k%3-1)*3*n,y+((k*13)%9-4)*n,3,gold);
        }
        if(age>158)for(int i=0;i<W*H;++i)for(int k=0;k<3;++k)
            pixels[4*i+k]=uint8_t(pixels[4*i+k]*(244-age)/86);
    }
    void drawTunnel() {
        box(0,0,W,H,0x0e0911);
        blit(pack.tunnelMap,-2*cx,-2*cy);
        auto &v=g.view;
        auto &h=v.hero;
        int p=v.cliffPhase;
        if(p>=77)drawMachine();
        bool blocked=p<75 && (p-66)%3==0;
        if(p<75 && (p-66)%3!=2) {
            int rock=Game::tunnelRock[(p-66)/3];
            int u=2*(rock-cx),w=2*(Control::tunnelY(rock)+8-cy);
            int frame=blocked?2*(4-v.rockHP)+(g.trail.rockFlash>3):8+std::min(44,g.trail.step);
            for(auto part:pack.tunnelRocks.frames.at(frame))
                blit(pack.tunnelRocks.images.at(part.id),u+2*part.x,w+2*part.y);
            if(blocked) {
                box(u-43,w-164,86,13,ink);
                for(int j=0;j<v.rockHP;++j)box(u-39+j*20,w-161,18,7,gold);
                if(g.trail.rockFlash)glint(u-61,w-57,2*g.trail.rockFlash,white);
            }
        }
        if(p==75 && !g.trail.cell) {
            auto &cell=pack.items.images.at(10+t/4%14);
            int u=2*(1212-cx),w=2*(210-cy);
            shadow(u,w);blit(cell,u-cell.w/2,w-cell.h-5-std::abs(t%36-18)/2);
        }
        if((blocked && !v.tunnelReach) || (p==75 && h.x<1320)) {
            int u=W-109+std::abs(t%32-16);
            blit(pack.goArrow,u,190);blit(pack.goText,u-21,196);
        }
        auto foe=[&](const Game::Hardware &e) {
            if(e.delay || (!e.hp && !e.flash))return;
            int x=2*(e.x-cx),y=2*(e.y-cy);
            shadow(x,y);
            actor(17,e.hp?e.frame:333-e.flash,x,y,e.face,e.hp && e.flash>3);
            if(e.attack && e.attack<=18) {
                disk(x,y-101,11,ink);box(x-2,y-108,5,9,gold);box(x-2,y-97,5,4,gold);
            }
            if(!e.hp && e.flash>=13)glint(x-e.face*(22-e.flash)*3,y-42,2+e.flash/2,gold);
        };
        for(auto &e:g.hardware)if(e.y<h.y)foe(e);
        int u=2*(h.x-cx),w=2*(h.y-cy);
        shadow(u,w);actor(h.heavy,g.heroFrame(),u,w-2*h.z,h.face,h.hurt && (t/3)%2);
        for(auto &e:g.hardware)if(e.y>=h.y)foe(e);
        if(p>=78)machineOverlay();
    }
    void drawCliff() {
        if(g.view.cliffPhase>=66){drawTunnel();return;}
        blit(pack.cliffSky,-cx/2,-std::max(0,cy-1600)/4);
        // Tint only the sky. The foreground already has the stage palette.
        for(int i=0;i<W*H;++i) {
            auto p=pixels+4*i;
            p[0]=uint8_t(p[0]*2/3+10);p[1]=uint8_t(p[1]*3/5+6);p[2]=uint8_t(p[2]*3/4+15);
        }
        if(g.view.hasHeights && cy<480)blit(pack.heightsMap,-2*cx,-2*cy);
        if(g.view.hasCave && cy<960)blit(pack.caveMap,2*(256-cx),2*(480-cy));
        if(g.view.hasSwitches && cy<1600)blit(pack.switchMap,-2*cx,2*(960-cy));
        blit(pack.cliffMap,-2*cx,2*(1600-cy));
        if(g.view.hasSwitches && g.view.cliffPhase>=13)drawSwitches();
        if(g.view.cliffPhase>=29)drawCave();
        if(g.view.cliffPhase>=42)drawHeights();
        const auto &h=g.view.hero;
        int phase=g.view.cliffPhase;
        auto &door=pack.cliffDoor;
        int blink=std::max(0,4-std::abs((t%168)/3-4));
        for(int i=0;i<2;++i) {
            int x=53+52*i;
            double a=std::atan2(double(g.heroY()-h.z-2060),double(h.x-x));
            if(blink<4)blit(door[0],2*(x-cx)-9+int(11*std::cos(a)),2*(2036-cy)-9+int(7*std::sin(a)));
            if(blink) {
                auto &lid=door[4*i+blink];
                blit(lid,2*(x-cx)-lid.w/2,2*(2024-cy));
            }
        }
        int open=phase==1?std::clamp((124-h.x)/2,0,26):0;
        blit(door[9],2*(51-cx),2*(2050-open-cy),false,false,2*open);
        blit(door[10],2*(51-cx),2*(2073+open-cy),false,false,0,2*open);
        // Show the next opponents before they can reach the player.
        auto waiting=[&](int bank,int frame,int x,int y) {
            int u=2*(x-cx),v=2*(g.project(x,y)-cy);
            if(u<-90 || u>W+90 || v<0 || v>H+150)return;
            shadow(u,v);actor(bank,frame,u,v,-1,false);
        };
        if(phase<=2)waiting(3,539+t%63,303,2362);
        if(phase<=5)waiting(6,314+t%26,536,2360);
        if(phase<=7 || phase==12)waiting(8,t%15,793,2242);
        auto foe=[&](const Game::Hardware &e) {
            if(e.delay || (!e.hp && !e.flash))return;
            int x=2*(e.x-cx),y=2*(g.project(e.x,e.y)-cy);
            if(!e.hp) {
                for(int i=-2;i<=2;++i)glint(x+i*(10-e.flash)*2,y-52+i*i*5,3,gold);
                return;
            }
            shadow(x,y);actor(g.cliffBank(e),e.frame,x,y,e.face,e.flash>3);
            if(e.guard.warning) {
                disk(x,y-104,11,ink);box(x-2,y-111,5,9,gold);box(x-2,y-100,5,4,gold);
            }
        };
        for(auto &e:g.hardware)if(e.y<h.y)foe(e);
        int x=2*(h.x-cx),y=2*(g.heroY()-cy);
        if((!g.rideAge || phase==12) && !((phase==13 || phase==19) && h.z))shadow(x,y);
        actor(h.heavy,g.heroFrame(),x,y-2*h.z,h.face,h.hurt && (t/3)%2);
        for(auto &e:g.hardware)if(e.y>=h.y)foe(e);
        if(phase>=58) {
            int u=2*(638-cx),v=2*(323-cy);
            blit(pack.spikeSide,u-64,v-64,true);
            blit(pack.spikeFace,u-23,v-64,true);
        }
        if(phase==59)drawSummitLine();
        if(!g.rideAge && (phase==1 || phase==4 || (phase==6 && g.view.defeated==2) || phase==9)) {
            int u=2*(std::max(h.x+42,phase==1?148:phase==4?313:phase==6?551:802)-cx);
            int v=2*((phase==9?1938:2131)-cy)-55+std::abs(t%32-16)/2;
            disk(u,v,17,ink);
            for(int i=-8;i<=8;++i)box(u+4-std::abs(i),v+i,5,3,gold);
        }
    }
    void drawRain() {
        blit(pack.rainSky,-2*g.camera.backX,-2*g.camera.backY);
        if(g.view.rainPhase<6)blit(pack.rainMap,-2*cx,2*(640-cy));
        else if(g.view.hasRainLower && g.view.rainPhase>=32)blit(pack.rainLowerMap,2*(832-cx),2*(384-cy));
        else if(g.view.hasRainKey && g.view.rainPhase>=16)blit(pack.rainKeyMap,2*(960-cx),2*(256-cy));
        else if(g.view.hasRainGate && g.view.rainPhase>=11)blit(pack.rainGate,2*(640-cx),2*(192-cy));
        else blit(pack.rainBelts,2*(256-cx),2*(320-cy));
        if(g.view.hasSummit && g.view.rainPhase>=50) {
            blit(pack.rainSummit,2*(1792-cx),2*(256-cy));
            blit(pack.rainEastMap,2*(1536-cx),2*(768-cy),false,false,416);
        } else if(g.view.hasRainEast && g.view.rainPhase>=39)
            blit(pack.rainEastMap,2*(1536-cx),2*(768-cy));
        if(g.view.hasSummit)summitDetails();
        if(g.view.hasRainBelts) {
            auto arrows=[&](int x,int y,int length,int count) {
                for(int i=0;i<count;++i) {
                    int u=(t+length*i/count)%length;
                    int frame=std::min(6,std::min(u,length-u)/2);
                    auto &a=pack.rainArrows[6-frame];
                    blit(a,2*(x+u-cx)-a.w/2,2*(y-cy)-u-a.h/2);
                }
            };
            arrows(445,846,113,3);arrows(479,702,363,5);
        }
        const auto &h=g.view.hero;
        int phase=g.view.rainPhase;
        bool nut=phase==4 || phase==11 || phase==14 || phase==47 || phase==51;
        if(g.view.hasRainEast && phase>=32) eastArrows();
        if(g.view.hasRainEast && phase>=39) {
            if(phase==39 || phase==41 || phase==43 || phase==49) {
                int spot=phase==39?1146:phase==41?1236:phase==43?1428:2104;
                int u=2*(spot-cx),v=2*((phase==39?960:phase==49?967:981)-cy)-70;
                if(std::abs(h.x-spot)<32)v=std::min(v,2*(g.heroY()-cy)-122);
                v+=std::abs(t%36-18)/2;
                for(int i=-12;i<=12;++i)box(u+i,v-std::abs(i),2,5,gold);
            }
        }
        if(g.view.hasRainKey && phase>=16) {
            if(phase>=18 && phase<32) {
                int frame=phase==25?387+g.rideAge:338+t%48;
                shadow(2*(1487-cx),2*(426-cy));
                actor(12,frame,2*(1487-cx),2*(426-cy),-1,false);
            }
            if(phase==16 || phase==21 || phase==23) {
                int u=2*((phase==16?1184:phase==21?1380:1438)-cx);
                int v=2*((phase==16?442:phase==21?556:433)-cy)-60+std::abs(t%36-18)/2;
                if(std::abs(u-2*(h.x-cx))<63)v=std::min(v,2*(g.heroY()-cy)-113);
                for(int i=-12;i<=12;++i)box(u+i,v-std::abs(i),2,5,gold);
            }
        }
        if(g.view.hasRainLower && phase>=27 && phase<=35 && (phase&1)) {
            static constexpr Point markers[]={{1430,433},{1380,462},{1240,558},{1184,617},{1120,696}};
            Point p=markers[(phase-27)/2];
            int u=2*(p.x-cx),v=2*(p.y-cy)-54+std::abs(t%36-18)/2;
            if(std::abs(h.x-p.x)<32)v=std::min(v,2*(g.heroY()-cy)-108);
            for(int i=-12;i<=12;++i)box(u+i,v-std::abs(i),2,5,gold);
        }
        if(phase==36 || phase==37) {
            // E3CHARDX actors in the lower encounter. Stagger their
            // reactions, then leave the pickup and its approach clear.
            int age=phase==36?0:g.rideAge;
            auto guest=[&](int x,int y,int frame,int delay) {
                int leave=std::max(0,age-76-delay);
                if(leave>22)return;
                int u=2*(x-cx),v=2*(y-407+300-cy);
                if(!leave)shadow(u,v);
                actor(13,frame,u,v-leave*leave/2,1,leave>10);
            };
            guest(1076,1055,age<4?971:874+(age-4)%63,0);
            guest(1114,1078,age<24?1272:1000+(age-24)%27,5);
            guest(1086,1100,age<12?847:740+(age-12)%38,9);
        }
        if(phase==15) {
            int u=2*(1120-cx),v=2*(392-cy)+std::abs(t%36-18)/2;
            for(int i=-14;i<=14;++i)box(u+i,v+std::abs(i),2,5,gold);
        }
        auto drawFoe=[&](const Game::Hardware &e) {
            if(e.delay || (!e.hp && !e.flash))return;
            int x=2*(e.x-cx),y=2*(g.project(e.x,e.y)-cy);
            if(!e.hp) {
                for(int i=0;i<6;++i)glint(x+(i%2?1:-1)*(10-e.flash)*(2+i/2),
                                         y-32+(i/2-1)*(10-e.flash)*3,3,gold);
                return;
            }
            bool rising=phase==11 && e.age<32;
            if(rising)y=2*(530-48*e.age/32-e.age*(32-e.age)/8-cy);
            else shadow(x,y);
            actor(phase==8?3:phase==55?7:phase==45?14:nut?11:10,e.frame,x,y,e.face,e.flash>3);
            const bool warning=phase==45 ? e.attack>=22 && e.attack<=43 :
                               e.attack && e.attack<=(nut?35:27);
            if(e.guard.warning || warning) {
                disk(x,y-82,11,ink);box(x-2,y-89,5,9,gold);box(x-2,y-78,5,4,gold);
            }
        };
        std::array<const Game::Hardware*,5> order{};
        for(size_t i=0;i<order.size();++i)order[i]=&g.hardware[i];
        std::sort(order.begin(),order.end(),[](auto a,auto b){return a->y<b->y;});
        for(auto e:order)if(e->y<h.y)drawFoe(*e);
        int x=2*(h.x-cx),y=2*(g.heroY()-cy);
        shadow(x,y);actor(h.heavy,g.heroFrame(),x,y-2*h.z,h.face,h.hurt && (t/3)%2);
        for(auto e:order)if(e->y>=h.y)drawFoe(*e);
        if(g.view.hasRainLower && g.view.rainKey) {
            for(int u:{598,540}) {
                const bool filled=u==598 || g.view.rainSecondKey;
                disk(u,40,28,ink);disk(u,40,26,filled?gold:0x777990);
                disk(u,40,24,filled?0x9499b2:0x242738);
                if(!filled)disk(u,40,4,0x777990);
            }
        }
        // Keep the small key visible even when a glove overlaps it.
        if(g.view.hasRainKey && phase>=25) {
            if((phase==25 && g.rideAge>=44) || phase==26 || g.view.rainKey) {
                int u=g.view.rainKey?598:2*(1467-cx),v=g.view.rainKey?63:2*(433-cy);
                for(auto &p:pack.items.frames.at(1452+t/4%12))
                    blit(pack.items.images.at(p.id),u+2*p.x,v+2*p.y);
                glint(u+13,v-42,2+t/6%4,gold);
            }
            if(phase==26 && !g.view.picking) {
                int u=2*(1467-cx),v=2*(433-cy)-112+std::abs(t%36-18)/2;
                for(int i=-12;i<=12;++i)box(u+i,v-std::abs(i),2,5,gold);
            }
        }
        if(g.view.hasRainLower && phase>=38) {
            int u=g.view.rainSecondKey?540:2*(1091-cx);
            int v=g.view.rainSecondKey?65:2*(960-cy);
            for(auto &p:pack.items.frames.at(1465+t/4%16))
                blit(pack.items.images.at(p.id),u+2*p.x,v+2*p.y);
            glint(u+11,v-44,3+t/6%4,gold);
            if(!g.view.picking && !g.view.rainSecondKey) {
                int top=v-108+std::abs(t%36-18)/2;
                for(int i=-12;i<=12;++i)box(u+i,top-std::abs(i),2,5,gold);
            }
        }
        if(g.view.rainPhase==5 || g.view.rainPhase==6 || g.view.rainPhase==9) {
            bool upper=g.view.rainPhase==9;
            int u=2*((upper?480:463)-cx),v=2*((upper?704:837)-cy)-50+std::abs(t%36-18)/2;
            if(std::abs(u-x)<63)v=std::min(v,y-113);
            for(int i=-12;i<=12;++i)box(u+i,v-std::abs(i),2,5,gold);
        }
        // Draw light rain in screen space, independently of the combat clock.
        for(int i=0;i<95;++i) {
            int u=(i*233+3*t+cx)%672-16,v=(i*107+(12+i%4)*t)%430-18;
            for(int j=0;j<7+i%6;++j) {
                int px=u+j/4,py=v+j;
                if(unsigned(px)>=unsigned(W) || unsigned(py)>=unsigned(H))continue;
                auto p=pixels+4*(py*W+px);
                for(int c=0;c<3;++c)p[c]=uint8_t((p[c]*3+172+36*c)/4);
            }
        }
    }
    void drawBoss() {
        const auto &b=g.boss;
        const auto &h=g.view.hero;
        const int shake=b.shaking?((b.shaking%4<2)?3:-3):0;
        blit(pack.bossSky,-2*(16+cx/4),-2*std::max(36,cy-110));
        blit(pack.bossMap,-cx*2,-cy*2+shake);
        for(Point p:{Point{1,231},Point{-7,261},Point{353,245},Point{417,231}}) {
            int x=(p.x-cx)*2;
            for(int i=0;i<3;++i) {
                auto &piece=pack.cans[(p.y==231?0:3)+i];
                blit(piece,x,(p.y-cy)*2+shake);x+=piece.w;
            }
        }
        int x=2*(b.x-cx),y=2*(b.y-cy)+shake;
        int hx=2*(h.x-cx),hy=2*(g.heroY()-cy)+shake;
        shadow(hx,hy);shadow(x,y);
        if(g.view.bossPhase==4 && b.age<=54) {
            int tx=2*(b.targetX-cx),ty=2*(b.targetY-cy);
            int r=40+std::max(0,54-b.age)*2;
            for(int i=0;i<36;++i) {
                double a=i*6.283185307/36;
                disk(tx+int(r*std::cos(a)),ty+int(r*0.32*std::sin(a)),2,b.age>40?peach:gold);
            }
        }
        auto hero=[&](){actor(h.heavy,g.heroFrame(),hx,hy-2*h.z,h.face,h.hurt && (t/3)%2);};
        if(h.y<b.y)hero();
        if(g.view.bossPhase!=7 || b.age<55 || (b.age<88 && b.age%6<3))
            actor(9,b.frame,x,y-2*b.z,b.face,b.flash>=6);
        if(h.y>=b.y)hero();
        if(g.view.bossPhase==3 && b.age<28) {
            disk(x,y-177,12,ink);box(x-2,y-184,5,9,gold);box(x-2,y-173,5,4,gold);
        }
        if(b.flash || b.shaking || (g.view.bossPhase==7 && b.age<84)) {
            for(int i=0;i<8;++i) {
                int a=(t+7*i)%22;
                glint(x+(i%2?-1:1)*(10+a*3),y-20-(i*37+a*3)%104,2+a%5,i%2?gold:white);
            }
        }
    }
    void drawGate(bool terminal=false) {
        bool west=g.view.north>=3 && !g.layout.third;
        const int x=2*((terminal?726:west?62:g.layout.gate.x)-cx);
        const int y=2*((terminal?193:west?357:g.layout.third?1284:g.layout.second?1038:692)-cy);
        if(x>W+60 || x< -180 || y>H+48 || y< -160)return;
        const auto &part=g.layout.third?pack.entryGate:pack.gate;
        int blink=t%160<12?t%160/2:0;
        if(blink>3)blink=6-blink;
        if(!g.layout.second && g.view.remaining)blink=2;
        const int offset[]={-20,-19,-17,-17};
        blit(part[0],x-10,y);
        blit(part[0],x+100,y);
        blit(part[1+blink],x+2*offset[blink],y-24);
        blit(part[5+blink],x+2*(35+(blink==3)),y-24);
        int up=2*std::min(16,g.door),down=2*g.door;
        blit(part[9],x-6,y+24-up,false,false,up);
        blit(part[10],x-6,y+72+down,false,false,0,down);
    }
    void entrance() {
        auto item=[&](int frame,int y) {
            for(const auto &p:pack.items.frames.at(frame))
                blit(pack.items.images.at(p.id),2*(300+p.x-cx),2*(y+p.y-cy));
        };
        if(g.view.north==2) {
            for(auto p:pack.items.frames.at(578+t/4%12))
                blit(pack.items.images.at(p.id),2*(836+p.x-cx),2*(318+p.y-cy));
        }
        if(g.keyAge<83)item(473+std::max(0,g.keyAge-1),1166);
        if(g.view.keyPhase==2)item(565+(g.keyAge==83?t/4%12:0),1160);
        if(g.view.north>=4) {
            if(pack.westPanel.w)blit(pack.westPanel,2*(158-cx),2*(470-cy));
            const int z=g.view.liftHeight;
            blit(pack.lift,2*(144-cx),2*(1038-z-cy),false,false,0,2*(573-z));
        } else if(g.view.keyPhase==4) {
            int height=g.view.liftHeight;
            blit(pack.panel,2*(462-cx),2*(1000-cy));
            blit(pack.lift,2*(448-cx),2*(1383-height-cy),false,false,0,2*(383-height));
        }
    }
    void draw() {
        std::memset(pixels,255,W*H*4);
        if(g.layout.cliff) {drawCliff();return;}
        if(g.layout.rain) {drawRain();return;}
        if(g.view.bossPhase) {drawBoss();return;}
        blit(g.layout.third?pack.entrySky:pack.sky,-2*g.camera.backX,-2*g.camera.backY);
        bool climbing=g.view.crossing==12 || g.view.crossing==13;
        bool upper=g.view.hasUpperRoute && (climbing || g.view.crossing>=30);
        if(climbing && !upper)blit(pack.candyMap,0,2*(300-cy));
        else if(g.layout.third)blit(pack.entry,-2*cx,2*(1024-cy));
        else blit(pack.map,-2*cx,-2*cy);
        bool cover=g.view.passage && g.view.hero.y<g.view.gateY;
        if(upper && cy<672)blit(pack.upperStrip,2*(704-cx),2*(288-cy));
        if((upper || g.view.crossing>=20) && cy<1024)
            blit(pack.westStrip,2*(384-cx),2*(672-cy));
        if(g.view.crossing>=67) {
            blit(pack.diskTop,2*(704-cx),-2*cy);
            if(g.view.crossing>=69) {
                blit(pack.diskPanel,2*(1023-cx),2*(539-cy));
                int height=g.view.crossing>=90?770:g.view.liftHeight;
                blit(pack.diskLift,2*(1008-cx),2*(1321-height-cy),false,false,0,2*(770-height));
            }
        }
        if(g.view.hasTerminal && g.view.crossing>=76) {
            blit(pack.terminalMap,-2*cx,-2*cy);
            if(!cover)drawGate(true);
            for(const auto &s:terminalBlades) {
                for(auto &p:pack.blades.frames.at(s.frame(g.bladeClock))) {
                    auto &im=pack.blades.images.at(p.id);
                    blit(im,2*(s.x-p.x-cx)-im.w,2*(s.drawY+p.y-cy),true);
                }
            }
            if(g.view.centerDisk) {
                glint(2*(40-cx),2*(317-cy),5,gold);
                for(auto &p:pack.items.frames.at(1370+t/4%6))
                    blit(pack.items.images.at(p.id),103+2*p.x,55+2*p.y);
            } else if(g.view.crossing>=90) {
                blit(pack.terminalPanel,2*(27-cx),2*(329-cy));
                int height=g.view.liftHeight;
                blit(pack.diskLift,2*(616-cx),2*(1201-height-cy),false,false,0,2*(918-height));
            }
        }
        if(g.view.crossing>=42)blit(pack.eastStrip,2*(1408-cx),2*(448-cy));
        if(g.view.hasRamp && g.view.crossing>=42) {
            blit(pack.ramp,2*(1472-cx),-2*cy);
            belt(598,-580);
        }
        if(pack.linked() && !cover && g.view.passage!=5)drawGate();
        if(g.layout.second && !g.layout.third)entrance();
        if(!climbing && g.layout.third && pack.island && cx>620 && cx<1120)belt();
        if(g.layout.third && g.view.hasSaws) {
            auto sprite=[&](const hd::Bank &bank,int frame,int x,int y) {
                for(auto &p:bank.frames.at(frame))
                    blit(bank.images.at(p.id),2*(x+p.x-cx),2*(y+p.y-cy));
            };
            if(g.view.pickupTarget==1 || g.view.pickupTarget==2) {
                auto p=g.view.pickupTarget==1?Game::energySpot:Game::mineSpot;
                int x=2*(p.x-cx),y=2*(p.y-32-cy);
                oval(x,y,23,7,gold);oval(x,y,20,5,ink);
                glint(x,y-43-(t/6)%3,5,gold);
            }
            if(g.view.crossing>=20) {
                blit(pack.westPost,2*(823-cx),2*(913-cy));
                int age=g.view.bridgeAge;
                if(age<44) {
                    int frame=age<34?2654+(age/4)%2:2655+(age-34)/2;
                    sprite(pack.blades,frame,1092,849);
                }
                if(g.view.westEnergy) {
                    sprite(pack.items,14+t%14,689,1097);
                    glint(2*(689-cx),2*(1074-cy),4,gold);
                }
                if(g.view.crossing>=23 && g.view.crossing<=27 && !g.control.airborne()) {
                    auto dest=Game::westSteps[g.view.crossing-21];
                    int y=dest.y+300-g.terrain(g.layout.width).support(dest.x,dest.y);
                    int sx=2*(dest.x-cx),sy=2*(y-cy);
                    oval(sx,sy,20,6,gold);oval(sx,sy,16,4,ink);
                    glint(sx,sy-22-t/6%4,6,gold);
                }
            }
            for(auto &b:blades)sprite(pack.blades,b.frame(g.bladeClock),b.x,b.drawY);
            if(g.view.drops&1)sprite(pack.items,29+t%14,670,1311);
            if(g.view.drops&2)sprite(pack.items,193+t%30,700,1328);
            if(g.view.planted)sprite(pack.items,83,g.mine.x,g.mine.y-107);
            if(g.blast) {
                int r=4*(17-g.blast);
                for(int j=0;j<12;++j)disk(2*(g.mine.x-cx)+int(r*std::cos(j*.524)),
                    2*(g.mine.y-107-cy)+int(r*.6*std::sin(j*.524)),2+g.blast/2,j%2?gold:white);
            }
        }
        if(pack.extended() && g.view.eastOpen) {
            const Point stairs[]={{2767,1049},{2768,1077},{2788,1048},{2788,1077},{2809,1048},{2809,1077}};
            for(int i:{0,2,4,1,3,5})
                blit(pack.stairs[i],2*(stairs[i].x-cx),2*(stairs[i].y-cy));
        }
        const auto &h=g.view.hero;
        int hx=2*(h.x-cx),hy=2*(g.heroY()-cy),lift=hy-2*h.z;
        // Up to sixteen enemies plus the player. Sort using floor depth, not jump height.
        std::array<const Unit*,17> order{};
        int count=1;
        Point goal{g.layout.gate.x+26,g.layout.gate.y+11};
        bool found=false;
        for(auto &e:g.units) {
            if(foe(e.type) && e.hp && !found) {goal={e.x,e.y};found=true;}
            if(e.x<cx-80 || e.x>cx+SW+80)continue;
            int x=2*(e.x-cx),y=2*(g.project(e.x,e.y)-cy);
            if(foe(e.type) && e.hp && count<int(order.size())) {
                shadow(x,y+6);
                if(e.diod.fall) {
                    oval(x,y,24,5,gold);oval(x,y,20,3,ink);
                }
                order[count++]=&e;
            }
            if(e.flash) {
                int r=std::min(20,e.flash*2);
                for(int i=0;i<8;++i) {
                    int d=6+2*(e.hp?10-e.flash:21-e.flash);
                    glint(x+int(d*std::cos(i*.785)),y-35+int(d*std::sin(i*.785)),r/3,i%2?gold:white);
                }
            }
        }
        // Draw each rolling capacitor on its own side of the player's lane.
        auto rolling=[&](bool front) {
            if(g.view.crossing!=50)return;
            for(auto &r:g.rollers) {
                if((r.y>h.y)!=front)continue;
                if(r.age<25) {
                    glint(2*(r.start-cx),2*(g.project(r.start,r.y)-cy-16),5+r.age%8,gold);
                } else if(r.live) {
                    int x=2*(r.x-cx),y=2*(g.project(r.x,r.y)-cy);
                    blit(pack.rollers[14+r.age%2],x-40,y-32);
                    blit(pack.rollers[(r.age-25)%14],x-50,y-50);
                }
            }
        };
        rolling(false);
        if(!g.view.passage && g.level(h.x,h.y,96))shadow(hx,2*(g.project(h.x,h.y)-cy)+8);
        if(!found && !g.layout.second && !g.view.passage) {
            int x=2*(goal.x-cx),y=2*(g.project(goal.x,goal.y)-cy);
            oval(x,y,40,7,ink);oval(x,y,37,5,cyan);oval(x,y,29,3,ink);
        }
        std::stable_sort(order.begin(),order.begin()+count,[&](auto a,auto b){
            return (a?a->y:h.y)<(b?b->y:h.y);
        });
        for(int i=0;i<count;++i) {
            if(!order[i]) {
                actor(h.heavy,g.heroFrame(),hx,lift,h.face,h.hurt && (t/3)%2);
                continue;
            }
            auto &e=*order[i];
            int x=2*(e.x-cx),y=2*(g.project(e.x,e.y)-cy);
            const bool disc=e.type==Kind::Disc;
            int frame=disc?(std::abs(h.x-e.x)<178?t%38:550+t%31):t%39;
            if(e.type==Kind::Diod) {frame=e.diod.frame;y-=2*e.diod.fall;}
            else if(disc && pack.extended())frame=e.disc.frame;
            else if(g.guardArt(e.type))frame=e.guard.frame;
            else if(e.warning)frame=disc?250+(28-e.warning):186+(28-e.warning);
            else if(e.stun)frame=disc?504+std::min(14,17-e.stun):398+17-e.stun;
            actor(e.type==Kind::Diod?5:disc?2:g.guardBank(e),frame,x,y,e.face,e.flash>6);
            if(e.hp<e.started || e.warning) {
                box(x-19,y-103,38,6,ink);
                box(x-17,y-101,34*e.hp/e.started,2,peach);
            }
            if(e.warning) {
                disk(x,y-118,12,ink);
                box(x-2,y-126,5,10,gold);box(x-2,y-114,5,4,gold);
            }
        }
        rolling(true);
        if(g.view.passage) {
            if(cover)drawGate(g.view.passage==5);
            int fade=(g.view.passage==2 || g.view.passage==4)?std::max(0,14-g.passAge):std::max(0,g.passAge-88);
            if(fade)for(int i=0;i<W*H*4;i+=4)
                for(int k=0;k<3;k++)pixels[i+k]=uint8_t(pixels[i+k]*(14-fade)/14);
            return;
        }
        if(g.layout.third && pack.island && cx>1200 && g.view.crossing<20)islandEvent();
        if(g.view.routeJump && g.view.crossing!=12 && g.view.crossing!=13) {
            auto goal=g.routeLanding();
            int x=2*(goal.at.x-cx),y=2*(goal.at.y+300-goal.height-cy);
            if(y>H-8)y=H-10;
            oval(x,y,20,6,gold);oval(x,y,16,4,ink);
            glint(x,y-22-t/6%4,6,gold);
        }
        if(g.view.crossing>=67 && g.view.crossing<76 && !g.view.centerDisk) {
            int x=2*(1124-cx)+(g.view.crossing==75?52:0),y=2*(329-cy);
            for(auto &p:pack.items.frames.at(1370+t/4%6))
                blit(pack.items.images.at(p.id),x+2*p.x,y+2*p.y);
            glint(x,y-54-t/6%4,6,gold);
        }
        if(g.view.hasDiskLift && g.view.eastDisk) {
            for(auto &p:pack.items.frames.at(1355+t/4%12))
                blit(pack.items.images.at(p.id),103+2*p.x,55+2*p.y);
        }
        if(g.view.crossing>=50 && g.view.crossing<=62 && !g.view.eastDisk) {
            int x=2*(1965-cx)+(g.view.crossing==62?56:0),y=2*(26-cy);
            for(auto &p:pack.items.frames.at(1355+t/4%12))
                blit(pack.items.images.at(p.id),x+2*p.x,y+2*p.y);
            glint(x,y-54-t/6%4,6,gold);
        }
        if(g.view.crossing==48) {
            int x=2*(1592-cx),y=2*(1064+300-678-cy);
            oval(x,y,23,7,gold);oval(x,y,19,4,ink);
            glint(x,y-22-t/6%4,6,gold);
        }
        if(g.view.specialKey && g.view.hasEastRoute) {
            for(auto &p:pack.items.frames.at(1547))
                blit(pack.items.images.at(p.id),40+2*p.x,55+2*p.y);
        }
        if((g.view.crossing==12 || upper) && !g.view.candy && !g.view.specialKey) {
            // Shift the visible pickup to the hand when the hero covers it.
            int x=2*(947-cx)+(g.control.ground==837?49*h.face:0);
            int y=2*(473-cy)-(g.control.ground==837?25:0);
            for(auto &p:pack.items.frames.at(1377+t/3%28))
                blit(pack.items.images.at(p.id),x+2*p.x,y+2*p.y);
            glint(x,y-54-t/6%4,5,gold);
        }
        if(g.view.candy || (g.view.crossing==16 && g.view.dialogue<=3)) {
            int x=g.view.candy?38:2*(g.view.hero.x-cx)+66;
            int y=g.view.candy?55:2*(g.heroY()-cy)-55;
            for(auto &p:pack.items.frames.at(1377+t/3%28))
                blit(pack.items.images.at(p.id),x+2*p.x,y+2*p.y);
        }
        if((g.view.crossing>=9 && g.view.crossing!=14 && !found) || g.view.tradeAction || g.view.pickupTarget || g.view.picking)return;
        if((g.view.north==1 || g.view.crossing==4) && !found)return;
        if(g.layout.second && !found) {
            if(g.spawnDelay)goal={246,1138};
            else if(g.view.keyPhase==0)goal={400,1130};
            else if(g.view.keyPhase<=2)goal={300,1160};
            else if(g.view.keyPhase==3)goal={475,1088};
            else goal={475,1064};
        }
        const auto guide=g.upperGuide();
        if(guide.hint!=EP_GUIDE_FIGHT)goal=guide.at;
        int dx=goal.x-h.x,dy=goal.y-h.y;
        if((guide.hint!=EP_GUIDE_FIGHT || std::abs(dx)>68 || std::abs(dy)>20 ||
            (!found && !g.layout.second)) && !g.view.complete) {
            if(!g.layout.second && h.x<2580 && dx>160)dy=1130-h.y;
            if(g.layout.second && g.view.keyPhase==3 && std::abs(dx)>14)dy=0;
            if(h.x>=2664 && h.y>=1088){
                dx=pack.extended() && (!g.view.eastOpen || h.y>=1104)?2798-h.x:0;
                dy=std::abs(dx)>22?0:-100;
            }
            double a=std::atan2(dy,dx);
            int mx=std::clamp(hx+int(99*std::cos(a)),22,W-22);
            int my=std::clamp(lift-38+int(79*std::sin(a)),48,H-18);
            disk(mx,my,15,ink);
            for(int j=-8;j<=8;++j) {
                int d=4-std::abs(j);
                box(mx+int(d*std::cos(a)-j*std::sin(a))-2,
                    my+int(d*std::sin(a)+j*std::cos(a))-2,5,5,gold);
            }
        }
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
int ep_stage_check_pak(const char *path) {
    if(!path || !*path)return 0;
    try {
        ep::hd::Source src(path,nullptr);
        if(!src.pak)return 0;
        src.pak->verify();
        return 1;
    } catch(...) {return 0;}
}
int ep_stage_has_hd(const char *root) {
    if(!root || !*root)return 0;
    try { ep::hd::Source probe(root,nullptr); return 1; }
    catch(...) { return 0; }
}
int ep_stage_attach_hd(void *handle,const char *root,EPStagePNG decode,char *error,int capacity) {
    using namespace ep;
    auto fail=[&](const char *s){if(error && capacity>0)std::snprintf(error,size_t(capacity),"%s",s);};
    try {
        require(handle && root && *root && decode,hd::missing);
        Game &g=*static_cast<Game*>(handle);
        auto pack=std::make_unique<hd::Pack>();
        Floor floor;
        pack->load({fs::path(root),decode},floor);
        const auto &first=g.layout.second?g.pack->otherLayout:g.layout;
        require(floor.heightAt(first.min.x,first.min.y,first)==300,hd::formatError);
        if(pack->linked()) {
            // initViewPlayerStage1, createObjects1 and the first delayed Disc1.
            if(pack->entry.w) {
                // initViewPlayerStage2 and createObjects2. Limit the camera
                // to the portion of MAP002 provided in this edition.
                auto &map=pack->entryLayout;
                map.second=map.third=true;
                map.slopes=g.layout.slopes;map.patterns=g.layout.patterns;
                map.min={122,1339};map.max={130,1339};
                map.view={0,1224};map.gate={102,1344};
                map.width=pack->ramp.w?2368:pack->entry.w/2;map.height=1424;
                auto &f=pack->entryFloor;
                require(f.heightAt(122,1339,map)==300 && f.heightAt(334,1376,map)==343,
                        hd::formatError);
            }
            auto &next=pack->otherLayout;
            next.second=true;
            next.slopes=g.layout.slopes;
            next.min={50,1099};next.max={58,1099};
            next.view={0,1000};next.gate={30,1104};
            next.placed.push_back({Kind::Disc,{246,1138}});
            const auto &f=pack->otherFloor;
            for(auto p:{Point{73,1122},Point{48,1129},Point{246,1138},Point{300,1160}})
                require(f.heightAt(p.x,p.y,next)==300,hd::formatError);
            require((f.data[18+7*(136*400+59)]>>2)==2,hd::formatError);
            require(f.heightAt(475,1064,next)==404 && f.heightAt(315,1006,next)==404 &&
                    f.heightAt(238,995,next)==404 && f.heightAt(375,843,next)==465,hd::formatError);
        }
        if(pack->bossMap.w) {
            auto &room=pack->bossLayout;
            room.second=room.bossRoom=true;room.width=480;room.height=400;
            room.min={94,284};room.max={80,304};room.view={0,118};
            room.slopes=g.layout.slopes;
            for(Point p:{room.min,room.max,Point{340,306}})
                require(pack->bossFloor.heightAt(p.x,p.y,room)==300,hd::formatError);
        }
        if(pack->rainMap.w) {
            auto &map=pack->rainLayout;
            map.second=map.rain=true;map.width=pack->rainSummit.w?2560:pack->rainEastMap.w?2304:pack->rainKeyMap.w?1728:pack->rainGate.w?1408:pack->rainBelts.w?1024:640;map.height=1200;
            map.min={90,1067};map.max={98,1067};map.view={0,710};
            map.slopes=first.slopes;map.patterns=first.patterns;
            if(pack->rainKeyMap.w) {
                auto &f=pack->rainFloor;
                require(f.heightAt(1240,932,map)==676 && f.heightAt(1380,878,map)==716 &&
                        f.heightAt(1438,865,map)==732 && f.heightAt(1467,865,map)==732,hd::formatError);
            }
            if(pack->rainSummit.w) {
                const auto &f=pack->rainFloor;
                require(!pack->cast[7].frames.empty() && f.heightAt(2000,938,map)==508 &&
                        f.heightAt(2110,934,map)==516 && f.heightAt(2170,876,map)==572 &&
                        f.heightAt(2272,876,map)==612 && f.heightAt(2320,876,map)==644 &&
                        f.heightAt(2360,876,map)==668 && f.heightAt(2424,876,map)==684,hd::formatError);
            }
            if(pack->rainEastMap.w) {
                auto &f=pack->rainFloor;
                require(f.heightAt(1172,1088,map)==407 && f.heightAt(1340,1088,map)==407 &&
                        f.heightAt(1570,1090,map)==412 && f.heightAt(1752,1114,map)==412 &&
                        f.heightAt(2110,1088,map)==428,hd::formatError);
            }
            if(pack->rainLowerMap.w) {
                auto &f=pack->rainFloor;
                require(f.heightAt(1332,935,map)==676 && f.heightAt(1184,965,map)==648 &&
                        f.heightAt(1198,1012,map)==620 && f.heightAt(1156,1067,map)==407 &&
                        f.heightAt(1091,1067,map)==407,hd::formatError);
            }
            if(pack->rainGate.w) {
                for(Point p:{Point{1052,890},Point{1163,917},Point{1120,904}})
                    require(pack->rainFloor.heightAt(p.x,p.y,map)==780,hd::formatError);
            }
            if(pack->rainBelts.w) {
                require(pack->stageEnemies && pack->rainFloor.heightAt(564,1048,map)==556 &&
                        pack->rainFloor.heightAt(850,920,map)==740,hd::formatError);
            }
            for(auto p:{map.min,map.max})
                require(pack->rainFloor.heightAt(p.x,p.y,map)==516,hd::formatError);
            for(Point p:{Point{250,1100},Point{397,970},Point{428,1096},Point{428,1056}})
                require(pack->rainFloor.heightAt(p.x,p.y,map)==500,hd::formatError);
        }
        if(pack->cliffMap.w) {
            auto &m=pack->cliffLayout;
            m.second=m.cliff=true;m.width=1152;m.height=2400;
            m.patterns=first.patterns;m.slopes=first.slopes;
            const auto &f=pack->cliffFloor;
            require(f.heightAt(80,2356,m)==532 && f.heightAt(268,2363,m)==532 &&
                    f.heightAt(444,2363,m)==532 && f.heightAt(620,2320,m)==564 &&
                    f.heightAt(739,2240,m)==596 && f.heightAt(905,2308,m)==300,hd::formatError);
        }
        if(pack->tunnelMap.w) {
            auto &m=pack->tunnelLayout;
            m.second=m.cliff=true;m.width=1744;m.height=304;m.slopes=first.slopes;
            for(int x=16;x<=1408;++x)if(x<1248 || x>=1256)
                require(pack->tunnelFloor.heightAt(x,Control::tunnelY(x),m)==300,hd::formatError);
        }
        if(pack->switchMap.w) {
            auto &m=pack->cliffLayout;
            auto &f=pack->cliffFloor;
            for(auto pt:Game::plates)require(f.heightAt(pt.x,pt.y,m)==747,hd::formatError);
            for(auto pt:Game::pistons)if(pt.y!=1632)
                require(f.heightAt(pt.x,pt.y,m)==(pt.y==2056?605:668),hd::formatError);
            if(pack->heightsMap.w)for(auto &jump:Game::upperLeaps)
                require(f.heightAt(jump.goal.x,jump.goal.y,m)==jump.height,hd::formatError);
            if(pack->caveMap.w)require(f.heightAt(325,1632,m)==747 && f.heightAt(527,1620,m)==747 &&
                f.heightAt(524,1562,m)==764 && f.heightAt(508,1497,m)==778 &&
                f.heightAt(506,1218,m)==810 && f.heightAt(564,1300,m)==785,hd::formatError);
        }
        if(g.layout.cliff)g.swapCliff();
        if(g.layout.rain)g.swapRain();
        if(g.view.bossPhase) {g.swapBoss();g.view.bossPhase=0;}
        if(g.layout.third)g.swapEntry();
        if(g.layout.second)g.swapMap();
        g.floor=std::move(floor);
        g.pack=std::move(pack);
        g.layout.width=3200;g.layout.height=1200;
        g.reset();
        return 1;
    } catch(const std::runtime_error &e) {fail(e.what());}
    catch(...) {fail("HD 팩 읽기에 실패했습니다. 폴더 권한을 확인하세요.");}
    return 0;
}
void ep_stage_reset(void *handle) {if(handle)static_cast<ep::Game*>(handle)->reset();}
void ep_stage_start_next(void *handle) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(!g.view.hasNext)return;
    g.reset();
    g.arrive();
    g.sync();
}
void ep_stage_start_map3(void *handle,int heavy) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(g.view.hasMap3) {
        g.startTerminal(heavy!=0,true);g.arriveRain();g.sync();
    }
}
void ep_stage_start_machine(void *handle,int heavy,int skipDialogue) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(!g.view.hasMachine)return;
    ep_stage_start_tunnel(handle,heavy,0);
    g.beginMachine(skipDialogue!=0);g.sync();
}
void ep_stage_start_tunnel(void *handle,int heavy,int inner) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(!g.view.hasTunnel)return;
    ep_stage_start_cliff(handle,heavy);
    g.beginTunnel(inner!=0,true);g.sync();
}
void ep_stage_start_encounter(void *handle,int heavy,int battle) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(!g.view.hasEncounter)return;
    ep_stage_start_cliff(handle,heavy);
    g.beginEncounter(battle!=0,true);g.sync();
}
void ep_stage_start_heights(void *handle,int heavy,int onGallery) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(!g.view.hasHeights)return;
    ep_stage_start_cliff(handle,heavy);
    g.beginHeights(onGallery!=0,true);g.sync();
}
void ep_stage_start_cave(void *handle,int heavy,int atPhone) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(!g.view.hasCave)return;
    ep_stage_start_switches(handle,heavy,1);
    if(!atPhone) {g.view.hero.x=247;g.view.hero.y=1610;}
    g.beginCave(atPhone!=0);
    g.camera={g.view.hero.x-148,g.heroY()-124,0,0};g.sync();
}
void ep_stage_start_switches(void *handle,int heavy,int inRoom) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(!g.view.hasSwitches)return;
    ep_stage_start_cliff(handle,heavy);
    auto &h=g.view.hero;
    h.x=905;h.y=2308;
    g.beginTrail(inRoom!=0);g.sync();
}
void ep_stage_start_cliff(void *handle,int heavy) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(!g.view.hasCliff)return;
    ep_stage_start_summit(handle,heavy);
    g.arriveCliff();g.sync();
}
void ep_stage_start_summit(void *handle,int heavy) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(!g.view.hasSummit)return;
    ep_stage_start_map3(handle,heavy);
    g.arriveSummit();g.sync();
}
void ep_stage_start_rain_east(void *handle,int heavy) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(!g.view.hasRainEast)return;
    ep_stage_start_map3(handle,heavy);
    g.arriveRainEast();g.sync();
}
void ep_stage_start_rain_lower(void *handle,int heavy) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(!g.view.hasRainLower)return;
    ep_stage_start_map3(handle,heavy);
    g.arriveRainLower();g.sync();
}
void ep_stage_start_rain_key(void *handle,int heavy) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(!g.view.hasRainKey)return;
    ep_stage_start_map3(handle,heavy);
    g.arriveRainKey();g.sync();
}
void ep_stage_start_rain_gate(void *handle,int heavy) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(!g.view.hasRainGate)return;
    ep_stage_start_map3(handle,heavy);
    g.arriveRainGate();g.sync();
}
void ep_stage_start_belts(void *handle,int heavy) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(!g.view.hasRainBelts)return;
    ep_stage_start_map3(handle,heavy);
    g.arriveBelts();g.sync();
}
void ep_stage_start_boss1(void *handle,int heavy) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(g.view.hasBoss1) {
        g.startTerminal(heavy!=0,true);g.arriveBoss();g.sync();
    }
}
void ep_stage_start_terminal(void *handle,int heavy,int powered) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(g.view.hasTerminal)g.startTerminal(heavy!=0,powered!=0);
}
void ep_stage_start_disk(void *handle,int heavy,int byLift) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(g.view.hasDiskLift)g.startDisk(heavy!=0,byLift!=0);
}
void ep_stage_start_ramp(void *handle,int heavy) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(g.view.hasRamp)g.startRamp(heavy!=0);
}
void ep_stage_start_east(void *handle,int heavy) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(g.view.hasEastRoute)g.startEast(heavy!=0);
}
void ep_stage_start_posts(void *handle,int heavy) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(g.view.hasUpperRoute)g.startPosts(heavy!=0);
}
void ep_stage_start_west(void *handle,int heavy,int atBridge) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(g.view.hasWestRoute)g.startWest(heavy!=0,atBridge!=0);
}
void ep_stage_start_trade(void *handle,int heavy) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(!g.view.hasTrade)return;
    g.startIsland(heavy!=0);
    g.candyCheckpoint(false);
}
void ep_stage_start_island(void *handle,int heavy) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(g.view.hasIsland)g.startIsland(heavy!=0);
}
void ep_stage_start_rewards(void *handle,int heavy) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(g.view.hasSaws)g.startRewards(heavy!=0);
}
void ep_stage_start_crossing(void *handle,int heavy,int farBank) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(g.view.hasCrossing)g.startCrossing(heavy!=0,farBank!=0);
}
void ep_stage_start_return(void *handle,int heavy) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(g.view.hasNorth)g.startReturn(heavy!=0);
}
void ep_stage_start_north(void *handle,int heavy) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(g.view.hasNorth)g.startNorth(heavy!=0);
}
void ep_stage_start_upper(void *handle,int heavy) {
    if(!handle)return;
    auto &g=*static_cast<ep::Game*>(handle);
    if(g.view.hasNext)g.startUpper(heavy!=0);
}
void ep_stage_close(void *handle) {delete static_cast<ep::Game*>(handle);}
unsigned ep_stage_tick(void *handle,unsigned keys) {
    return handle ? static_cast<ep::Game*>(handle)->tick(keys):0;
}
EPStageState ep_stage_state(const void *handle) {
    return handle?static_cast<const ep::Game*>(handle)->view:EPStageState{};
}
int ep_stage_draw(const void *handle,uint8_t *bytes,int length,int transparent) {
    if(!handle || !bytes || length<EP_STAGE_W*EP_STAGE_H*4)return 0;
    const auto &game=*static_cast<const ep::Game*>(handle);
    if(game.pack) {
        if(length<EP_HD_W*EP_HD_H*4)return 0;
        try {ep::HDView(game,bytes).draw();} catch(...) {return 0;}
    } else ep::Board(game,bytes).draw(transparent!=0);
    return 1;
}
