// Synthetic controller checks run on CI. Full map playback is opt-in and
// only reads local files supplied by the developer.
static void checkControl() {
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
            step(walk);
            assert(!c.running() && !c.longJumpReady());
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
    std::puts("PC walking, run taps, touch toggle, 17-tick threshold, hops, air strikes, hit-confirm, support and belts OK");
}

static int inspectPNG(const char *,int,int,int,int,int,int,uint8_t *) { return 1; }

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
        game.tick(swap?EP_SWAP:0);
        for(auto [n,keys]:route)for(int i=0;i<n;++i){
            game.tick(keys);
            assert(game.pack->cast[swap].frames.count(game.heroFrame()));
            for(auto &e:game.units) {
                if(e.type==Kind::Disc)assert(game.pack->cast[2].frames.count(e.disc.frame));
                if(game.guardArt(e.type))assert(game.pack->cast[e.guard.stander?4:3].frames.count(e.guard.frame));
            }
        }
        assert(game.view.complete==1 && game.view.remaining==0 && game.view.hero.hp>0);
        std::cout<<"MAP000 HD "<<(swap?"Max":"Min")<<" gate at "<<game.view.tick<<" ticks, hp "<<game.view.hero.hp<<std::endl;
        // Reproduce the second gap on the actual floor. A single held
        // direction with the assist switched on must work from a standstill.
        game.reset();
        assert(!game.view.runs && !game.view.longJumps && !game.view.shortJumps);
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
        assert(game.tick(run|EP_JUMP)&EP_STAGE_RUN);
        assert(!game.view.longJumpReady && game.view.hop==2 && game.view.longJumps==1 && !game.view.shortJumps);
        for(int i=0;i<65;++i)game.tick(0);
        assert(game.view.hero.x>=2664 && !game.control.airborne() && !game.view.running && !game.view.hop);
        std::cout<<"Single-press touch run "<<(swap?"Max":"Min")<<" 2567,1127 -> "
                 <<game.view.hero.x<<","<<game.view.hero.y<<std::endl;
    }
}
