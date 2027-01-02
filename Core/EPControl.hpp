#pragma once
#include "EPHD.hpp"
#include <cmath>

namespace ep {
// Native 60 Hz controller. Keep the fractional part across ticks, including
// negative steps. The public stage and camera coordinates are whole pixels.
struct Control {
    enum class Action { Idle, Walk, Up, Run, Jump, Hop, Slide, Strike, Vault };
    Action state=Action::Idle;
    int frame=0,age=0,rx=0,ry=0,ground=300;
    int tapDir=0,tapAge=0,hitStop=0,chain=0,chainTime=0;
    int airStrike=-1,fall=0,damage=0;
    bool longHop=false,movingStrike=false,hit=false,active=false;
    Point launch;
    std::array<int,2> beltAge{};
    bool airborne() const {return state==Action::Jump || state==Action::Hop || state==Action::Vault;}
    bool running() const {return state==Action::Run;}
    bool longJumpReady() const {return running() && age>=17;}
    void enter(Action next) {state=next;age=0;}
    void interrupt(EPStagePlayer &h) {
        h.walk=h.punch=chainTime=chain=hitStop=tapDir=0;
        hit=active=false;
        if(!airborne()) {enter(Action::Idle);frame=0;}
    }

    // Guide horizontal travel along the middle corridor between the
    // disconnected upper and lower strips of FLOORBS3. Retain lane input.
    static int tunnelY(int x) {
        static constexpr Point path[]={{0,260},{146,260},{190,275},{256,275},{305,255},
            {398,255},{448,272},{530,272},{555,275},{600,275},{645,260},{710,260},
            {742,249},{773,234},{833,220},{928,220},{981,222},{1050,222},{1120,206},
            {1172,199},{1240,208}};
        Point a=path[0];
        for(auto b:path) {
            if(b.x>a.x && x<=b.x)return a.y+(x-a.x)*(b.y-a.y)/(b.x-a.x);
            a=b;
        }
        return a.y;
    }
    struct Terrain {
        const Floor &floor;
        const Layout &map;
        int limit;
        bool eastOpen=false;
        int upper=0,north=0,crossing=0;
        bool island=false,rainDeck=false,rainStairs=false;
        int rainRoute=0,cliffRoute=0,tunnelLeft=0;
        bool islandPath() const {return crossing==8 || crossing==11 || crossing==14 || crossing==18 || crossing==19;}
        int height(int x,int y) const {
            // The eight-pixel shutter opens after the last group.
            if(cliffRoute==75 && x>=1248 && x<1256 && y>=184 && y<=232)return 300;
            // The intact bridge covers a diagonal void on FLOOR2.
            if(map.third && crossing==28 && x>=1032 && x<1152 && y==1116)return 572;
            if(map.second)return floor.heightAt(x,y,map);
            // MAP000 ControlEvent1 closes the approach at row 136. Its
            // sequel clears that row and installs the two rows of steps.
            if(eastOpen && x>=2768 && x<2832 && y>=1088 && y<1104)return 339;
            if(x>=2656 && x<2896 && y>=1088 && y<1096)return eastOpen?300:900;
            return floor.heightAt(x,y,map);
        }
        int support(int x,int y) const {
            if(rainStairs || map.cliff)return height(x,y);
            return std::max({height(x-8,y),height(x,y),height(x+8,y)});
        }
        bool slope(int x,int y,int z) const {
            int l=height(x-8,y),c=height(x,y),r=height(x+8,y);
            return (l!=c || r!=c) && std::abs(l-c)<=6 && std::abs(r-c)<=6 &&
                   std::abs(std::max({l,c,r})-z)<=6;
        }
    };
    void move(EPStagePlayer &h,const Terrain &t,int vx,int vy,bool air=false) {
        const int fx=std::clamp(h.x*256+rx+vx,(t.map.second?16:1142)*256,t.limit*256);
        const int fy=std::clamp(h.y*256+ry+vy,0,(t.map.height-1)*256);
        auto take=[&](int x,int y) {
            if(t.cliffRoute>=77) {
                // The machine room opens out into the full width of the deck.
                if(x/256<t.tunnelLeft || y/256<176 || y/256>247)return false;
            } else if(t.cliffRoute>=66) {
                if(x/256<t.tunnelLeft)return false;
                int line=tunnelY(x/256);
                y=std::clamp(y+256*(line-tunnelY(h.x)),(line-18)*256,(line+18)*256);
                while(t.support(x/256,y/256)!=300 && y/256!=line)
                    y+=y/256<line?256:-256;
            }
            int z=t.support(x/256,y/256);
            if(t.map.cliff) {
                // The ledges are vertically stacked. Restrict each encounter
                // to its own walkable strip, including during running jumps.
                int px=x/256,py=y/256;
                if(t.cliffRoute>=66) {
                    if(z!=300)return false;
                } else if(t.cliffRoute==14) {
                    if(px<761 || py<2048 || py>2066 || z!=600)return false;
                } else if(t.cliffRoute==18) {
                    if(px<409 || py<2049 || py>2067 || (z!=602 && z!=606))return false;
                } else if(t.cliffRoute==20) {
                    if(px<530 || py<1907 || py>1934 || z!=627)return false;
                } else if(t.cliffRoute==37 || t.cliffRoute==38) {
                    if(px<494 || py<1211 || py>1221 || (z!=810 && z!=814))return false;
                } else if(t.cliffRoute==61) {
                    if(px<474 || py<1000 || py>1015 || z!=1002)return false;
                } else if(t.cliffRoute==49) {
                    if(px<606 || py<1096 || py>1134 || z!=927)return false;
                } else if(t.cliffRoute==52) {
                    if(px<372 || py<1106 || py>1134 || z!=927)return false;
                } else if(t.cliffRoute==40) {
                    if(px<417 || py<1290 || py>1326 || z!=785)return false;
                } else if(t.cliffRoute==27) {
                    if(px<106 || py<1546 || py>1655 || z!=747)return false;
                } else if(t.limit<=560) {
                    if(py<2353 || py>2374 || (z!=532 && z!=535))return false;
                } else if(t.limit<=808) {
                    if(px<730 || py<2234 || py>2246 || z!=596)return false;
                } else if(px<888 || py<2297 || py>2323 || (z!=300 && z!=304))return false;
            } else if(t.rainRoute) {
                int px=x/256,py=y/256;
                if(t.rainRoute>=50) {
                    if(t.rainRoute<=53) {
                        if(px<1940 || py<928 || py>943 || (z!=508 && z!=516))return false;
                    } else if(t.rainRoute<=56) {
                        if(px<2160 || py<869 || py>884 || z!=572)return false;
                    } else if(px<2356 || py<872 || py>885 || (z!=668 && z!=684))return false;
                    if(std::abs(z-ground)<=16)ground=z;
                } else if(t.rainRoute>=45) {
                    if(px<1568 || py<1080 || py>1111 || (z!=412 && z!=428))return false;
                    if(std::abs(z-ground)<=16)ground=z;
                } else if(t.rainRoute==16) {
                    if(px<1100 || py<904 || py>942 || z!=780)return false;
                } else if(t.rainRoute==35) {
                    if(px<1080 || py<992 || py>1045 || z!=620)return false;
                } else if(t.rainRoute==38) {
                    if(px<1072 || py<1052 || py>1078 || z!=407)return false;
                } else if(t.rainRoute==26 || t.rainRoute==27) {
                    if(px<1416 || py<856 || py>883 || z!=732)return false;
                } else if(px<1224 || py<920 || py>947 || z!=676)return false;
            } else if(t.rainStairs) {
                int px=x/256,py=y/256;
                if(px<796 || py<904 || py>=(px>=1096?944:928) || z<716 || z>780)return false;
            } else if(t.rainDeck) {
                if(x/256<480 || y/256<976 || y/256>=1032 || z!=556)return false;
            } else if(t.map.rain) {
                // Keep the battle on the entrance deck. Its two 8-unit steps
                // exceed the ordinary slope tolerance, even when walking.
                if(y/256<1056 || y/256>=1112 || z<500 || z>516)return false;
                if(!air && std::abs(z-ground)<=8)ground=z;
            }
            if(t.map.bossRoom && (y/256<280 || y/256>=388 || z<300 || z>305))return false;
            if(t.map.third) {
                // Only allow a gap crossing in flight after clearing the first bank.
                if(t.crossing==21 || t.crossing==22) {
                    int px=x/256,py=y/256;
                    if(px<540 || px>711 || py<1240 || py>=1288 || z!=452)return false;
                } else if(t.crossing==28) {
                    if(x/256<990 || x/256>1208 || y/256!=1116 || z!=572)return false;
                } else if(t.crossing>=34 && t.crossing<=36) {
                    int px=x/256,py=y/256;
                    if(px<906 || px>1142 || py<1040 || py>=1080 || z<691 || z>695)return false;
                } else if(t.crossing==40) {
                    if(x/256<1152 || x/256>1216 || y/256<1088 || y/256>1139 || z!=572)return false;
                } else if(t.crossing==50) {
                    int px=x/256,py=y/256;
                    if(px<1552 || px>2152 || py<1000 || py>1047 || z<732 || z>886)return false;
                } else if(t.crossing==83 || t.crossing==84) {
                    if(x/256<568 || x/256>756 || y/256<938 || y/256>984 || z!=803)return false;
                } else if(t.crossing==89 || t.crossing==90) {
                    if(x/256<32 || x/256>292 || y/256!=914 || z!=844)return false;
                } else if(t.crossing==67) {
                    if(x/256<944 || x/256>1136 || y/256<1040 || y/256>=1080 || z<691 || z>695)return false;
                } else if(t.crossing==73 || t.crossing==74) {
                    if(x/256<930 || x/256>1056 || y/256<976 || y/256>=1000 || z!=907)return false;
                } else if(t.crossing==61 || (t.crossing>=64 && t.crossing<=66)) {
                    int px=x/256,py=y/256;
                    if(px<1880 || px>2056 || py<880 || py>=936 || z!=1076)return false;
                } else if(t.crossing>=47) {
                    int px=x/256,py=y/256;
                    if(px<1384 || px>1604 || py<1050 || py>1108 || z<672 || z>678)return false;
                } else if(t.crossing>=42) {
                    int px=x/256,py=y/256;
                    if(px<1160 || px>1406 || py<1096 || py>1139 || z<572 || z>576)return false;
                } else if(t.crossing>=29) {
                    if(x/256<1152 || x/256>1240 || y/256<1080 || y/256>1127 || z!=572)return false;
                } else if(t.islandPath()) {
                    // Two gaps flank the small capacitor platform. Only a jump
                    // may cross the void. fly() recovers to the takeoff point.
                    int px=x/256,py=y/256;
                    if((t.crossing==18 && px<1440) || (t.crossing>8 && px<1136))return false;
                    if(px<734 || py<1248 || py>=1360)return false;
                    if(!air && (z<407 || z>411))return false;
                    if(air && z<407 && (px<1224 || px>1440))return false;
                } else if(t.crossing>=6) {
                    if(t.crossing==20 && x/256>1240)return false;
                    if(x/256<734 || y/256<1248 || y/256>=1344 || z<407 || z>411)return false;
                } else if(y/256<(t.crossing==5?1328:1352) || y/256>=1398)return false;
                if(t.crossing>=3 && t.crossing!=89 && t.crossing!=90 && x/256<512)return false;
                if(z<290 && !(air && t.islandPath()) && !(air && t.crossing==2 && x/256>=410 && x/256<=610))return false;
                if(t.crossing==1 && x/256>494)return false;
            }
            // The player cannot leave an unfinished encounter on a one-way
            // step. Jump arcs over a step still use their usual recovery.
            if(t.north && t.north<3 && (y/256>755 || x/256<(t.north==1?860:804) || z<570))return false;
            if(t.upper && (y/256>=1080 || y/256<656))return false;
            if(t.upper==1 && y/256<992)return false;
            if(t.upper==2 && z>=508)return false;
            if(t.upper && t.north<3 && x/256<696 && y/256<768)return false;
            if(t.north>=3) {
                // Keep the return on the cleared bridge. The second lift
                // opens the upper landing only after the key is used.
                const int px=x/256,py=y/256;
                if(py>=800 || z<508 || px<53 || (px<700 && px>246 && py<768))return false;
                if(px<270 && z>=597 && (t.north==3 || px>195))return false;
                if(t.north==5 && z<597)return false;
                if(px<204 && py<728)return false;
                // On the way back, allow walking off the key pedestal and
                // the descending bridge steps. Reuse the jump's fall pose.
                if(t.north==3 && !air && ground-z>6 && ground-z<=75 &&
                   (px>635 || (px>580 && ground<=528))) {
                    launch={h.x,h.y};h.x=px;h.y=py;rx=x%256;ry=y%256;
                    airStrike=-1;active=false;h.z=h.walk=0;
                    enter(Action::Jump);age=32;
                    return true;
                }
            }
            // This preview still stops at pit edges and retries a missed jump.
            // The slope rises almost as fast as a running jump. Measure
            // clearance above the local surface, keeping the jump arc intact.
            if(air && t.crossing!=50 && !t.rainStairs ? z>ground+h.z : std::abs(z-ground)>6)return false;
            h.x=x/256;h.y=y/256;rx=x%256;ry=y%256;
            if(!air || t.crossing==50 || t.rainStairs)ground=z;
            return true;
        };
        if(take(fx,fy) || air || !vx || !vy)return;
        if(t.slope(h.x,h.y,ground) && take(fx,h.y*256+ry))return;
        if((!running() || t.map.rain) && !take(h.x*256+rx,fy))take(fx,h.y*256+ry);
    }

    void belts(EPStagePlayer &h,const Terrain &t,const Camera &camera) {
        if(t.map.third && t.island && t.crossing>=6 && !airborne() && !h.punch) {
            if(t.crossing==50 && ground==732) {
                int lane=h.x-1561-(h.y-996);
                if(lane>=-8 && lane<43)move(h,t,192,192);
            }
            // ConveyerController(1018,1100,984,1254,407,5,1,965,1252,3).
            // Apply the same diagonal displacement as the animated arrows.
            int lane=h.x-965-(h.y-1252);
            if(ground==407 && h.y>=1252 && h.y<1336 && lane>=-8 && lane<43)
                move(h,t,192,192);
        }
        if(t.map.second)return;
        for(int i=0;i<2;i++) {
            int &ticks=beltAge[i],trigger=i?2071:1750;
            if(camera.x>trigger-(ticks?450:150) && camera.x<trigger+200 &&
               std::abs(camera.y-1047)<150)ticks=std::min(72,ticks+1);
            if(ticks<72 || airborne() || h.punch)continue;
            int lane=h.y/8-1092/8;
            if(lane<0 || lane>=10)continue;
            for(int x:{h.x-8,h.x+8}) {
                int col=x/8-(i?2016:1696)/8-lane;
                if(col<0 || col>5)continue;
                size_t at=12+7*size_t(h.y/8*t.floor.cols+x/8);
                auto a=word(t.floor.data,at);
                int half=(a&0x8000)?0:t.map.slopes[((a&0x4000)?0:64)+8*(h.y%8)+x%8];
                if(half!=(col==0))continue;
                int v=i?192:128;
                move(h,t,v,v);
                return;
            }
        }
    }

    void land(EPStagePlayer &h,int z,bool slide) {
        ground=z;h.z=h.punch=0;airStrike=-1;hitStop=0;
        enter(slide?Action::Slide:Action::Idle);
    }
    void recover(EPStagePlayer &h) {
        h.x=launch.x;h.y=launch.y;rx=ry=0;
        land(h,ground,false);frame=0;active=false;
    }
    void beginJump(EPStagePlayer &h) {
        const bool run=running();
        longHop=longJumpReady();
        launch={h.x,h.y};
        h.z=h.punch=h.walk=fall=chainTime=tapDir=0;
        airStrike=-1;movingStrike=false;hit=false;
        enter(run?Action::Hop:Action::Jump);
    }
    void fly(EPStagePlayer &h,const Terrain &t,const hd::Motion &m,int dx,int dy,
             unsigned edge,unsigned &events) {
        const auto &extra=m.extra;
        const auto &hop=longHop?extra.longHop:extra.shortHop;
        bool run=state==Action::Hop;
        bool striking=airStrike>=0;
        int vx=0,vy=0;
        if(run) {
            if(striking) {
                if(age>=60 || airStrike>=int(extra.runFrames.size()))return recover(h);
                frame=extra.runFrames[airStrike];
                active=extra.runFlags[airStrike]==3;
                h.z+=hop.attackRise[age]-(h.heavy && airStrike>17?4:0);
                ++airStrike;
            } else if(age<int(hop.rise.size())) {
                frame=longHop?(h.heavy?271:266)+age:extra.shortFrames[age];
                int rise=hop.rise[age];
                h.z+=rise+(t.crossing==50?rise/2:0);
                if(age<5){++age;return;}
            } else {
                if(fall>=24)return recover(h);
                frame=h.heavy?273:304;
                h.z+=hop.fall[fall++];
            }
            vx=h.face*(longHop?1024:768);
        } else if(t.upper && age>=32 && !striking) {
            // Keep the final pose for a short descent to a lower screw head.
            frame=m.jump.back();
            h.z-=5;
        } else if(striking) {
            int i=std::min(airStrike++,movingStrike?31:int(m.attacks[0].flags.size())-1);
            frame=movingStrike?extra.airFrames[i]:m.attacks[0].first+i;
            active=(movingStrike?extra.airFlags[i]:m.attacks[0].flags[i])==3;
            h.z+=(movingStrike?m.rise:extra.airRise)[age%32];
            if(movingStrike)vx=h.face*512;
        } else {
            frame=m.jump[age];
            h.z+=m.rise[age];
            if(age>=2) {
                vx=dx*512;vy=dy*230;
                if((edge&EP_HIT) && age<27) {
                    if(!dx && dy)move(h,t,0,vy,true);
                    movingStrike=dx!=0;airStrike=0;
                    events|=EP_SOUND_SWING;
                    ++age;return;
                }
                if(dx)h.face=dx;
            }
        }
        move(h,t,vx,vy,true);
        int z=t.support(h.x,h.y);
        bool descending=run?(striking || age>(longHop?21:17)):age>20;
        bool validLanding=!t.islandPath() || (z>=407 && z<=411);
        if(descending && validLanding && z>=ground+h.z && z>=250 && (z<800 || t.crossing>=50)) {
            land(h,z,run && !striking);
        } else if(t.upper && !run && !striking && age>=31 && age<(t.north==3?48:41) &&
                  z>=404 && z<ground && ground-z<=(t.north==3?75:48)) {
            ++age;
        } else if((!run && age>=(striking && !movingStrike && !h.heavy?33:31)) ||
                  h.z< -64) {
            recover(h);
        } else if(run && !striking && (edge&EP_HIT) && (!fall || !h.heavy)) {
            airStrike=0;events|=EP_SOUND_SWING;
        } else ++age;
        if(airborne() && striking)damage=2;
    }
    // A single swing can touch each target once. Only a confirmed strike
    // arms the next combo step, even if the attack key stays down.
    void confirm(const EPStagePlayer &h) {
        hit=true;
        hitStop=airborne()?(state==Action::Jump && !movingStrike && h.heavy?8:4):
                (!h.heavy && chain==1?0:2);
    }
    unsigned step(EPStagePlayer &h,const Terrain &t,const hd::Motion &m,const Camera &cam,
                  int dx,int dy,unsigned input,unsigned edge) {
        unsigned events=0;
        active=false;
        if(hitStop>0) {--hitStop;return 0;}
        belts(h,t,cam);
        // Assisted north jump across the 75-unit rise, using both heroes'
        // normal jump poses. Commit only to a verified landing on FLOOR2.
        if(t.crossing==5 && !airborne() && !h.punch && dy<0 && (edge&EP_JUMP) &&
           h.x>=734 && h.y<=1340 && t.support(h.x,1284)==407) {
            enter(Action::Vault);launch={h.x,h.y};rx=ry=h.walk=chainTime=tapDir=0;
            return EP_SOUND_JUMP;
        }
        if(state==Action::Vault) {
            frame=m.jump[age];
            int tick=++age;
            h.y=launch.y+(1284-launch.y)*tick/32;
            h.z=75*tick/32+tick*(32-tick)/6;
            if(tick==32)land(h,407,false);
            return 0;
        }
        if(airborne()) {
            fly(h,t,m,(edge&(EP_LEFT|EP_RIGHT))?0:dx,(edge&(EP_UP|EP_DOWN))?0:dy,edge,events);
            if(t.crossing==50 && !airborne())ground=t.support(h.x,h.y);
            return events;
        }
        if(state==Action::Slide) {
            auto &j=longHop?m.extra.longHop:m.extra.shortHop;
            frame=(h.heavy?311:306)+age;
            move(h,t,h.face*j.slide[age]*256,0);
            if(++age==17)enter(Action::Idle);
            return 0;
        }
        if(state==Action::Strike && !h.punch) {
            chainTime=hit?12:0;
            enter(Action::Idle);
        }
        const bool touch=input&EP_TOUCH_MOVE;
        const bool fast=touch && (input&EP_TOUCH_RUN);
        if(touch)tapDir=0;
        if(running() && touch && !fast) {
            // A slide from run to A releases the button and presses jump in
            // the same tick. Take off with the distance already earned.
            if(dx==h.face && (edge&EP_JUMP)) {
                beginJump(h);
                return EP_SOUND_JUMP|EP_STAGE_RUN;
            }
            // Keep moving at walking speed on the actual release tick.
            enter(dy<0?Action::Up:Action::Walk);
        }
        if(!h.punch && (edge&EP_JUMP) && !running()) {
            beginJump(h);return EP_SOUND_JUMP;
        }
        if(!h.punch && (input&EP_HIT)) {
            chain=chainTime?chain%(int(m.attacks.size())-1)+1:1;
            hit=false;tapDir=chainTime=h.walk=0;
            h.punch=int(m.attacks[chain].flags.size());
            enter(Action::Strike);
            events|=EP_SOUND_SWING;
        }
        if(state==Action::Strike) {
            auto &clip=m.attacks[chain];
            frame=clip.first+age;
            active=clip.flags[age++]==3;
            damage=h.heavy?(chain==3?4:2):(chain==4?2:1);
            --h.punch;
            return events;
        }
        if(chainTime)--chainTime;
        const int vy=h.heavy?160:192;
        if(running()) {
            if(dx!=h.face) {enter(Action::Idle);h.walk=0;return 0;}
            frame=(h.heavy?120:124)+age%(h.heavy?32:23);
            move(h,t,dx*(h.heavy?640:768),dy*vy/2);
            if(airborne())return 0;
            if(edge&EP_JUMP) {beginJump(h);return EP_SOUND_JUMP|EP_STAGE_RUN;}
            ++age;return 0;
        }
        if(tapDir && ++tapAge>10)tapDir=0;
        const bool padPress=!touch && dx && (edge&(EP_LEFT|EP_RIGHT));
        if(dx && (fast || (padPress && tapDir==dx))) {
            h.face=dx;tapDir=0;enter(Action::Run);return 0;
        }
        if(padPress) {tapDir=dx;tapAge=0;}
        if(!dx && !dy) {
            h.walk=0;
            if(state!=Action::Idle)enter(Action::Idle);
            frame=h.heavy?(age/3)%29:age%61;
            ++age;return 0;
        }
        Action desired=dy<0?Action::Up:Action::Walk;
        if(dx)h.face=dx;
        if(state!=desired) {enter(desired);return 0;}
        h.walk=1+age%(h.heavy?44:30);
        frame=(dy<0?(h.heavy?75:93):(h.heavy?30:62))+h.walk-1;
        move(h,t,dx*256,dy*vy);
        ++age;
        return 0;
    }
};
}
