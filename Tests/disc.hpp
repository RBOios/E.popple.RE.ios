static void checkDiscs() {
    Layout map;
    Floor floor;
    floor.cols=400;floor.rows=150;floor.base=300;
    floor.data.resize(12+7*400*150);
    auto put=[&](int x,int y,int value){
        const size_t p=12+7*(y/8*floor.cols+x/8);
        floor.data[p]=value&255;floor.data[p+1]=0x80|(value>>8);
    };
    for(int y=0;y<1200;y+=8)for(int x=0;x<3200;x+=8)put(x,y,300);
    hd::Bank art;
    for(int f=270;f<=281;++f)art.frames[f]={{0,20,-24},{1,0,0}};
    for(int direction:{-1,1}) {
        int x=1456,y=1128,face=direction;
        EPStagePlayer hero{x+direction*38,y,0,-direction,0,0,0,8,0};
        DiscMotion d;
        auto tick=[&](){return d.step(x,y,face,floor,map,art,hero,300);};
        for(int n=0;n<161;++n) {assert(!tick());assert(x==1456);}
        assert(d.state==DiscMotion::State::Choose);
        assert(!tick() && d.warning());
        for(int n=0;n<20;++n) {assert(!tick());assert(d.warning());}
        assert(x==1456+10*direction);
        assert(tick() && d.frame==270 && d.stop==4 && !d.warning());
        for(int n=0;n<4;++n)assert(!tick() && d.age==21);
        for(int n=0;n<20;++n)assert(!tick()); // one contact per attack
        assert(d.state==DiscMotion::State::Choose);
        d.struck();
        int from=x;
        for(int n=0;n<28;++n)assert(!tick() && d.frame==504+n/2);
        assert(x==from-6*direction && d.state==DiscMotion::State::Choose);
        auto touches=[&](){return d.contact(art.frames.at(270),1456,y,300,face,hero,300);};
        assert(touches());
        hero.y+=16;assert(!touches());
        hero.y=y;hero.hurt=1;assert(!touches());
        hero.hurt=0;hero.z=24;assert(!touches());
        hero.z=0;hero.x=1456+40*direction;assert(!touches());
        hero.x=1456+39*direction;assert(touches());
        hero.x=1456+250*direction;
        x=1456;assert(!tick() && d.state==DiscMotion::State::Pursuit);
        assert(!tick() && (x*256+d.rx)==1456*256+330*direction);
        assert(d.frame==38);
    }
    // Never take a step over an unsupported edge, even with one foot on land.
    int x=1441,y=1128;
    put(1448,y,1);
    DiscMotion d;
    assert(!d.move(x,y,256,0,floor,map) && x==1441);
    std::puts("Disc pursuit, facing, live frames, contact, immunity, recoil and ledge checks passed");
}
