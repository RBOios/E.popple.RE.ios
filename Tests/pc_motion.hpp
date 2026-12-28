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
    }
    std::puts("PC walking, run taps, short/long hops, air strikes, hit-confirm, support and belts OK");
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
    const std::pair<int,unsigned> route[]={
        {100,EP_RIGHT},{1,EP_RIGHT|EP_JUMP},{42,EP_RIGHT},{62,EP_HIT},{90,EP_RIGHT},{100,EP_HIT},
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
        }
        assert(game.view.complete==1 && game.view.remaining==0 && game.view.hero.hp>0);
        std::cout<<"MAP000 HD "<<(swap?"Max":"Min")<<" gate at "<<game.view.tick<<" ticks, hp "<<game.view.hero.hp<<std::endl;
    }
}
