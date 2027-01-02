// Synthetic controller checks run on CI. Full map playback is opt-in and
// only reads local files supplied by the developer.
static void checkControl() {
    for(auto blade:blades) {
        assert(!blade.live(0) && !blade.live(blade.rest));
        assert(blade.live(blade.rest+5*blade.rate));
        for(int n=0;n<62000;++n)assert(blade.frame(n)>=2606 && blade.frame(n)<=2628);
    }
    NorthBattle schedule;
    std::array<int,16> times{};
    int count=0;
    for(int t=0;t<=700;++t) {
        schedule.step([&](int id,NorthBattle::Slot spawn) {
            assert(spawn.color>=0 && spawn.color<4);
            times[id]=t;
            ++count;
        });
        if(t==200)for(int i=0;i<4;++i)schedule.defeated(i);
        if(t==500)schedule.defeated(4);
    }
    assert(count==16 && schedule.spawned==65535);
    for(int i=0;i<7;++i)assert(times[i]==70*i);
    assert(times[7]==431 && times[8]==471 && times[9]==531);
    assert(times[10]==426 && times[11]==471 && times[12]==561);
    assert(times[13]==421 && times[14]==421 && times[15]==501);
    std::puts("North schedule: seven drops and nine conditional reserves OK");
    Layout map;
    Floor f;
    f.base=300;f.cols=400;f.rows=150;
    f.data.resize(12+7*400*150);
    auto put=[&](int x,int y,int value) {
        size_t p=12+7*(y/8*400+x/8);
        f.data[p]=value&255;f.data[p+1]=0x80|(value>>8);
    };
    for(int y=0;y<1200;y+=8)for(int x=0;x<3200;x+=8)put(x,y,300);
    Control::Terrain t{f,map,3180};
    const Control::Terrain opened{f,map,3180,true};
    assert(t.height(2655,1092)==300 && t.height(2656,1092)==900);
    assert(t.height(2895,1092)==900 && t.height(2896,1092)==300);
    assert(t.height(2798,1088)==900 && t.height(2798,1096)==300);
    assert(opened.height(2656,1092)==300 && opened.height(2895,1092)==300);
    for(int y=1088;y<1104;y++)for(int x=2767;x<=2832;x++)
        assert(opened.height(x,y)==(x>=2768 && x<2832?339:300));
    assert(f.heightAt(2798,1092,map)==300);
    // Exercise the transition without any proprietary artwork in CI.
    {
        Layout first=map;
        first.gate={3014,928};first.min={1180,1132};
        Game trial(first);
        trial.floor=f;
        trial.pack=std::make_unique<hd::Pack>();
        auto &pack=*trial.pack;
        pack.otherFloor=f;
        pack.initialFloor=f.data;
        pack.map.w=pack.otherMap.w=6400;
        pack.otherLayout.second=true;
        pack.otherLayout.min={50,1099};pack.otherLayout.max={58,1099};
        pack.otherLayout.gate={30,1104};pack.otherLayout.view={0,1000};
        pack.otherLayout.placed.push_back({Kind::Disc,{246,1138}});
        trial.reset();
        trial.view.hero={3025,943,0,1,1,0,0,5,0};
        trial.beginPassage();
        int changes=0;
        for(int i=0;i<204;i++)changes+=!!(trial.tick(EP_SWAP|EP_HIT)&EP_STAGE_ARRIVE);
        assert(changes==1 && trial.view.hero.hp==5 && trial.view.hero.heavy==1);
        assert(!trial.view.passage && trial.view.mapIndex==1 && !trial.view.complete);
        assert(trial.terrain(550).height(48,1104)==384);
        trial.view.hero.x=475;trial.view.hero.y=1089;
        trial.view.remaining=0;trial.view.keyPhase=3;
        assert(!trial.entranceTick() && trial.view.keyPhase==3);
        trial.floor.data[18+7*(136*400+59)]=8;
        assert(trial.entranceTick()==EP_STAGE_LIFT);
        for(int i=0;i<79;++i) {
            trial.moveLift();
            assert(trial.view.liftHeight>=342 && trial.view.liftHeight<=382);
            assert(trial.control.ground==trial.view.liftHeight);
        }
        assert(trial.view.liftHeight==342);
        ep_stage_start_next(&trial);
        assert(trial.floor.data==f.data && !trial.view.keyPhase);
        ep_stage_start_upper(&trial,1);
        assert(trial.view.upper==1 && trial.view.hero.heavy && trial.view.hero.hp==8);
        assert(trial.view.enemies==3 && !trial.view.defeated && trial.units.size()==3);
        assert(trial.units[0].disc.speedX==108 && trial.units[1].disc.speedY==40);
        assert(!Game::northEntry({750,279,0,0}) && Game::northEntry({751,279,0,0}));
        assert(!Game::northEntry({920,279,0,0}) && !Game::northEntry({919,280,0,0}));
        assert(Game::northEntry({919,279,0,0}));
        pack.north=true;pack.entry.w=1280;
        pack.entryFloor=f;
        auto &entry=pack.entryLayout;
        entry.second=entry.third=true;entry.gate={102,1344};
        entry.min={122,1339};entry.max={130,1339};entry.view={0,1224};
        entry.height=1424;entry.width=640;
        pack.entryFloor.rows=178;
        pack.entryFloor.data.resize(12+7*400*178);
        trial.startReturn(true);
        trial.view.hero={172,744,0,-1,1,0,0,5,0};
        assert(!trial.returnTick() && trial.view.north==3);
        trial.floor.data[18+7*(93*400+21)]=12;
        assert(trial.returnTick()==EP_STAGE_WEST_LIFT);
        for(int i=0;i<78;i++) {
            assert(!trial.returnTick());
            assert(trial.control.ground==trial.view.liftHeight);
        }
        assert(trial.view.liftHeight==534);
        trial.control.ground=597;trial.view.hero.x=88;trial.view.hero.y=729;
        assert(trial.returnTick()==EP_STAGE_UPPER);
        trial.returnTick();
        assert(trial.view.passage==3);
        int third=0;
        for(int i=0;i<204;++i)third+=!!(trial.tick(EP_SWAP|EP_HIT)&EP_STAGE_THIRD);
        assert(third==1 && trial.view.mapIndex==2 && trial.view.hero.heavy);
        assert(trial.view.hero.hp==5 && trial.view.hero.x==138 && !trial.view.passage);
        assert(!trial.view.north && !trial.view.remaining && !trial.view.keyPhase);
        trial.firstBank();
        assert(trial.units.size()==2 && trial.guardBank(trial.units[0])==6);
        assert(trial.units[0].guard.speedX==80 && trial.units[1].guard.speedY==50);
        trial.view.defeated=2;
        assert(trial.crossingTick()==EP_STAGE_GAP);
        trial.view.hero.x=600;trial.control.ground=332;
        trial.camera={430,1224,0,0};
        assert(!trial.crossingTick() && trial.view.crossing==3);
        trial.camera.x=431;
        assert(trial.crossingTick()==EP_STAGE_AMBUSH && trial.view.enemies==5);
        for(int i=0;i<26;++i)assert(!trial.crossingTick() && trial.units.empty());
        assert(!trial.crossingTick() && trial.units.size()==3 && trial.guardBank(trial.units[0])==7);
        trial.view.defeated=5;
        assert(trial.crossingTick()==EP_SOUND_PICK && trial.view.complete==1);
        trial.view.complete=0;pack.saws=true;trial.view.hasSaws=1;trial.view.crossing=4;
        assert(trial.crossingTick()==EP_STAGE_LOOT && trial.view.drops==3);
        trial.view.hero={670,1350,0,1,0,0,0,3,0};
        trial.control.ground=332;
        assert(!trial.crossingTick() && trial.view.drops==3 && trial.pickupTarget()==1);
        trial.view.hero.y=1329;
        assert(!trial.pickupTarget());
        trial.view.hero.x=681;trial.view.hero.y=1354;
        trial.control.ground=407;
        assert(!trial.pickupTarget());
        trial.control.ground=332;
        trial.control.enter(Control::Action::Jump);
        assert(!trial.pickupTarget());
        trial.control.enter(Control::Action::Idle);
        trial.held=0; // End the held attack from the preceding map transition.
        // One press in overlapping reach should choose only the closest drop.
        for(int i=1;i<=35;++i) {
            assert(trial.tick(i<35?EP_HIT:0)==(i==15?unsigned(EP_SOUND_PICK):0u));
            assert(trial.view.hero.hp==(i<15?3:7) && trial.view.drops==(i<15?3:2));
            assert(trial.view.picking==(i<35?1:0) && !trial.view.hero.punch);
        }
        assert(trial.view.healed==4 && trial.view.pickupTarget==2);
        for(int i=1;i<=35;++i)
            assert(trial.tick(i==1?EP_HIT:0)==(i==15?unsigned(EP_SOUND_PICK):0u));
        assert(!trial.view.drops && trial.view.mines==1 && trial.view.healed==-1);
        std::puts("MAP002 X pickup, range, overlap, airborne and HP recovery OK");
        // The first event requires a fresh button press per page and
        // cannot grant the key belonging to the later exchange event.
        trial.view.crossing=9;trial.view.hero.x=1503;trial.view.hero.y=1340;
        trial.camera={1360,1056,0,18};trial.held=0;pack.island=true;
        assert(trial.tick(EP_JUMP)==EP_STAGE_TALK);
        for(int n=1;n<=6;++n) {
            for(int j=0;j<80;++j)trial.tick(EP_JUMP);
            assert(trial.view.dialogue==n && !trial.view.complete && trial.view.backX==336);
            trial.tick(0);trial.tick(EP_JUMP);
        }
        assert(!trial.view.keyPhase && trial.view.crossing==11 && trial.view.complete);
        std::puts("Second lift, MAP002 transfer, dialogue and character retention OK");
        trial.reset();
        assert(!trial.view.upper);
        assert(!trial.view.mapIndex && trial.floor.data==f.data && trial.view.hero.x==1180);
        std::puts("MAP001 gate, state transfer, pad, lift cycle and reset OK");
    }
    Game gate(map);
    gate.floor=f;
    gate.view.hero={2750,1110,0,1,0,0,0,8,0};
    assert(!gate.openEast());
    gate.view.hero.x=2751;
    gate.control.enter(Control::Action::Jump);
    assert(!gate.openEast());
    gate.control.enter(Control::Action::Idle);
    assert(gate.openEast() && !gate.openEast());
    gate.reset();
    assert(!gate.view.eastOpen);
    Camera cam{1112,1000,16,70};
    for(int heavy:{0,1}) {
        Control c;
        auto h=EPStagePlayer{1180,1132,0,1,heavy,0,0,8,0};
        hd::Motion m;
        m.jump.assign(32,10);m.rise.assign(32,0);
        m.rise[2]=6;m.rise[31]=-6;
        m.attacks={{9,{1,3}},{20,{3,1}},{30,{1,3}}};
        m.extra.airFrames.assign(32,22);m.extra.airFlags.assign(32,3);
        m.extra.airRise=m.rise;
        for(auto *hop:{&m.extra.shortHop,&m.extra.longHop}) {
            hop->rise.assign(39,0);hop->slide.assign(17,0);
            hop->rise[5]=4;hop->rise[27]=-4;
        }
        m.extra.shortFrames.assign(31,21);
        unsigned held=0;
        auto step=[&](unsigned keys,int count=1) {
            unsigned event=0;
            while(count--) {
                int dx=!!(keys&EP_RIGHT)-!!(keys&EP_LEFT);
                int dy=!!(keys&EP_DOWN)-!!(keys&EP_UP);
                event|=c.step(h,t,m,cam,dx,dy,keys,keys&~held);
                held=keys;
            }
            return event;
        };
        step(EP_UP,9);
        assert(h.y==1132-(heavy?5:6) && c.frame==(heavy?82:100));
        step(EP_DOWN,9);
        assert(h.y==1132 && c.ry==0);
        step(EP_RIGHT,4);step(0,2);step(EP_RIGHT,19);
        assert(c.running() && h.x==1184+(heavy?45:54));
        assert(step(EP_RIGHT|EP_JUMP)&EP_STAGE_RUN);
        assert(c.longHop);
        int from=h.x;
        step(0,5);assert(h.x==from);
        step(0,23);assert(h.x==from+92 && c.state==Control::Action::Slide);
        step(0,17);assert(!c.airborne() && h.z==0);
        step(EP_RIGHT,3);step(0);step(EP_RIGHT,5);
        assert(step(EP_RIGHT|EP_JUMP)&EP_STAGE_RUN);
        assert(!c.longHop);
        from=h.x;step(0,28);
        assert(h.x==from+69 && c.state==Control::Action::Slide);
        step(0,17);
        from=h.x;
        step(EP_RIGHT|EP_JUMP);step(EP_RIGHT,2);
        assert(h.x==from);
        step(EP_RIGHT|EP_HIT);
        assert(c.airStrike==0 && c.movingStrike && h.x==from);
        step(0);assert(c.frame==22 && c.active && h.x==from+2);
        step(0,28);assert(!c.airborne() && h.z==0);
        step(EP_HIT,3);assert(c.chain==1 && c.frame==20 && c.active);
        c.confirm(h);step(EP_HIT,c.hitStop+2);assert(c.chain==2 && c.frame==30);
        c.interrupt(h);
        h.x=1200;h.y=1120;
        put(1216,1120,307);
        c.move(h,t,8*256,0);assert(h.x==1200);
        put(1216,1120,306);
        c.move(h,t,8*256,0);assert(h.x==1208 && c.ground==306);
        put(1216,1120,300);
        c.ground=300;
        h.x=1744;h.y=1124;
        cam.x=1640;
        for(int i=0;i<71;i++)c.belts(h,t,cam);
        assert(c.beltAge[0]==71 && c.rx==0);
        c.belts(h,t,cam);assert(c.rx==128 && c.ry==128);
        c.belts(h,t,cam);assert(h.x==1745 && h.y==1125);
        cam.x=1112;
        // The touch recognizer supplies the run request. The pad's original
        // double-press window must not apply to an ordinary touch direction.
        for(unsigned dir:{EP_LEFT,EP_RIGHT}) {
            c=Control{};h={1460,1132,0,1,heavy,0,0,8,0};held=0;
            const unsigned walk=dir|EP_TOUCH_MOVE, fast=walk|EP_TOUCH_RUN;
            step(walk,3);step(0);step(walk,4);
            assert(!c.running());
            step(fast,17);
            assert(c.running() && !c.longJumpReady());
            step(fast);
            assert(c.longJumpReady());
            int before=h.x;
            step(walk);
            assert(!c.running() && !c.longJumpReady() && h.walk==1);
            assert(h.x==before+(dir==EP_RIGHT?1:-1));
            step(walk,10);
            assert(!c.running());
            // Same tick run release + jump from the touch slide.
            step(fast,18);
            assert(step(walk|EP_JUMP)&EP_STAGE_RUN);
            assert(c.longHop);
            step(walk,65);
            assert(!c.airborne() && !c.running() && h.walk);
            step(fast,8);
            assert(step(walk|EP_JUMP)&EP_STAGE_RUN);
            assert(!c.longHop);
            step(0,65);
            step(fast,17);assert(step(fast|EP_JUMP)&EP_STAGE_RUN);
            assert(!c.longHop && !c.longJumpReady());
            step(0,47);
            step(fast,18);assert(step(fast|EP_JUMP)&EP_STAGE_RUN);
            assert(c.longHop && !c.longJumpReady());
            step(0,47);step(fast,5);step(0);
            assert(!c.running());
            step(dir,6);step(0,5);step(dir);
            assert(!c.running());
        }
    }
    std::puts("PC walking, run taps, hold-to-run, release, slide-to-jump, 17-tick threshold, hops, air strikes, hit-confirm, support and belts OK");
}

static int inspectPNG(const uint8_t *png,int length,int,int,int,int,int,int,uint8_t *) {
    return length>=24 && png && png[0]==137 && png[1]=='P';
}

static void checkSwitches(Game &game,bool heavy,Bytes &buf) {
    auto &v=game.view;
    auto &h=v.hero;
    auto draw=[&]{assert(ep_stage_draw(&game,buf.data(),int(buf.size()),0));};
    auto drive=[&](int phase,int next,unsigned keys) {
        assert(v.cliffPhase==phase && !v.complete);
        for(int i=0;i<1200 && v.cliffPhase==phase && !v.complete;++i) {
            game.tick(keys);
            if(i%60==0)draw();
        }
        assert(v.cliffPhase==next && !v.complete);
    };
    auto jump=[&](int phase) {
        game.tick(0);
        assert(v.cliffPhase==phase);
        assert(game.tick(EP_JUMP)&EP_SOUND_JUMP);
        for(int i=0;i<35;++i)game.tick(EP_JUMP);
        assert(h.z==0 && v.cliffPhase==phase+1);
        for(int i=0;i<12;++i)game.tick(EP_JUMP);
        assert(!h.z && v.cliffPhase==phase+1);
        draw();
    };
    auto climb=[&] {
        for(int i=0;i<160 && !v.pillarJump;++i)game.tick(EP_UP);
        assert(v.cliffPhase==13 && h.x==922 && h.y==2272 && game.control.ground==300);
        auto leap=[&](int x,int y,int height,bool hold) {
            auto from=h;
            for(unsigned keys:{unsigned(EP_UP),unsigned(EP_RIGHT|EP_TOUCH_RUN),unsigned(EP_LEFT)}) {
                for(int i=0;i<30;++i)assert(!(game.tick(keys)&EP_SOUND_JUMP));
                assert(v.pillarJump==1 && !h.z && h.x==from.x && h.y==from.y);
            }
            assert(game.tick(EP_JUMP)&EP_SOUND_JUMP);
            for(int n=1;n<36;++n) {
                assert(v.pillarJump==2 && h.z>0 && !h.walk);
                if(n==18){assert(h.z>=50);draw();}
                unsigned keys=hold?(EP_UP|EP_JUMP|EP_TOUCH_RUN):0;
                assert(!(game.tick(keys)&EP_SOUND_JUMP));
            }
            assert(!h.z && h.x==x && h.y==y && game.control.ground==height);
            assert(game.floor.heightAt(x,y,game.layout)==height);
            if(hold)for(int i=0;i<48;++i) {
                assert(!(game.tick(EP_UP|EP_JUMP|EP_TOUCH_RUN)&EP_SOUND_JUMP));
                assert(v.pillarJump==1 && !h.z && h.x==x && h.y==y);
            }
            draw();
        };
        leap(948,2262,388,true);leap(990,2248,492,false);
        leap(1036,2243,540,true);leap(1036,2200,577,false);
        assert(!v.pillarJump);
        drive(13,14,EP_UP);
    };
    assert(h.heavy==int(heavy) && v.cliffPhase==13 && v.remaining==5);
    for(int i=0;i<18;++i)game.tick(EP_UP);
    auto at=h;
    for(int i=0;i<24;++i)game.tick(0);
    assert(h.x==at.x && h.y==at.y);
    climb();drive(14,15,EP_HIT);
    jump(15);jump(16);jump(17);
    drive(18,19,EP_HIT);drive(19,20,EP_UP);drive(20,21,EP_HIT);drive(21,22,EP_UP);
    assert(!v.remaining && v.defeated==5);
    jump(22);jump(23);jump(24);jump(25);
    drive(26,27,EP_UP);
    assert(!v.pressedMask && h.hp>0);
    auto visit=[&](int i) {
        auto goal=Game::plates[i];
        for(int j=0;j<220 && !(v.pressedMask&(1<<i));++j) {
            unsigned k=EP_TOUCH_MOVE;
            if(std::abs(h.x-goal.x)>2)k|=h.x<goal.x?EP_RIGHT:EP_LEFT;
            if(std::abs(h.y-goal.y)>2)k|=h.y<goal.y?EP_DOWN:EP_UP;
            game.tick(k);
        }
        assert(v.pressedMask&(1<<i));draw();
    };
    visit(0);
    for(int j=0;j<18;++j)game.tick(0);
    assert(v.pressedMask==1 && !v.complete);
    visit(1);visit(2);
    assert(v.pressedMask==7 && v.cliffPhase==28);
    for(int j=0;j<72;++j)game.tick(0);
    if(v.hasCave) {
        assert(v.cliffPhase==29 && !v.complete && v.pressedMask==7 && v.remaining==4);
        auto pass=[&] {
            drive(33,34,EP_UP);
            assert(h.x==524 && h.y==1562 && game.control.ground==764);
            for(int i=0;i<90;++i)game.tick(EP_UP|EP_TOUCH_RUN);
            assert(v.cliffPhase==34 && !h.z && h.y==1562);
            jump(34);drive(35,36,EP_UP);
            assert(h.x==532 && h.y==1304 && game.control.ground==785);
            for(int i=0;i<45;++i)game.tick(EP_UP);
            assert(v.cliffPhase==36 && h.y==1304);
            jump(36);assert(h.x==506 && h.y==1218 && game.control.ground==810);
            assert(v.rockHP==4);
            for(int i=0;i<50;++i)game.tick(EP_RIGHT|EP_TOUCH_MOVE);
            assert(h.x<=522 && v.rockHP==4 && v.cliffPhase==37);
            int hits=0;
            for(int i=0;i<360 && v.cliffPhase==37;++i) {
                if(game.tick(EP_HIT)&EP_SOUND_HIT)++hits;
                assert(v.rockHP==4-hits);
                if(!(i%10))draw();
            }
            assert(v.cliffPhase==38 && hits==4);
            for(int i=0;i<46;++i)game.tick(0);
            draw();
            int hp=h.hp;drive(38,39,EP_RIGHT|EP_TOUCH_MOVE);
            assert(h.hp==std::min(8,hp+2) && !v.rockHP);
            jump(39);
            for(auto &e:game.hardware)if(e.hp) {
                int y=game.project(e.x,e.y);
                assert(y==e.y+game.floor.base-game.floor.heightAt(e.x,e.y,game.layout));
                assert(y>v.cameraY && y<v.cameraY+200);
            }
        };
        drive(29,30,EP_RIGHT);
        assert(h.x==325 && !h.z);
        int beforeFall=h.hp;assert(beforeFall>1);jump(30);
        for(int i=0;i<160;++i)game.tick(0);
        assert(h.hp==beforeFall-1 && v.cliffPhase==30 && h.x==325 && !v.sinkTicks);
        jump(30);jump(31);jump(32);pass();
        drive(40,41,EP_HIT);assert(v.defeated==4 && !v.remaining);
        int carry=h.hp;
        for(int j=0;j<54;++j)game.tick(0);
        if(v.hasHeights) {
            assert(!v.complete && h.hp==carry && v.cliffPhase==42 && v.remaining==6);
            auto leap=[&](int phase,int x,int y,int ground) {
                assert(v.cliffPhase==phase && !h.z && !v.upperFlight);
                const auto from=h;
                for(int i=0;i<42;++i)game.tick(EP_UP|EP_RIGHT|EP_TOUCH_RUN);
                assert(h.x==from.x && h.y==from.y && !h.z);
                assert(game.tick(EP_JUMP)&EP_SOUND_JUMP);
                for(int i=0;i<50 && v.cliffPhase==phase;++i) {
                    assert(v.upperFlight && h.z>0 && !h.walk);
                    if(i%11==0)draw();
                    assert(!(game.tick(heavy?EP_JUMP:0)&EP_SOUND_JUMP));
                }
                assert(v.cliffPhase==phase+1 && !v.upperFlight && !h.z);
                assert(h.x==x && h.y==y && game.control.ground==ground);
                if(heavy && phase!=51)for(int i=0;i<14;++i) {
                    assert(!(game.tick(EP_JUMP)&EP_SOUND_JUMP));
                    assert(v.cliffPhase==phase+1 && !h.z);
                }
                draw();
            };
            drive(42,43,EP_RIGHT);
            leap(43,853,1180,785);drive(44,45,EP_UP);
            leap(45,895,1056,828);leap(46,881,1012,869);leap(47,812,1028,927);
            assert(h.hp==carry && h.heavy==int(heavy));
            drive(48,49,EP_LEFT);
            for(const auto &e:game.hardware)if(e.hp)assert(game.project(e.x,e.y)==e.y-627);
            drive(49,50,EP_HIT);assert(v.remaining==3 && !game.trail.peelTime);
            drive(50,51,EP_LEFT);leap(51,477,1126,927);
            drive(52,53,EP_HIT);assert(!v.remaining && !game.trail.peelTime);
            drive(53,54,EP_LEFT);leap(54,344,1032,970);leap(55,391,995,987);
            drive(56,57,EP_RIGHT);
            for(int j=0;j<54;++j)game.tick(0);
            assert(h.hp>0 && h.x==548 && h.y==1008);draw();
            if(v.hasEncounter) {
                assert(v.cliffPhase==58 && !v.complete && v.remaining==4 && h.heavy==int(heavy));
                int before=h.hp;
                drive(58,59,EP_RIGHT|EP_HIT);
                for(int i=0;i<100;++i)game.tick(EP_HIT|EP_RIGHT);
                assert(v.dialogue==1 && v.encounterLines==27 && h.x==584 && h.hp==before);
                for(int i=1;i<=v.encounterLines;++i) {
                    assert(v.dialogue==i && v.cliffPhase==59);
                    for(int j=0;j<36;++j)game.tick(0);
                    draw();game.tick(i%2?EP_JUMP:EP_HIT);
                }
                assert(!v.dialogue && v.cliffPhase==60);
                drive(60,61,0);
                assert(h.hp==before && v.remaining==4);
                drive(61,62,EP_HIT);
                assert(!v.remaining && h.hp>0);
                drive(62,63,EP_UP|EP_JUMP);
                for(int i=0;i<40;++i)game.tick(EP_UP|EP_JUMP);
                assert(!h.z && v.cliffPhase==63);
                leap(63,748,916,1042);
                drive(64,65,EP_UP);
                int hpAtGate=h.hp;
                for(int i=0;i<50;++i)game.tick(0);
                if(v.hasTunnel) {
                    assert(v.cliffPhase==66 && !v.complete && v.remaining==8 && h.hp==hpAtGate);
                    assert(h.heavy==int(heavy) && game.floor.cols==218);draw();
                    auto rock=[&](int p) {
                        assert(v.rockHP==4 && v.cliffPhase==p);
                        int x=Game::tunnelRock[(p-66)/3];
                        for(int i=0;i<400 && h.x<x-41;++i)game.tick(EP_RIGHT|EP_TOUCH_RUN);
                        assert(v.tunnelReach && h.x==x-41 && !v.complete);
                        for(int i=0;i<70;++i)game.tick(EP_RIGHT|(i?0:EP_JUMP));
                        assert(h.x==x-41 && v.rockHP==4 && !h.z);
                        drive(p,p+1,EP_HIT);
                        assert(!v.rockHP && !h.z);
                        for(int i=0;i<50;++i){draw();game.tick(0);}
                        assert(v.cliffPhase==p+2);
                    };
                    for(int p:{66,69,72}) {
                        rock(p);
                        drive(p+2,p+3,EP_HIT);
                        assert(v.defeated==Game::waveEnds[(p-66)/3] && h.hp>0);
                    }
                    int hp=h.hp;
                    drive(75,76,EP_RIGHT|EP_TOUCH_RUN);
                    assert(h.x>=1388 && game.trail.cell && h.hp==std::min(8,hp+2));
                    for(int i=0;i<54;++i)game.tick(0);
                    if(v.hasMachine) {
                        assert(!v.complete && v.remaining==3 && v.cliffPhase==77);
                        assert(h.hp==std::min(8,hp+2) && h.heavy==int(heavy));
                        drive(77,78,0);
                        for(int i=0;i<24;++i)game.tick(EP_HIT);
                        assert(v.dialogue==1 && v.encounterLines==7);
                        while(v.cliffPhase==78) {
                            draw();
                            for(int i=0;i<14;++i)game.tick(0);
                            game.tick(EP_JUMP);
                        }
                        assert(v.cliffPhase==79 && v.machineMask==7 && v.bossHP==72);
                        for(int i=0;i<1800 && !v.complete;++i)game.tick(0);
                        assert(v.complete==-1 && !h.hp);
                        ep_stage_start_machine(&game,heavy,1);
                        assert(v.cliffPhase==79 && h.hp==8 && !v.complete);
                        assert(game.tick(EP_SWAP)&EP_SOUND_SWAP);
                        assert(h.heavy!=int(heavy));
                        ep_stage_start_machine(&game,heavy,1);
                        // A correctly timed standing jump evades the same
                        // vertical pulse that damages an idle character.
                        for(int i=0;i<50;++i)game.tick(0);
                        assert(v.beamCue==1 && h.hp==8);
                        game.tick(EP_JUMP);
                        for(int i=0;i<42;++i)game.tick(0);
                        assert(!h.z && h.hp==8 && !h.hurt);
                        ep_stage_start_machine(&game,heavy,1);
                        int mask=7,beams=0;
                        for(int i=0;i<3200 && !v.complete;++i) {
                            unsigned keys=0;
                            if(v.cliffPhase==79) {
                                if(h.x<1625)keys=EP_RIGHT|EP_TOUCH_MOVE|EP_TOUCH_RUN;
                                else if(mask&1)keys=game.control.airborne()?(game.control.age==8?EP_HIT:0):(i%2?EP_JUMP:0);
                                else if(mask&2)keys=EP_HIT;
                                else if(h.y<227)keys=EP_DOWN;
                                else keys=EP_HIT;
                            }
                            auto event=game.tick(keys);
                            if(i%12==0)draw();
                            if(v.beamCue==2)beams|=game.machine.offset?2:1;
                            if(mask!=v.machineMask) {
                                assert((event&EP_STAGE_BREAK) && v.remaining==3-v.defeated);
                                mask=v.machineMask;
                                if(mask==4)assert(game.hardware[4].hp>0);
                                if(!mask)assert(event&EP_BOSS_CLEAR);
                            }
                            assert(v.bossHP==game.machine.hp[0]+game.machine.hp[1]+game.machine.hp[2]);
                        }
                        assert(v.complete==1 && !v.remaining && !v.bossHP && !mask && beams==3);draw();
                        std::puts("MAPBOSS3 machine: carry, alarms, KO, retry, swap, both beams, 3 fans and blast OK");
                    } else {
                        ep_stage_start_machine(&game,heavy,0);
                        assert(v.complete==1 && v.remaining==0);draw();
                    }
                    ep_stage_start_tunnel(&game,heavy,1);
                    assert(v.cliffPhase==72 && !v.complete && v.remaining==3 && h.hp==8);
                    rock(72);
                    for(int i=0;i<1800 && !v.complete;++i)game.tick(0);
                    assert(v.complete==-1 && !h.hp);
                    ep_stage_start_tunnel(&game,heavy,0);
                    assert(v.cliffPhase==66 && !v.complete && !game.trail.cell && h.hp==8);
                    assert(game.tick(EP_SWAP)&EP_SOUND_SWAP);
                    assert(h.heavy!=int(heavy));draw();
                    std::puts("MAPBOSS3 tunnel: carry, rock locks, 8 roaches, battery, gate, KO, swap and retry OK");
                } else {
                    ep_stage_start_tunnel(&game,heavy,0);
                    assert(v.complete==1 && h.x==760 && h.y==874);draw();
                }
                ep_stage_start_encounter(&game,heavy,0);
                assert(!v.complete && !v.dialogue && h.hp==8 && v.cliffPhase==58);
                drive(58,59,EP_RIGHT);
                ep_stage_start_encounter(&game,heavy,1);
                assert(!v.dialogue && h.hp==8 && v.cliffPhase==61 && h.heavy==int(heavy));
                h.x=638;h.y=1010;
                assert(game.tick(0)&EP_STAGE_DAMAGE);
                assert(h.hp==7 && !(game.tick(0)&EP_STAGE_DAMAGE));
                for(int i=0;i<2400 && !v.complete;++i)game.tick(0);
                assert(v.complete==-1);
                ep_stage_start_encounter(&game,heavy,1);
                assert(!v.complete && h.hp==8 && v.remaining==4 && !h.hurt);
                std::puts("MAP004 summit: single-player dialogue, guards, spikes, ledge jump, gate and retry OK");
            } else {
                ep_stage_start_encounter(&game,heavy,0);
                assert(v.complete==1 && v.defeated==6 && v.cliffPhase==57);
            }
            ep_stage_start_heights(&game,heavy,0);
            assert(v.cliffPhase==42 && h.hp==8 && h.x==564 && v.remaining==6 && !v.complete);
            drive(42,43,EP_RIGHT|EP_TOUCH_RUN);game.tick(EP_JUMP);
            assert(v.upperFlight);
            ep_stage_start_heights(&game,heavy,1);
            assert(v.cliffPhase==48 && h.x==812 && h.y==1028 && h.hp==8 && !v.upperFlight);
            drive(48,49,EP_LEFT);
            game.trail.peel={h.x,h.y};game.trail.peelTime=60;
            game.tick(0);
            assert(game.trail.slip && !game.trail.peelTime);
            for(int i=0;i<2600 && !v.complete;++i)game.tick(0);
            assert(v.complete==-1 && !h.hp);
            ep_stage_start_heights(&game,heavy,1);
            assert(!v.complete && !game.trail.slip && !game.trail.peelTime && v.remaining==6);
            std::puts("MAP004 upper gallery: 7 deliberate jumps, guard waves, peel, carry, KO and checkpoint OK");
        } else {
            assert(v.complete==1);draw();
            ep_stage_start_heights(&game,heavy,1);
            assert(v.complete==1 && v.cliffPhase==41);
        }
        ep_stage_start_cave(&game,heavy,0);
        assert(v.cliffPhase==29 && h.hp==8 && h.heavy==int(heavy) && v.pressedMask==7);
        drive(29,30,EP_RIGHT);
        jump(30);jump(31);
        h.hp=1;
        for(int i=0;i<170;++i)game.tick(0);
        assert(v.complete==-1 && !h.hp);
        ep_stage_start_cave(&game,heavy,1);
        assert(v.cliffPhase==34 && h.x==524 && h.y==1562 && !v.complete && v.rockHP==4);
        assert(v.pressedMask==7 && h.hp==8 && h.heavy==int(heavy));
        jump(34);drive(35,36,EP_UP);jump(36);drive(37,38,EP_HIT);
        drive(38,39,EP_RIGHT|EP_TOUCH_MOVE);jump(39);
        for(int i=0;i<2700 && !v.complete;++i)game.tick(0);
        assert(v.complete==-1 && !h.hp);
        std::puts("MAP004 eastern jumps, sinking, phone, rock, battery, guard projection, KO and retry OK");
    } else {
        assert(v.complete==1);draw();
        ep_stage_start_cave(&game,heavy,0);
        assert(v.complete==1 && v.cliffPhase==28);
    }
    ep_stage_start_switches(&game,heavy,1);
    assert(v.cliffPhase==27 && !v.complete && !v.pressedMask && h.hp==8);
    for(int j=0;j<300;++j)game.tick(0);
    assert(h.hp<8 && !v.pressedMask);
    for(int j=0;j<100 && !game.trail.repelled;++j)game.tick(EP_HIT);
    assert(game.trail.repelled);draw();
    ep_stage_start_switches(&game,heavy,1);
    visit(2);visit(1);visit(0);
    assert(v.pressedMask==7 && v.cliffPhase==28);
    ep_stage_start_switches(&game,heavy,1);
    for(int i=0;i<1500 && !v.complete;++i)game.tick(0);
    assert(v.complete==-1 && !h.hp);
    ep_stage_start_switches(&game,heavy,0);
    climb();drive(14,15,EP_HIT);jump(15);
    int hp=h.hp;
    for(int j=0;j<110;++j)game.tick(0);
    assert(v.sinkTicks>110 && game.control.ground<570 && h.hp==hp);
    for(int j=0;j<60;++j)game.tick(0);
    assert(v.cliffPhase==15 && h.hp==hp-1 && !v.sinkTicks && !v.complete);
    h.hp=1;jump(15);
    for(int j=0;j<170;++j)game.tick(0);
    assert(v.complete==-1);
    ep_stage_start_switches(&game,heavy,0);
    assert(!v.complete && h.hp==8 && v.cliffPhase==13 && !v.pressedMask);
    std::puts("MAP004 five sinking platforms, retry, three switches, ghost, room reset OK");
}

static void checkCliff(Game &game,bool heavy,Bytes &buf) {
    auto &v=game.view;
    auto &h=v.hero;
    assert(v.mapIndex==4 && v.cliffPhase==1 && v.remaining==6 && !v.complete);
    assert(h.heavy==int(heavy) && v.specialKey && v.rainKey && v.rainSecondKey);
    auto walk=[&](int x) {
        for(int i=0;i<250 && h.x<x;++i)game.tick(EP_RIGHT|EP_TOUCH_MOVE);
        assert(h.x>=x && !v.complete);
    };
    auto leap=[&](int next,int ground) {
        assert(game.tick(EP_JUMP)&EP_SOUND_JUMP);
        for(int i=0;i<60 && v.cliffPhase!=next;++i) {
            game.tick(EP_JUMP);
            if(i%10==0)assert(ep_stage_draw(&game,buf.data(),int(buf.size()),0));
        }
        assert(v.cliffPhase==next && h.z==0 && game.control.ground==ground);
        game.tick(0);
    };
    auto fight=[&](int count) {
        for(int i=0;i<1600 && !v.complete && v.defeated<count;++i) {
            game.tick(EP_HIT);
            if(i%17==0)assert(ep_stage_draw(&game,buf.data(),int(buf.size()),0));
        }
        assert(v.defeated==count && h.hp>0);
        for(int i=0;i<70;++i)game.tick(0);
    };
    for(int i=0;i<160;++i)game.tick(EP_RIGHT|EP_TOUCH_MOVE);
    assert(h.x==151 && v.cliffPhase==1);
    leap(3,532);fight(1);walk(306);
    leap(6,532);fight(2);walk(532);
    leap(12,564);
    for(int i=0;i<30;++i)game.tick(EP_UP);
    int start=h.x;
    for(int i=0;i<10;++i)game.tick(0);
    assert(start==h.x);
    for(int i=0;i<200 && v.cliffPhase==12;++i)game.tick(EP_RIGHT);
    assert(v.cliffPhase==8 && game.control.ground==596);
    fight(3);walk(786);
    leap(11,300);
    for(int i=0;i<1600 && v.cliffPhase==11 && !v.complete;++i)game.tick(EP_HIT);
    if(v.hasSwitches) {
        checkSwitches(game,heavy,buf);
    } else {
        ep_stage_start_switches(&game,heavy,0);
        assert(v.complete==1 && !v.remaining && v.defeated==6);
    }
    ep_stage_start_cliff(&game,heavy);
    walk(140);leap(3,532);
    for(int i=0;i<2500 && !v.complete;++i)game.tick(0);
    assert(v.complete==-1 && !h.hp);
    ep_stage_start_cliff(&game,heavy);
    assert(v.cliffPhase==1 && h.hp==8 && !v.complete && v.remaining==6);
    std::puts("MAP004 entry, both gaps, climb, drop, six guards and retry OK");
}

static void checkRain(Game &game,bool heavy,int hp,Bytes &buf) {
    auto &v=game.view;
    auto &h=v.hero;
    auto entry=[&](int expected) {
        assert(!v.complete && v.mapIndex==3 && !v.bossPhase && v.rainPhase==1);
        assert(h.hp==expected && h.heavy==heavy && h.x==(heavy?98:90) && h.y==1067);
        assert(v.specialKey && !v.defeated && v.remaining==11 && game.control.ground==516);
        assert(ep_stage_draw(&game,buf.data(),int(buf.size()),0));
    };
    entry(hp);
    auto walk=EP_RIGHT|EP_TOUCH_MOVE;
    for(int n=0;n<200 && h.x<204;++n)game.tick(walk);
    assert(h.x==204 && game.control.ground==500 && v.rainPhase==2);
    int phases=0;
    for(int n=0;n<1600 && v.rainPhase<5 && !v.complete;++n) {
        phases|=1<<v.rainPhase;
        game.tick(EP_HIT);
        if(n%33==0)assert(ep_stage_draw(&game,buf.data(),int(buf.size()),0));
    }
    assert(phases==28 && !v.complete && v.rainPhase==5 && v.defeated==11 && h.hp>0);
    int before=h.hp;
    for(int n=0;n<400 && !v.complete && v.rainPhase==5;++n)game.tick(walk);
    if(v.hasRainBelts) {
        assert(v.rainPhase==6 && v.specialKey && h.hp==before && h.heavy==heavy && v.remaining==2);
        auto ride=[&]() {
            assert(game.tick(EP_JUMP)&EP_SOUND_JUMP);
            for(int i=0;i<30;++i)game.tick(0);
            int x=h.x;
            for(int i=0;i<12;++i)game.tick(EP_LEFT);
            assert(h.x==x && x>448);
            for(int i=0;i<180 && v.rainPhase==7;++i)game.tick(walk);
            assert(v.rainPhase==8 && h.y==1024 && game.control.ground==556);
        };
        ride();
        for(int i=0;i<700 && v.rainPhase==8 && !v.complete;++i) {
            game.tick(EP_HIT);
            if(i%30==0)assert(ep_stage_draw(&game,buf.data(),int(buf.size()),0));
        }
        assert(v.rainPhase==9 && !v.remaining && h.hp>0);
        for(int i=0;i<170;++i)game.tick(EP_LEFT|EP_TOUCH_MOVE);
        assert(h.x<=510 && h.y<=995);
        game.tick(EP_JUMP);
        for(int i=0;i<500 && !v.complete;++i)game.tick(0);
        assert(v.rainPhase==11 && h.x==850 && h.y==920 && game.control.ground==740);
        if(v.hasRainGate) {
            assert(!v.complete && v.specialKey && v.remaining==7 && h.heavy==heavy);
            auto fight=[&](int phase) {
                for(int i=0;i<1200 && v.rainPhase==phase && !v.complete;++i) {
                    game.tick(EP_HIT);
                    if(i%25==0)assert(ep_stage_draw(&game,buf.data(),int(buf.size()),0));
                }
                assert(!v.complete && v.rainPhase==phase+1 && h.hp>0);
            };
            fight(11);
            for(int i=0;i<240 && v.rainPhase==12;++i)game.tick(walk);
            assert(v.rainPhase==13 && v.remaining==6 && game.control.ground<740);
            fight(13);fight(14);
            for(int i=0;i<330 && h.x<1120;++i)game.tick(walk);
            assert(h.x==1120 && !v.remaining && !v.complete && game.control.ground==780);
            for(int i=0;i<55 && v.rainPhase==15;++i)game.tick(EP_UP);
            assert(v.rainPhase==16 && v.defeated==20 && v.specialKey);
            if(v.hasRainKey) {
                assert(!v.complete && h.heavy==heavy && v.remaining==10);
                auto jumpTo=[&](int phase) {
                    assert(game.tick(EP_JUMP)&EP_SOUND_JUMP);
                    for(int i=1;i<32;++i)game.tick(0);
                    assert(v.rainPhase==phase && !h.z);
                    assert(ep_stage_draw(&game,buf.data(),int(buf.size()),0));
                };
                auto approach=[&] {
                    for(int i=0;i<120 && h.x<1180;++i)game.tick(walk);
                    jumpTo(18);
                    for(int i=0;i<120 && v.rainPhase==18;++i)game.tick(walk);
                    assert(v.rainPhase==19);
                };
                approach();
                fight(19);fight(20);
                assert(v.defeated==30 && !v.remaining && !v.rainKey);
                for(int i=0;i<45;++i)game.tick(0);
                for(int i=0;i<250 && h.x<1380;++i)game.tick(walk);
                jumpTo(23);jumpTo(25);
                for(int i=1;i<=54;++i) {
                    unsigned ev=game.tick(0);
                    assert(bool(ev&EP_SOUND_PICK)==(i==44));
                    assert(ep_stage_draw(&game,buf.data(),int(buf.size()),0));
                }
                assert(v.rainPhase==26 && !game.pickupTarget());
                for(int i=0;i<60 && h.x<1467;++i)game.tick(walk);
                assert(game.pickupTarget()==8);
                game.tick(EP_HIT);
                for(int i=1;i<35;++i)game.tick(0);
                assert(v.rainPhase==27 && v.rainKey && v.specialKey);
                if(v.hasRainLower) {
                    auto lower=[&](bool skip) {
                        assert(!v.complete && !v.rainSecondKey && h.heavy==heavy);
                        auto left=[&](int x) {
                            for(int i=0;i<220 && h.x>x;++i)game.tick(EP_LEFT|EP_TOUCH_MOVE);
                            assert(h.x<=x);
                        };
                        int hp=h.hp;
                        left(1435);jumpTo(29);jumpTo(31);
                        left(1240);jumpTo(33);jumpTo(35);
                        left(1120);
                        assert(game.tick(EP_JUMP)&EP_SOUND_JUMP);
                        for(int i=1;i<56;++i) {
                            game.tick(EP_JUMP);
                            assert(ep_stage_draw(&game,buf.data(),int(buf.size()),0));
                        }
                        assert(v.rainPhase==37 && !v.pickupTarget && game.control.ground==407);
                        for(int i=0;i<108 && v.rainPhase==37;++i) {
                            game.tick(skip && i==16?EP_HIT:0);
                            assert(ep_stage_draw(&game,buf.data(),int(buf.size()),0));
                            if(skip && i==16)assert(v.rainPhase==38);
                        }
                        assert(v.rainPhase==38 && !v.picking && !v.rainSecondKey);
                        left(1091);
                        assert(v.pickupTarget==9);
                        game.tick(EP_HIT);
                        for(int i=1;i<35;++i) {
                            assert(!v.complete && bool(v.rainSecondKey)==(i>=15));
                            game.tick(0);
                        }
                        assert(v.rainPhase==39 && v.complete==!v.hasRainEast && v.rainSecondKey);
                        assert(h.hp==hp && h.heavy==heavy && v.rainKey && v.specialKey);
                        assert(ep_stage_draw(&game,buf.data(),int(buf.size()),0));
                    };
                    lower(false);
                    ep_stage_start_rain_lower(&game,heavy);
                    assert(h.hp==8 && v.rainPhase==27 && v.rainKey && !v.rainSecondKey);
                    lower(true);
                    std::puts("MAP003 lower route, event, skip, two disks and restart OK");
                    if(v.hasRainEast) {
                        auto across=[&]() {
                            assert(!v.complete && v.rainPhase==39 && v.rainKey && v.rainSecondKey && v.specialKey);
                            assert(h.heavy==heavy && h.x==1091 && v.remaining==8);
                            int hp=h.hp;
                            for(int i=0;i<120 && h.x<1145;++i)game.tick(walk);
                            jumpTo(41);
                            for(int i=0;i<15;++i)game.tick(EP_LEFT);
                            assert(h.x==1172);
                            for(int i=0;i<45;++i)game.tick(walk);
                            assert(h.x==1242);
                            jumpTo(43);
                            for(int i=0;i<120;++i)game.tick(EP_JUMP);
                            assert(v.rainPhase==43 && h.x==1434);
                            game.tick(0);
                            assert(game.tick(EP_JUMP)&EP_SOUND_JUMP);
                            for(int i=1;i<42;++i) {
                                game.tick(0);
                                assert(ep_stage_draw(&game,buf.data(),int(buf.size()),0));
                            }
                            assert(v.rainPhase==45 && h.x==1570 && game.control.ground==412 && hp==h.hp);
                        };
                        across();
                        fight(45);
                        for(int i=0;i<460 && v.rainPhase==46;++i)game.tick(walk);
                        assert(v.rainPhase==47 && v.remaining==7);
                        fight(47);fight(48);
                        for(int i=0;i<460 && v.rainPhase!=50 && !v.complete;++i)game.tick(walk);
                        assert(v.rainPhase==50 && v.complete==!v.hasSummit && v.defeated==38);
                        if(v.hasSummit) {
                            auto climb=[&] {
                                assert(v.rainPhase==50 && v.remaining==9 && h.x==2104 && h.y==1090);
                                assert(h.heavy==heavy && v.rainKey && v.rainSecondKey && v.specialKey);
                                int hp=h.hp;
                                for(int i=0;i<88;++i)game.tick(EP_UP);
                                auto stop=h;
                                for(int i=0;i<12;++i)game.tick(0);
                                assert(h.x==stop.x && h.y==stop.y);
                                for(int i=0;i<400 && v.rainPhase==50;++i) {
                                    game.tick(EP_UP);
                                    int ground=game.floor.heightAt(h.x,h.y,game.layout);
                                    assert(ground>=428 && ground<=508 && game.control.ground==ground);
                                    if(i%18==0)assert(ep_stage_draw(&game,buf.data(),int(buf.size()),0));
                                }
                                assert(v.rainPhase==51 && h.hp==hp && h.x==2000 && h.y==938);
                            };
                            climb();
                            fight(51);fight(52);
                            assert(v.remaining==2);
                            for(int i=0;i<200 && h.x<2106;++i)game.tick(walk);
                            jumpTo(55);
                            assert(game.control.ground==572);
                            fight(55);
                            for(int i=0;i<150 && h.x<2220;++i)game.tick(walk);
                            assert(game.tick(EP_JUMP)&EP_SOUND_JUMP);
                            for(int n=1;n<32;++n)game.tick(EP_JUMP);
                            for(int i=0;i<44;++i)game.tick(EP_JUMP);
                            assert(v.rainPhase==58 && game.control.ground==612);
                            game.tick(0);jumpTo(60);
                            assert(game.control.ground==644);
                            game.tick(0);jumpTo(62);
                            assert(game.control.ground==668);
                            for(int n=0;n<160;++n)game.tick(walk);
                            assert(!v.complete && h.x==2424 && game.control.ground==684);
                            int carry=h.hp;
                            game.tick(EP_UP);
                            if(v.hasCliff) {
                                assert(h.hp==carry);
                                checkCliff(game,heavy,buf);
                            } else {
                                ep_stage_start_cliff(&game,heavy);
                                assert(v.complete==1 && v.rainPhase==63 && !v.remaining && v.defeated==47);
                            }
                            assert(ep_stage_draw(&game,buf.data(),int(buf.size()),0));
                            ep_stage_start_summit(&game,heavy);
                            climb();
                            for(int i=0;i<2400 && !v.complete;++i)game.tick(0);
                            assert(v.complete<0 && !h.hp);
                            ep_stage_start_summit(&game,heavy);
                            assert(v.rainPhase==50 && !v.complete && h.hp==8 && v.remaining==9);
                            std::puts("MAP003 summit climb, bridge, 9 guards, three jumps, exit and retry OK");
                        } else {
                            assert(!v.remaining);
                            ep_stage_start_summit(&game,heavy);
                            assert(v.complete==1 && v.rainPhase==50);
                        }
                        assert(h.hp>0 && v.rainKey && v.rainSecondKey && v.specialKey);
                        assert(ep_stage_draw(&game,buf.data(),int(buf.size()),0));
                        ep_stage_start_rain_east(&game,heavy);
                        across();
                        for(int i=0;i<2000 && !v.complete;++i)game.tick(0);
                        assert(v.complete<0 && !h.hp);
                        ep_stage_start_rain_east(&game,heavy);
                        assert(v.rainPhase==39 && !v.complete && v.rainKey && v.rainSecondKey && h.hp==8);
                        std::puts("MAP003 twin belts, motor, nuts, bolts, stairs, KO and retry OK");
                    } else {
                        ep_stage_start_rain_east(&game,heavy);
                        assert(v.complete==1 && v.rainPhase==39);
                    }
                } else {
                    ep_stage_start_rain_lower(&game,heavy);
                    assert(v.rainPhase==27 && v.complete==1 && !v.rainSecondKey);
                }
                ep_stage_start_rain_key(&game,heavy);
                assert(v.rainPhase==16 && !v.complete && !v.rainKey && h.hp==8 && h.heavy==heavy);
                approach();
                for(int i=0;i<2200 && !v.complete;++i)game.tick(0);
                assert(v.complete<0 && !h.hp);
                ep_stage_start_rain_key(&game,heavy);
                assert(v.rainPhase==16 && h.hp==8 && v.specialKey && v.remaining==10);
                std::puts("MAP003 east ledge, 10 bolts, condenser, first disk, KO and retry OK");
            } else {
                ep_stage_start_rain_key(&game,heavy);
                assert(v.rainPhase==16 && v.complete==1);
            }
            assert(ep_stage_draw(&game,buf.data(),int(buf.size()),0));
            ep_stage_start_rain_gate(&game,heavy);
            assert(v.rainPhase==11 && h.heavy==heavy && h.hp==8 && v.remaining==7);
            for(int i=0;i<2100 && !v.complete;++i)game.tick(0);
            assert(v.complete<0 && !h.hp);
            ep_stage_start_rain_gate(&game,heavy);
            assert(!v.complete && v.rainPhase==11 && h.hp==8 && v.specialKey);
            std::puts("MAP003 upper stairs, 2 nuts, 5 bolts, gate, KO and retry OK");
        } else {
            ep_stage_start_rain_gate(&game,heavy);
            assert(v.complete==1 && v.rainPhase==11);
        }
        assert(ep_stage_draw(&game,buf.data(),int(buf.size()),0));
        ep_stage_start_belts(&game,heavy);
        assert(h.hp==8 && h.heavy==heavy && v.specialKey && v.rainPhase==6 && v.remaining==2);
        ride();
        for(int i=0;i<2500 && !v.complete;++i)game.tick(0);
        assert(v.complete<0 && !h.hp);
        ep_stage_start_belts(&game,heavy);
        assert(!v.complete && h.hp==8 && h.x==428 && v.rainPhase==6);
        std::puts("MAP003 belts, brake, Trans1 pair, landing, KO and shortcut OK");
    } else {
        ep_stage_start_belts(&game,heavy);
        assert(v.complete==1 && h.x>=428 && h.y<=1063 && !v.remaining);
    }
    assert(ep_stage_draw(&game,buf.data(),int(buf.size()),0));
    ep_stage_start_map3(&game,heavy);entry(8);
    for(int n=0;n<180;++n)game.tick(walk|EP_TOUCH_RUN);
    assert(v.rainPhase==2 && h.x<=310);
    for(int n=0;n<2400 && !v.complete;++n)game.tick(0);
    assert(v.complete<0 && !h.hp);
    ep_stage_start_map3(&game,heavy);entry(8);
    ep_stage_reset(&game);assert(!v.mapIndex && !v.rainPhase && v.hasMap3);
    std::printf("MAP003 %s HP %d, 10 bolts, nut, conveyor, KO, retry and reset OK\n",heavy?"Max":"Min",hp);
}

static void checkRoute(Game &game,const char *root) {
    char error[512]={};
    assert(ep_stage_has_hd(root));
    if(!ep_stage_attach_hd(&game,root,inspectPNG,error,sizeof(error))) {
        std::cerr<<error<<std::endl;
        std::abort();
    }
    assert(game.view.pcMotion);
    assert(bool(game.view.stageEnemies)==game.pack->stageEnemies);
    if(game.view.stageEnemies) {
        const auto &p=game.layout.patterns;
        for(int i=0;i<42;++i)assert(p.trans[i].live==(i>=15 && i<=25));
        for(int i=0;i<16;++i)assert(p.stander[i].live==(i>=2 && i<=7));
        assert(game.pack->cast[3].images.size()==44 && game.pack->cast[4].images.size()==49);
    }
    const std::pair<int,unsigned> route[]={
        {100,EP_RIGHT},{1,EP_RIGHT|EP_JUMP},{42,EP_RIGHT},{62,EP_HIT},{90,EP_RIGHT},{130,EP_HIT},
        {255,EP_RIGHT},{1,EP_RIGHT|EP_JUMP},{96,EP_RIGHT},{120,EP_HIT},{1000,EP_RIGHT},
        {2,0},{4,EP_RIGHT},{3,0},{30,EP_RIGHT},{1,EP_RIGHT|EP_JUMP},{134,EP_RIGHT},
        {60,EP_UP},{1,EP_UP|EP_JUMP},{47,EP_UP},{1,EP_UP|EP_JUMP},{60,EP_UP},{224,EP_HIT},
        {75,EP_UP},{1,EP_UP|EP_JUMP},{41,EP_UP},{135,EP_HIT},{20,EP_UP},{1,EP_UP|EP_JUMP},
        {90,EP_UP},{75,EP_RIGHT},{1,EP_RIGHT|EP_JUMP},{90,EP_RIGHT},{1,EP_RIGHT|EP_JUMP},
        {155,EP_RIGHT},{80,EP_UP}
    };
    for(bool swap:{false,true}) {
        game.reset();
        assert(!game.view.eastOpen);
        int openings=0;
        game.tick(swap?EP_SWAP:0);
        for(auto [n,keys]:route)for(int i=0;i<n;++i){
            if(game.tick(keys)&EP_STAGE_STAIRS) {
                ++openings;
                assert(game.view.hero.x>=2751 && !game.control.airborne());
                assert(game.terrain(3180).height(2798,1092)==339);
            }
            assert(game.pack->cast[swap].frames.count(game.heroFrame()));
            for(auto &e:game.units) {
                if(e.type==Kind::Disc)assert(game.pack->cast[2].frames.count(e.disc.frame));
                if(game.guardArt(e.type))assert(game.pack->cast[e.guard.stander?4:3].frames.count(e.guard.frame));
            }
        }
        assert(game.view.remaining==0 && game.view.hero.hp>0);
        if(game.view.hasNext)assert(game.view.passage==1 && !game.view.complete);
        else assert(game.view.complete==1);
        assert(openings==1 && game.view.eastOpen);
        std::cout<<"MAP000 HD "<<(swap?"Max":"Min")<<" gate at "<<game.view.tick<<" ticks, hp "<<game.view.hero.hp<<std::endl;
        if(game.view.hasNext) {
            const int hp=game.view.hero.hp,runs=game.view.runs;
            int arrivals=0,lifts=0;
            auto step=[&](int ticks,unsigned keys) {
                while(ticks--) {
                    auto events=game.tick(keys);
                    arrivals+=!!(events&EP_STAGE_ARRIVE);
                    lifts+=!!(events&EP_STAGE_LIFT);
                    assert(game.pack->cast[swap].frames.count(game.heroFrame()));
                }
            };
            step(204-game.passAge+34,EP_TOUCH_MOVE|EP_TOUCH_RUN|EP_SWAP);
            assert(arrivals==1 && game.view.mapIndex==1 && !game.view.passage);
            assert(game.view.hero.hp==hp && game.view.hero.heavy==swap && !game.view.eastOpen);
            assert(game.view.runs==runs && !game.view.running && game.view.enemies==1);
            assert(game.view.hero.x==(swap?48:73) && game.view.hero.y==(swap?1129:1122));
            assert(game.view.cameraX==0 && game.view.cameraY==1000 && game.view.backY==18);
            assert(game.units.size()==1 && game.units[0].x==246 && game.units[0].y==1138);
            constexpr unsigned right=EP_RIGHT|EP_TOUCH_MOVE;
            step(88,right);step(1,right|EP_JUMP);step(77,right);step(100,EP_HIT);
            assert(!game.view.remaining && !game.view.complete);
            step(185,right);step(50,EP_DOWN);
            assert(game.view.keyPhase==2);
            step(105,EP_LEFT|EP_TOUCH_MOVE);
            assert(game.view.keyPhase==3);
            step(183,right);step(95,EP_UP);step(1,EP_UP|EP_JUMP);step(65,EP_UP);
            assert(lifts==1 && game.view.liftHeight>=364 && game.view.keyPhase==4);
            step(1,EP_UP|EP_JUMP);step(43,EP_UP);
            assert(!game.view.complete && game.control.ground==404 && game.view.upper==1);
            assert(game.view.enemies==4 && game.view.remaining==3 && game.units.size()==3);
            constexpr unsigned left=EP_LEFT|EP_TOUCH_MOVE,upJump=EP_UP|EP_JUMP;
            step(65,EP_UP);step(145,left);step(100,EP_HIT);
            assert(game.view.upper==2 && game.view.remaining==1);
            step(55,left);step(52,EP_UP);
            step(1,upJump);step(130,EP_UP);step(1,upJump);step(102,EP_UP);
            step(98,left);step(125,EP_HIT);
            assert(game.view.upper==3 && !game.view.remaining && !game.view.complete);
            step(90,EP_UP);step(1,upJump);step(130,EP_UP);
            step(170,right|EP_TOUCH_RUN);
            assert(game.view.guide==EP_GUIDE_DOWN);
            step(27,EP_DOWN);
            assert(game.view.guide==EP_GUIDE_STEP && !game.view.running);
            step(1,right|EP_JUMP);step(68,right);step(1,right|EP_JUMP);step(50,right);
            step(80,EP_UP);step(1,upJump);step(60,EP_UP);step(1,upJump);step(80,EP_UP);
            step(230,right);step(80,EP_UP);
            if(!game.view.hasNorth) {
                assert(game.view.complete==1 && game.view.hero.hp>0 && game.view.defeated==4);
                assert(game.northEntry(game.camera) && game.control.ground>=580);
            } else {
                assert(!game.view.complete && game.view.hero.hp>0 && game.view.north==1);
                assert(game.view.enemies==16 && game.view.defeated==0);
                ep_stage_start_north(&game,swap);
                assert(game.view.hero.heavy==swap && game.view.hero.hp==8 && game.units.empty());
                step(32,EP_DOWN);
                assert(game.units.size()==1 && game.units[0].diod.id==0);
                step(690,EP_HIT);
                assert(game.view.north==2 && game.view.defeated==16 && !game.view.complete);
                assert(game.battle.spawned==65535 && game.view.hero.hp>0);
                step(32,0);step(124,left);step(55,EP_UP);
                step(1,upJump);step(50,EP_UP);
                assert(!game.view.complete && game.control.ground==619);
                step(1,left|EP_JUMP);step(48,left);step(35,EP_UP);
                assert(!game.view.complete && game.view.north==3 && game.control.ground==644);
                auto west=[&]() {
                    int hp=game.view.hero.hp;
                    auto &h=game.view.hero;
                    auto until=[&](unsigned keys,auto done) {
                        for(int i=0;i<950 && !done();++i)step(1,keys);
                        assert(done());
                    };
                    until(EP_DOWN,[&]{return h.y>=722;});
                    until(left,[&]{return h.x<=750;});
                    until(EP_DOWN,[&]{return h.y>=790;});
                    until(left,[&]{return h.x<=172;});
                    assert(game.control.ground==508 && game.view.guide==EP_GUIDE_BOARD);
                    step(88,EP_UP);step(1,upJump);step(65,EP_UP);
                    assert(game.view.north==4 && game.view.guide==EP_GUIDE_RIDE);
                    // Ride two entire cycles before jumping. No drift or loss of support.
                    for(int i=0;i<156;i++) {
                        step(1,EP_UP);
                        assert(game.control.ground==game.view.liftHeight);
                        assert(game.control.ground>=533 && game.control.ground<=572);
                    }
                    step(1,upJump);step(60,EP_UP);
                    assert(game.view.north==5 && game.control.ground==597);
                    step(95,left);
                    if(game.view.hasThird) {
                        assert(game.view.passage==3 && !game.view.complete);
                        step(220,0);
                        assert(game.view.mapIndex==2 && !game.view.passage && game.units.size()==(game.view.hasCrossing?2u:0u));
                        assert(game.view.hero.hp==hp && game.view.hero.heavy==swap);
                        assert(game.view.gateX==102 && game.view.mapHeight==1424);
                        step(180,right);step(1,right|EP_JUMP);step(160,right);
                        if(game.view.hasCrossing) {
                            assert(game.control.ground==343 && h.x>260 && h.x<500);
                            assert(!game.view.complete && game.view.crossing==1 && game.view.enemies==2);
                            return;
                        }
                        assert(game.control.ground==343 && h.x>=334);
                    } else assert(game.view.mapIndex==1 && game.view.north==5);
                    assert(game.view.complete==1 && !game.tick(EP_SWAP));
                };
                west();
                ep_stage_start_return(&game,swap);
                assert(game.view.north==3 && game.view.hero.hp==8 && game.view.gateX==30);
                assert(game.floor.heightAt(172,744,game.layout)==533);
                west();
                if(game.view.hasCrossing) {
                    ep_stage_start_crossing(&game,swap,0);
                    assert(game.view.crossing==1 && game.view.hero.hp==8 && game.view.hero.heavy==swap);
                    assert(game.units.size()==2 && game.units[0].x==426 && game.units[1].x==342);
                    step(510,EP_HIT);step(32,0);
                    assert(game.view.crossing==2 && game.view.defeated==2 && !game.view.complete);
                    step(200,right);
                    int edge=game.view.hero.x;
                    step(1,right|EP_JUMP);step(90,right);
                    assert(game.view.hero.x==edge && game.view.crossing==2 && game.control.ground==343);
                    step(85,left);step(10,0);
                    step(85,right|EP_TOUCH_RUN);step(1,right|EP_JUMP);step(75,right);
                    assert(game.view.crossing==3 && game.control.ground==332);
                    step(49,right);
                    assert(game.view.crossing==4 && game.view.enemies==5);
                    step(650,EP_HIT);
                    assert(game.view.complete==!game.view.hasSaws && game.view.crossing==5 && game.view.defeated==5);
                    ep_stage_start_crossing(&game,swap,1);
                    assert(game.view.crossing==3 && game.view.hero.hp==8 && game.view.defeated==2);
                    step(105,right);step(650,EP_HIT);
                    assert(game.view.complete==!game.view.hasSaws && game.view.defeated==5);
                    if(game.view.hasSaws) {
                        auto &v=game.view;
                        auto &h=v.hero;
                        ep_stage_start_rewards(&game,swap);
                        assert(v.drops==3 && !v.mines && h.heavy==swap && h.hp==8);
                        assert(!v.pickupTarget);
                        step(1,EP_HIT);
                        assert(h.punch && !v.picking && v.drops==3);
                        ep_stage_start_rewards(&game,swap);
                        step(120,right);
                        assert(v.drops==3 && !v.mines); // passing does not consume
                        ep_stage_start_rewards(&game,swap);
                        h.x=695;
                        step(1,0);
                        assert(v.pickupTarget==2);
                        step(1,EP_HIT);step(34,0);
                        assert(v.mines==1 && v.drops==1 && v.pickupTarget==1);
                        step(1,EP_HIT);step(34,0);
                        assert(h.hp==8 && !v.healed && v.pickupNotice && !v.drops);
                        ep_stage_start_rewards(&game,swap);
                        h.hp=5;h.x=682;
                        step(1,0);
                        assert(v.pickupTarget==1);
                        step(45,EP_HIT);
                        assert(!h.punch && h.hp==8 && v.healed==3 && v.drops==2 && !v.mines);
                        step(1,0);
                        assert(v.pickupTarget==2);
                        step(1,EP_HIT);step(34,0);
                        step(120,right);
                        assert(v.mines==1 && !v.drops && h.hp==8);
                        step(80,EP_UP);step(1,upJump);step(35,0);
                        assert(v.crossing==6 && game.control.ground==407 && !v.complete);
                        step(90,right|EP_TOUCH_RUN);step(117,right);
                        assert(v.crossing==7 && v.enemies==8 && game.units.size()==3);
                        step(1,EP_DOWN|EP_HIT);
                        assert(v.planted && !v.mines);
                        for(int tick=0;tick<1800 && !v.complete && v.crossing==7;tick++) {
                            unsigned keys=EP_TOUCH_MOVE;
                            int best=10000;
                            for(auto &e:game.units)if(e.hp) {
                                int dx=e.x-h.x,dy=e.y-h.y;
                                int score=std::abs(dx)+2*std::abs(dy);
                                if(score>=best)continue;
                                best=score;
                                if(std::abs(dy)>6)keys=EP_TOUCH_MOVE|(dy>0?EP_DOWN:EP_UP);
                                else if(std::abs(dx)>42)keys=EP_TOUCH_MOVE|(dx>0?EP_RIGHT:EP_LEFT);
                                else keys=EP_TOUCH_MOVE|EP_HIT;
                            }
                            step(1,keys);
                        }
                        assert(v.complete==!v.hasIsland && v.crossing==8 && v.defeated==8 && h.hp>0);
                        if(v.hasIsland) {
                            int hp=h.hp;
                            // Continue from the actual last enemy, then replay via the shortcut.
                            for(int pass=0;pass<2;++pass) {
                                if(pass) {
                                    ep_stage_start_island(&game,swap);
                                    assert(h.hp==8 && h.heavy==swap && v.crossing==8 && !v.dialogue);
                                    h.x=1226;h.y=1304;
                                    step(1,EP_JUMP);step(25,right);step(20,0);
                                    assert(!h.z && h.x==1226 && !v.complete);
                                }
                                for(int n=0;n<220 && (h.y<1296 || h.y>1311);++n)
                                    step(1,h.y<1296?EP_DOWN:EP_UP);
                                assert(h.y>=1296 && h.y<=1311);
                                step(155,right);assert(h.x>=1256 && h.x<1280);
                                step(1,right|EP_JUMP);step(98,right);
                                assert(h.x>=1344 && h.x<1380 && !h.z);
                                step(1,right|EP_JUMP);step(160,right);
                                assert(v.crossing==10 && v.dialogue==1 && h.x==1503 && h.y==1340);
                                assert(2*v.backX+EP_HD_W<=game.pack->entrySky.w);
                                assert(h.hp==(pass?8:hp) && h.heavy==swap && v.defeated==8);
                                step(90,EP_RIGHT|EP_SWAP);
                                for(int page=1;page<=6;++page) {
                                    step(35,0);
                                    assert(v.dialogue==page && !v.complete && h.heavy==swap);
                                    assert(game.pack->talk.frames.count(game.bubbleFrame()));
                                    step(40,page%2?EP_HIT:EP_JUMP);
                                }
                                assert(v.complete==!v.hasTrade && v.crossing==11 && !v.dialogue && !h.punch);
                                if(v.hasTrade) {
                                    int hpBefore=h.hp;
                                    step(12,0);
                                    for(int n=0;n<100 && h.y>1304;n++)step(1,EP_UP);
                                    step(130,EP_LEFT|EP_TOUCH_MOVE);
                                    assert(h.x>=1392 && h.x<1420);
                                    for(int i=0;i<2;++i) {
                                        step(1,EP_LEFT|EP_JUMP|EP_TOUCH_MOVE);
                                        step(100,EP_LEFT|EP_TOUCH_MOVE);
                                    }
                                    if(v.hasWestRoute) {
                                        assert(v.crossing==20 && !v.tradeAction && h.hp==hpBefore);
                                        for(int n=0;n<100 && h.y>1273;++n)step(1,EP_UP);
                                        step(230,EP_LEFT|EP_TOUCH_MOVE|EP_TOUCH_RUN);
                                        step(16,0);
                                        assert(h.x<=780 && h.hp>0);
                                        step(38,EP_JUMP);step(18,0);
                                        assert(v.crossing==21 && v.enemies==10 && game.units.size()==2);
                                        step(110,EP_HIT);step(52,EP_LEFT|EP_TOUCH_MOVE);
                                        step(45,EP_UP);step(145,EP_HIT);step(20,0);
                                        assert(v.crossing==22 && v.westEnergy && !v.picking);
                                        step(49,EP_DOWN);step(53,right);
                                        assert(v.pickupTarget==5);
                                        int before=h.hp;
                                        step(42,EP_HIT);step(20,0);
                                        assert(h.hp==std::min(8,before+2) && !v.westEnergy);
                                        for(int stage=23;stage<=28;++stage) {
                                            step(49,EP_JUMP);step(2,0);
                                            assert(v.crossing==stage && !h.z && !game.control.airborne());
                                        }
                                        assert(h.x==998 && h.y==1116 && game.control.ground==572);
                                        step(126,right);assert(v.bridgeAge>33 && h.z<0);
                                        step(20,0);assert(h.x==998 && !v.bridgeAge && !h.z);
                                        step(64,right|EP_TOUCH_RUN);step(32,0);
                                        assert(v.crossing==29 && v.enemies==11);
                                        step(20,EP_UP);step(210,EP_HIT);step(20,0);
                                        assert(v.crossing==30 && v.defeated==11 && h.hp>0);
                                        hpBefore=h.hp;
                                        std::puts("MAP002 west return, discs, battery, steps, collapse, run and guard OK");
                                    }
                                    auto jumpTo=[&](int phase,int z) {
                                        assert(v.routeJump && !v.tradeAction);
                                        step(48,EP_JUMP);
                                        assert(v.crossing==phase && !h.z && game.control.ground==z);
                                        step(1,0);
                                    };
                                    if(v.hasUpperRoute) {
                                        assert(!v.tradeAction && !v.candy && !v.complete);
                                        jumpTo(31,605);jumpTo(32,629);jumpTo(33,645);jumpTo(34,691);
                                        assert(game.units.size()==2 && v.enemies==13 && v.defeated==11);
                                        step(92,EP_LEFT|EP_TOUCH_MOVE);step(280,EP_HIT);step(20,0);
                                        assert(v.crossing==35 && v.defeated==13 && h.hp>0);
                                        assert(!v.routeJump && !v.candy && h.heavy==swap);
                                        hpBefore=h.hp;
                                        step(84,EP_LEFT|EP_TOUCH_MOVE);step(18,0);
                                        jumpTo(12,763);
                                        std::puts("Upper shelf, landing heights, two guards and candy approach OK");
                                    } else {
                                        assert(v.tradeAction==1 && !v.candy && !v.complete);
                                        step(45,EP_HIT);
                                        assert(v.crossing==12 && game.control.ground==691 && !v.candy);
                                        step(1,0);
                                    }
                                    for(int z:{763,837}) {
                                        if(v.hasUpperRoute && z==763)continue;
                                        step(48,EP_JUMP);
                                        assert(!h.z && game.control.ground==z);
                                        step(1,0);
                                    }
                                    assert(v.pickupTarget==3);
                                    step(55,EP_HIT);
                                    assert(v.candy && v.crossing==13 && !h.punch);
                                    if(v.hasUpperRoute) {
                                        step(1,0);step(16,EP_HIT);step(1,0);
                                        assert(v.crossing==13 && v.candy && !v.tradeAction);
                                        jumpTo(41,763);jumpTo(36,691);
                                        assert(!v.routeJump && v.candy);
                                        step(175,right);step(16,0);
                                        jumpTo(37,645);jumpTo(38,629);jumpTo(39,605);jumpTo(40,572);
                                        assert(!v.routeJump && !v.tradeAction);
                                        step(47,EP_DOWN);step(16,0);assert(v.routeJump);
                                        step(32,EP_JUMP);assert(v.crossing==40 && h.y>1140);
                                        step(46,0);
                                        assert(v.candy && h.y==1304 && h.hp==hpBefore && !h.z);
                                        std::puts("Return on foot, controlled descent and candy retention OK");
                                    } else {
                                        assert(v.tradeAction==2);
                                        step(1,0);step(16,EP_HIT);
                                    }
                                    assert(v.crossing==14 && h.x==1168 && !h.punch);
                                    step(105,right);
                                    step(1,right|EP_JUMP);step(98,right);
                                    step(1,right|EP_JUMP);step(96,right);
                                    assert(v.tradeAction==3 && !v.specialKey && v.candy);
                                    step(145,EP_HIT);
                                    for(int page=1;page<=6;++page) {
                                        step(48,0);
                                        assert(v.crossing==16 && v.dialogue==page && !v.candy);
                                        assert(game.pack->talk.frames.count(game.bubbleFrame()));
                                        step(30,EP_HIT);
                                    }
                                    step(155,EP_HIT);
                                    assert(v.crossing==18 && !v.specialKey && !v.complete && !v.pickupTarget);
                                    step(37,EP_UP);
                                    for(int n=0;n<80 && !v.pickupTarget;++n)step(1,right);
                                    assert(v.pickupTarget==4);
                                    step(38,EP_HIT);
                                    assert(v.specialKey && v.complete==!v.hasEastRoute && v.crossing==19);
                                    assert(h.hp==hpBefore && h.heavy==swap);
                                    Bytes firstFrame(EP_HD_W*EP_HD_H*4);
                                    auto checkStart=[&]() {
                                        assert(ep_stage_draw(&game,firstFrame.data(),int(firstFrame.size()),0));
                                        step(1,0);
                                        assert(ep_stage_draw(&game,firstFrame.data(),int(firstFrame.size()),0));
                                        assert(h.heavy==swap && !v.complete && !v.picking && !v.candy);
                                    };
                                    if(v.hasEastRoute) {
                                        // Keep the key through both jumps and require a fresh X press.
                                        step(8,0);
                                        assert(!v.tradeAction);
                                        for(int i=0;i<50 && h.y<1304;++i)step(1,EP_DOWN);
                                        for(int i=0;i<50 && h.y>1304;++i)step(1,EP_UP);
                                        step(165,EP_LEFT|EP_TOUCH_MOVE);
                                        for(int i=0;i<2;++i) {
                                            step(1,EP_LEFT|EP_JUMP|EP_TOUCH_MOVE);
                                            step(100,EP_LEFT|EP_TOUCH_MOVE);
                                        }
                                        assert(v.crossing==19 && v.tradeAction==4 && v.specialKey);
                                        step(1,EP_HIT);
                                        assert(v.crossing==42 && v.specialKey && h.hp==hpBefore && h.heavy==swap);
                                        assert(game.units.size()==1 && !h.punch);
                                        step(20,EP_HIT);assert(!h.punch);
                                        ep_stage_start_east(&game,swap);checkStart();
                                        assert(v.crossing==42 && v.specialKey && v.enemies-v.defeated==1);
                                        step(19,0);step(108,right);step(300,EP_HIT);
                                        assert(v.crossing==43 && !v.routeJump);
                                        step(180,right);step(10,0);
                                        for(int height:{588,605,645,678}) {
                                            assert(v.routeJump);
                                            step(44,EP_JUMP);step(5,0);
                                            assert(game.control.ground==height && !h.z);
                                            assert(ep_stage_draw(&game,firstFrame.data(),int(firstFrame.size()),0));
                                        }
                                        assert(v.crossing==47 && game.units.size()==3);
                                        step(31,EP_UP);step(360,EP_HIT);
                                        assert(v.crossing==48 && v.defeated==v.enemies && !v.complete);
                                        step(60,EP_UP);step(140,right);
                                        assert(v.crossing==49 && v.complete==!v.hasRamp && v.specialKey && h.hp>0);
                                        if(v.hasRamp) {
                                            int saved=h.hp;
                                            step(10,0);step(32,EP_JUMP);
                                            assert(v.crossing==50 && h.hp==saved && v.specialKey);
                                            int before=h.x;
                                            step(64,0);
                                            assert(h.x>before && h.y>1016 && h.hp==saved);
                                            const unsigned runRight=right|EP_TOUCH_RUN;
                                            step(217,runRight);
                                            assert(h.hp==saved-1 && v.specialKey);
                                            // Retry and use a running jump to avoid the same roller.
                                            ep_stage_start_ramp(&game,swap);checkStart();
                                            assert(v.crossing==49 && v.routeJump && !v.eastDisk && v.specialKey);
                                            step(19,0);step(40,EP_JUMP);step(56,0);
                                            assert(game.control.ground==732 && h.hp==8);
                                            step(45,runRight);
                                            assert(v.jumpWarning && v.running);
                                            step(1,runRight|EP_JUMP);step(171,runRight);step(18,0);
                                            assert(v.crossing==50 && game.control.ground==886 && h.hp==8 && v.routeJump);
                                            // A release pauses climbing on a safe step.
                                            step(32,EP_JUMP);step(60,0);
                                            assert(v.crossing==51 && game.control.ground==922);
                                            step(288,EP_JUMP);
                                            assert(v.crossing==61 && game.control.ground==1076 && !v.eastDisk);
                                            assert(ep_stage_draw(&game,firstFrame.data(),int(firstFrame.size()),0));
                                            step(12,0);step(91,EP_LEFT|EP_TOUCH_MOVE);
                                            assert(v.routeJump && !v.pickupTarget);
                                            step(36,EP_JUMP);
                                            assert(v.crossing==62 && v.pickupTarget==6 && !v.complete);
                                            assert(ep_stage_draw(&game,firstFrame.data(),int(firstFrame.size()),0));
                                            step(14,EP_HIT);assert(!v.eastDisk && v.picking==6);
                                            step(1,EP_HIT);assert(v.eastDisk && !v.complete);
                                            step(25,EP_HIT);
                                            assert(v.crossing==63 && v.specialKey && v.eastDisk && h.hp==8 && v.complete==!v.hasDiskLift);
                                            if(v.hasDiskLift) {
                                                step(22,0);step(36,EP_JUMP);
                                                assert(v.crossing==64 && v.enemies-v.defeated==2);
                                                step(360,EP_HIT);
                                                assert(v.crossing==66 && v.tradeAction==5 && v.eastDisk && h.hp>0);
                                                const int before=h.hp;
                                                step(18,0);step(6,EP_HIT);
                                                assert(v.crossing==67 && h.hp==before && v.specialKey && v.eastDisk);
                                                step(30,0);step(68,EP_LEFT|EP_TOUCH_MOVE);step(10,0);
                                                step(36,EP_JUMP);step(12,0);
                                                assert(v.crossing==68 && v.tradeAction==6 && v.liftHeight==730);
                                                step(5,EP_HIT);
                                                assert(v.crossing==69 && v.liftHeight==734 && v.specialKey && !v.eastDisk);
                                                step(60,0);assert(v.liftHeight==770 && v.routeJump);
                                                step(132,EP_JUMP);step(8,0);
                                                assert(v.crossing==73 && v.enemies-v.defeated==2 && !v.centerDisk);
                                                step(300,EP_HIT);assert(v.crossing==74 && h.hp>0);
                                                step(90,EP_RIGHT|EP_TOUCH_MOVE);step(10,0);step(42,EP_JUMP);
                                                assert(v.crossing==75 && v.pickupTarget==7 && !v.complete);
                                                step(48,EP_HIT);
                                                assert(v.crossing==76 && v.specialKey && !v.eastDisk && v.centerDisk && v.complete==!v.hasTerminal);
                                                if(v.hasTerminal) {
                                                    constexpr unsigned leftRun=EP_LEFT|EP_TOUCH_RUN|EP_TOUCH_MOVE;
                                                    constexpr unsigned rightRun=EP_RIGHT|EP_TOUCH_RUN|EP_TOUCH_MOVE;
                                                    step(20,0);step(66,EP_JUMP);step(28,0);
                                                    assert(v.crossing==78 && game.control.ground==837 && v.centerDisk);
                                                    step(166,EP_JUMP);
                                                    assert(v.crossing==83 && v.enemies-v.defeated==4);
                                                    step(270,EP_HIT);assert(v.crossing==84 && v.centerDisk && !v.tradeAction);
                                                    step(155,EP_LEFT|EP_TOUCH_MOVE);step(8,0);
                                                    assert(v.routeJump);
                                                    step(163,EP_JUMP);step(14,0);
                                                    assert(v.crossing==89 && v.centerDisk && !v.tradeAction);
                                                    int hp=h.hp;
                                                    step(21,leftRun);step(1,leftRun|EP_JUMP);step(87,leftRun);
                                                    step(15,0);assert(v.tradeAction==7 && h.hp==hp);
                                                    step(10,EP_HIT);
                                                    assert(v.crossing==90 && !v.centerDisk && v.specialKey && !v.eastDisk && !v.tradeAction);
                                                    step(55,0);step(29,rightRun);step(1,rightRun|EP_JUMP);step(76,rightRun);
                                                    step(18,0);assert(v.routeJump && v.liftHeight==878);
                                                    step(194,EP_JUMP);assert(v.crossing==96 && v.liftHeight==880);
                                                    step(40,0);assert(v.crossing==97 && v.liftHeight==918 && !v.complete);
                                                    step(35,EP_JUMP);
                                                    assert(v.crossing==98 && v.complete==!v.hasBoss1 && h.hp>0 && v.specialKey);
                                                    if(v.hasBoss1) {
                                                        int entryHP=h.hp;
                                                        step(4,0);assert(v.crossing==98 && !v.passage);
                                                        step(1,EP_UP);assert(v.passage==5);
                                                        step(80,0);
                                                        assert(ep_stage_draw(&game,firstFrame.data(),int(firstFrame.size()),0));
                                                        step(22,0);
                                                        assert(v.mapIndex==5 && v.bossPhase==1 && v.bossHP==120);
                                                        assert(h.x==(swap?80:94) && h.y==(swap?304:284) && h.z==450);
                                                        assert(h.hp==entryHP && h.heavy==swap && !v.complete);
                                                        step(70,0);assert(!h.z && v.bossPhase==2);
                                                        // Unopposed attacks, then evade a dive at the marked spot.
                                                        step(300,0);
                                                        for(int n=0;n<300 && !(v.bossPhase==4 && game.boss.age==39);++n)step(1,0);
                                                        assert(v.bossPhase==4 && game.boss.age==39 && h.hp>0);
                                                        int hpBeforeJump=h.hp;
                                                        step(1,EP_JUMP);step(17,0);
                                                        assert(h.z>=18 && h.hp==hpBeforeJump);
                                                        step(2200,0);assert(!h.hp && v.complete<0);
                                                        ep_stage_start_boss1(&game,swap);checkStart();
                                                        assert(h.hp==8 && v.bossPhase==1 && v.bossHP==120);
                                                        step(69,0);step(42,EP_RIGHT|EP_TOUCH_MOVE);
                                                        bool broken=false,won=false;
                                                        int victoryHP=0;
                                                        for(int n=0;n<1500 && !v.complete && v.mapIndex==5;++n) {
                                                            step(1,EP_HIT);
                                                            assert(game.pack->cast[9].frames.count(game.boss.frame));
                                                            if(v.bossPhase==6)broken=true;
                                                            if(v.bossPhase==7) {won=true;victoryHP=h.hp;}
                                                            if(n%90==0)assert(ep_stage_draw(&game,firstFrame.data(),int(firstFrame.size()),0));
                                                        }
                                                        assert(broken && won && h.hp>0 && !v.bossHP);
                                                        if(v.hasMap3)checkRain(game,swap,victoryHP,firstFrame);
                                                        else assert(v.complete==1 && v.defeated==1 && v.bossPhase==7);
                                                        std::puts("MAPBOSS1 gate, HP, drop, dodge, KO, retry, break and victory OK");
                                                    }
                                                    ep_stage_start_terminal(&game,swap,0);checkStart();
                                                    assert(v.crossing==76 && v.centerDisk && h.hp==8 && v.specialKey);
                                                    ep_stage_start_terminal(&game,swap,1);checkStart();
                                                    assert(v.crossing==90 && !v.centerDisk && h.hp==8 && v.specialKey);
                                                    step(302,EP_RIGHT|EP_TOUCH_MOVE);
                                                    assert(h.hp<8 && v.crossing==90 && !v.complete);
                                                    std::puts("MAP002 Diod, saw bridge, disk terminal and upper gate OK");
                                                }
                                                ep_stage_start_disk(&game,swap,0);checkStart();
                                                assert(v.crossing==63 && v.eastDisk && v.specialKey && !v.centerDisk && !v.complete);
                                                ep_stage_start_disk(&game,swap,1);checkStart();
                                                assert(v.crossing==67 && h.heavy==swap && h.hp==8 && v.eastDisk && v.specialKey && !v.centerDisk);
                                                std::puts("MAP002 disk guards, return, powered lift and center disk OK");
                                            }
                                            std::puts("MAP002 conveyor, roller damage, clean jump, stair pause and east disk OK");
                                        }
                                        std::puts("MAP002 special key return, east road, four jumps and deck clear OK");
                                    }
                                    if(v.hasWestRoute) {
                                        ep_stage_start_west(&game,swap,1);checkStart();
                                        assert(v.crossing==28 && !v.bridgeAge && h.heavy==swap && h.hp==8);
                                        ep_stage_start_west(&game,swap,0);checkStart();
                                        assert(v.crossing==20 && !v.specialKey && !v.candy && !v.complete);
                                    }
                                    if(v.hasUpperRoute) {
                                        ep_stage_start_posts(&game,swap);checkStart();
                                        assert(v.crossing==30 && v.routeJump && h.heavy==swap && !v.candy);
                                        assert(h.hp==8 && !v.complete && !v.specialKey && !v.tradeAction);
                                    }
                                    ep_stage_start_trade(&game,swap);checkStart();
                                    assert(v.crossing==12 && !v.specialKey && !v.candy && !v.complete);
                                    for(int z:{763,837}) {
                                        step(1,EP_JUMP);step(39,0);
                                        assert(game.control.ground==z && !h.z);
                                    }
                                    assert(v.pickupTarget==3);
                                    step(45,EP_HIT);
                                    assert(v.candy && !v.picking && v.crossing==13);
                                    std::puts("Checkpoint rendering, direct candy start and pickup OK");
                                    std::puts("MAP002 candy, delivery and special key OK");
                                }
                            }
                            std::puts("MAP002 island gaps, recovery, retry, dialogue and held keys OK");
                        }
                        ep_stage_start_rewards(&game,swap);
                        assert(v.drops==3 && !v.mines && !v.planted && !v.complete);
                        step(120,right);step(80,EP_UP);step(1,upJump);step(35,0);step(35,right|EP_TOUCH_RUN);
                        assert(v.crossing==6 && h.hp==7 && h.hurt);
                        std::cout<<"MAP002 rewards, mine, saw contact and 8/8 OK"<<std::endl;
                    }
                    ep_stage_start_crossing(&game,swap,0);
                    step(1500,0);
                    assert(game.view.complete==-1);
                    std::cout<<"MAP002 Tracers, gap, ambush, retry and KO OK"<<std::endl;
                }
                std::cout<<"Second lift, exit, checkpoint and "<<(game.view.hasThird?"MAP002 entry":"legacy pack")<<" OK"<<std::endl;
                ep_stage_start_north(&game,swap);
                assert(game.view.north==1 && game.view.remaining==16 && !game.battle.spawned);
                step(1800,0);
                assert(game.view.complete==-1);
                std::cout<<"North 16, key, retry and KO OK for "<<(swap?"Max":"Min")<<std::endl;
            }
            std::cout<<"Upper discs, bridge and north entry OK"<<std::endl;
            ep_stage_start_upper(&game,swap);
            assert(game.view.hero.heavy==swap && game.view.hero.hp==8 && game.control.ground==404);
            assert(game.view.remaining==3 && game.view.upper==1 && !game.view.passage);
            assert(game.view.hero.x==475 && game.view.hero.y==1064 && game.view.keyPhase==4);
            step(8,right|EP_TOUCH_RUN);assert(game.view.running);
            step(1,right);assert(!game.view.running);
            std::cout<<"MAP001 "<<(swap?"Max":"Min")<<" disc, key, lift and upper landing OK"<<std::endl;
            ep_stage_start_next(&game);
            assert(game.view.mapIndex==1 && game.view.passage==2 && game.view.hero.hp==8);
            assert(!game.view.defeated && !game.view.keyPhase && !game.view.liftHeight);
            assert(game.floor.data==game.pack->initialFloor);
        }
        // Reproduce a two-thumb slide at the second gap on the actual floor.
        game.reset();
        assert(!game.view.runs && !game.view.longJumps && !game.view.shortJumps);
        assert(!game.view.mapIndex && game.view.enemies==6 && game.layout.gate.x==3014);
        game.tick(swap?EP_SWAP:0);
        for(auto [n,keys]:route) {
            if(!keys)break;
            while(n--)game.tick(keys);
        }
        assert(game.view.defeated==3 && game.view.hero.x==2567);
        for(int i=0;i<(swap?10:8);++i)game.tick(EP_UP);
        game.tick(0);
        assert(game.view.hero.y==1127 && !game.view.running);
        constexpr unsigned run=EP_TOUCH_MOVE|EP_TOUCH_RUN|EP_RIGHT;
        for(int i=0;i<17;++i)game.tick(run);
        assert(game.view.running && !game.view.longJumpReady);
        game.tick(run);
        assert(game.view.longJumpReady && game.view.runs==1);
        assert(game.tick(EP_RIGHT|EP_TOUCH_MOVE|EP_JUMP)&EP_STAGE_RUN);
        assert(!game.view.longJumpReady && game.view.hop==2 && game.view.longJumps==1 && !game.view.shortJumps);
        for(int i=0;i<65;++i)game.tick(0);
        assert(game.view.hero.x>=2664 && !game.control.airborne() && !game.view.running && !game.view.hop);
        std::cout<<"Held run to A slide "<<(swap?"Max":"Min")<<" 2567,1127 -> "
                 <<game.view.hero.x<<","<<game.view.hero.y<<std::endl;
        assert(!game.view.eastOpen);
        int sound=0;
        for(int i=0;i<80;i++) {
            if(game.tick(EP_RIGHT|EP_TOUCH_MOVE)&EP_STAGE_STAIRS)++sound;
            assert(!game.view.running);
        }
        assert(sound==1 && game.view.eastOpen && game.view.runs==1);
    }
}
