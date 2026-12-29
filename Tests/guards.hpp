static void checkGuards() {
    Layout map;
    auto &p=map.patterns;
    for(int i=0;i<42;i++)p.trans[i]={64+i/2,i==12?1:0,i>=15 && i<=25};
    for(int i=0;i<16;i++)p.stander[i]={i,0,i>=2 && i<=7};
    p.transHurt.fill(112);p.standerHurt.fill(75);
    Floor floor;
    floor.base=300;floor.cols=400;floor.rows=150;
    floor.data.resize(12+7*400*150);
    for(int i=0;i<400*150;i++) {
        floor.data[12+7*i]=44;floor.data[13+7*i]=0x81;
    }
    hd::Bank bank;
    for(int i=0;i<90;i++)bank.frames[i]={{2,-24,0},{1,32,-30}};
    for(bool stand:{false,true})for(int face:{-1,1}) {
        int x=1700,y=1128;
        GuardMotion g;
        g.configure(stand?Kind::Stander:Kind::Trans,1700);
        EPStagePlayer h{x+face*40,y,0,-face,0,0,0,8,0};
        auto tick=[&](){return g.step(x,y,face,floor,map,bank,h,300,true,false);};
        assert(!tick() && g.warning);
        for(int i=0;i<(stand?14:15);i++)assert(!tick() && g.warning);
        assert(tick() && !g.warning && g.connected);
        assert(x==1700+(stand?0:face) && g.stop==(stand?4:14));
        int first=g.frame;
        while(g.stop)assert(!tick() && g.frame==first);
        for(int i=0;i<(stand?13:26);++i)assert(!tick());
        assert(g.state==GuardMotion::State::Idle && !g.connected);
        auto touch=[&](){return g.contact(bank.frames[0],1700,y,300,face,h,300);};
        assert(touch());
        h.y+=stand?13:16;assert(!touch());h.y=y;
        h.z=30;assert(!touch());h.z=0;
        h.hurt=1;assert(!touch());h.hurt=0;
        h.x=1700+face*(stand?50:54);assert(!touch());h.x-=face;assert(touch());
        h.x=1700-face*40;assert(!touch());
        g.enter(GuardMotion::State::Attack);
        g.enter(GuardMotion::State::Recoil);
        for(int i=0;i<(stand?30:23);i++)assert(!tick() && g.frame==(stand?75:112));
        assert(g.state==GuardMotion::State::Idle);
        x=1700;g.rx=0;assert(!tick() && g.warning);
        h.y+=24;
        for(int i=0;i<(stand?28:42);i++)assert(!tick());
    }
    GuardMotion slow;
    slow.configure(Kind::Trans,2844);
    assert(slow.speedX==128 && slow.speedY==64);
    int x=1711,y=1120;
    const int cliff=12+7*(y/8*400+(x+1)/8);
    floor.data[cliff]=1;floor.data[cliff+1]=0x80;
    slow.move(x,y,256,0,floor,map);assert(x==1711 && slow.rx==0);
    // Different source margins must not shift the original foot/hand origin.
    hd::Image mask{3,2,Bytes(24)},canvas{4,4,Bytes(64)},out{6,4,Bytes(96)};
    mask.pixels[19]=255;
    canvas.pixels[3]=255;canvas.pixels[0]=208;
    canvas.pixels[23]=255;canvas.pixels[20]=24;
    out.fit(mask,canvas);
    assert(out.pixels[4*(2*6+2)]==208 && out.pixels[4*(3*6+3)]==24);
    assert(!out.pixels[3] && !out.pixels[95]);
    canvas.pixels.assign(64,0);
    try {out.fit(mask,canvas);assert(false);} catch(const std::runtime_error &) {}
    std::puts("Trans1 and Stander1 attack windows, mirrors, evasion, recoil and HD part alignment OK");
}
