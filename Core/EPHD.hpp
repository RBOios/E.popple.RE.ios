#pragma once
#include "EPStage.h"
#include "EPMap.hpp"
#include "EPPak.hpp"
#include <memory>
#include <cstdio>
#include <cstring>
#include <sstream>

namespace ep::hd {
constexpr auto formatError="HD 팩의 동작표 또는 이미지 규격을 확인하세요.";
constexpr auto missing="필요한 HD 자료가 없습니다. EP Port용 PAK 파일이나 HD 폴더를 선택하세요.";
// Always resolve both trees from one grant. Never climb out of the picker root.
struct Paths {
    std::string assets, resources;
    std::string raw() const { return assets+"raw/"; }
    std::string meta() const { return assets+"metadata/"; }
    std::string art() const { return resources+"images/"; }
};

inline fs::path regular(const fs::path &root,const std::string &name) {
    auto p=root;
    for(const auto &part:fs::path(name).parent_path()) {
        p/=part;
        if(!fs::is_directory(fs::symlink_status(p))) return {};
    }
    p/=fs::path(name).filename();
    return fs::is_regular_file(fs::symlink_status(p)) ? p : fs::path{};
}

inline Paths identify(const fs::path &root) {
    require(fs::is_directory(fs::symlink_status(root)),missing);
    const Paths formats[]={
        {"assets/assets/","images/ImageResources/"},
        {"Play/Remaster/assets/","ImageResources/"},
        {"Popple-iOS-Port/Play/Remaster/assets/","Popple-iOS-Port/ImageResources/"}
    };
    for(const auto &paths:formats) {
        if(!regular(root,paths.raw()+"da5/FLOOR0.DAT").empty() &&
           !regular(root,paths.raw()+"da3/CPULV1X.MFM").empty() &&
           !regular(root,paths.art()+"stage-maps/MAP000.png").empty())return paths;
    }
    throw std::runtime_error(missing);
}

struct Image {
    int w=0,h=0;
    Bytes pixels;
    struct Rect {int x,y,right,bottom;};
    Rect bounds() const {
        Rect r{w,h,0,0};
        for(int y=0;y<h;++y)for(int x=0;x<w;++x) {
            if(!pixels[4*(y*w+x)+3])continue;
            r.x=std::min(r.x,x);r.y=std::min(r.y,y);
            r.right=std::max(r.right,x+1);r.bottom=y+1;
        }
        return r;
    }
    // The PC's legacy-alpha-fit parts have independent transparent margins
    // in the HD canvas and in the original sprite. Preserve the latter so
    // their visible pixels stay registered to the MFM origin when flipped.
    void fit(const Image &mask,const Image &canvas) {
        auto a=canvas.bounds(),b=mask.bounds();
        if(!b.right)return;
        require(a.right>0 && w==2*mask.w && h==2*mask.h,formatError);
        int tw=2*(b.right-b.x),th=2*(b.bottom-b.y);
        auto edge=[](int lo,int hi,int i,int n){return lo+(hi-lo)*i/n;};
        for(int y=0;y<th;++y) {
            int y0=edge(a.y,a.bottom,y,th),y1=std::max(y0+1,edge(a.y,a.bottom,y+1,th));
            for(int x=0;x<tw;++x) {
                int x0=edge(a.x,a.right,x,tw),x1=std::max(x0+1,edge(a.x,a.right,x+1,tw));
                int count=(x1-x0)*(y1-y0);
                int sums[4]={};
                for(int j=y0;j<y1;++j)for(int i=x0;i<x1;++i) {
                    auto p=&canvas.pixels[4*(j*canvas.w+i)];
                    for(int k=0;k<4;++k)sums[k]+=p[k];
                }
                auto dst=&pixels[4*((y+b.y*2)*w+x+b.x*2)];
                for(int k=0;k<4;++k)dst[k]=uint8_t((sums[k]+count/2)/count);
            }
        }
    }
};

struct Source {
    fs::path root;
    EPStagePNG decode;
    std::unique_ptr<Pak> pak;
    Paths paths;
    size_t remaining=112*1024*1024;
    Source(const fs::path &selected,EPStagePNG reader):root(selected),decode(reader) {
        if(fs::is_regular_file(fs::symlink_status(root))) {
            pak=std::make_unique<Pak>(root);
            paths={"assets/assets/","images/ImageResources/"};
            require(has(paths.raw()+"da5/FLOOR0.DAT") && has(paths.raw()+"da3/CPULV1X.MFM") &&
                    has(paths.art()+"stage-maps/MAP000.png"),missing);
        } else paths=identify(root);
    }
    bool has(const std::string &name) const {
        return pak?pak->has(name):!regular(root,name).empty();
    }
    Bytes read(const std::string &name,size_t limit) const {
        if(pak)return pak->read(name,limit);
        auto p=regular(root,name);
        require(!p.empty(),missing);
        return readFile(p,limit);
    }
    std::istringstream lines(const std::string &name) const {
        auto data=read(name,1024*1024);
        return std::istringstream(std::string(data.begin(),data.end()));
    }
    static Point dimensions(const Bytes &hdr) {
        require(hdr.size()>=24 && !std::memcmp(hdr.data(),"\211PNG\r\n\032\n\0\0\0\rIHDR",16),formatError);
        auto dim=[&](int i){
            require(!hdr[i] && !hdr[i+1],formatError);
            return hdr[i+2]*256+hdr[i+3];
        };
        return {dim(16),dim(20)};
    }
    Image fitted(const std::string &name) {
        const auto low=read(paths.assets+"png/sprites/"+name+".png",1024*1024);
        const auto high=read(paths.art()+"characters/"+name+".png",32*1024*1024);
        auto [w,h]=dimensions(low);
        auto [sw,sh]=dimensions(high);
        require(w>0 && h>0 && w<=128 && h<=128,formatError);
        // CONDENSX mixes 4x parts and legacy full-canvas parts.
        if(sw==4*w && sh==4*h && name.rfind("CONDENSX/",0)==0)
            return image("characters/"+name);
        require(sw==1920 && sh==1080,formatError);
        size_t bytes=16*size_t(w)*h;
        require(remaining>=bytes,formatError);
        remaining-=bytes;
        Image mask{w,h,Bytes(bytes/4)},canvas{sw,sh,Bytes(4*sw*sh)},out{2*w,2*h,Bytes(bytes)};
        require(decode(low.data(),int(low.size()),w,h,0,0,w,h,mask.pixels.data())==1 &&
                decode(high.data(),int(high.size()),sw,sh,0,0,sw,sh,canvas.pixels.data())==1,formatError);
        out.fit(mask,canvas);
        return out;
    }
    Image image(const std::string &name,int w=0,int h=0,Point crop={}) {
        auto p=read(paths.art()+name+".png",32*1024*1024);
        auto [sw,sh]=dimensions(p);
        if(w) {
            if(w==3488 && h==608)require(sw==6976 && sh==1216,formatError);
            else if(w==2048 && h==960)require(sw==4096 && sh==1920,formatError);
            else if(w==1536 && h==960)require(sw==3072 && sh==1920,formatError);
            else if(w==2304 && h==1280)require(sw==4608 && sh==2560,formatError);
            else if(w==2304 && h==1600)require(sw==4608 && sh==3200,formatError);
            else if(w==1280 && h==586)require(sw==3840 && sh==1756,formatError);
            else if(w==1280 && h==800)require(sw==2560 && sh==1600,formatError);
            else if(w==1536 && h==800)require(sw==3072 && sh==1600,formatError);
            else if(w==1536 && h==1440)require(sw==3072 && sh==2880,formatError);
            else if(w==1280 && h==839)require(sw==3840 && sh==2517,formatError);
            else if(w==960 && h==800)require(sw==1920 && sh==1600,formatError);
            else if(w==1312 && h==960)require(sw==656 && sh==480,formatError);
            else require(w==1792 ? (sw==3584 && sh==3072) : w==768 ? (sw==1536 && sh==2304) : w==1408 ? (sw==2816 && sh==2*h) : w==2048 ? (sw==4096 && sh==1408) : w==640 ? (sw==1280 && sh==1600) : w==3584 ? (sw==7168 && sh==1600) : w==2688 ? (sw==5376 && sh==1600) : w==1920 ? (sw==3840 && sh==1600) : w==1280 ? (sw==2560 && sh==1600) : w==6400 ? (sw==12800 && sh==4800) : (sw==3840 && sh==2546),formatError);
        } else if(name.rfind("characters/MEGA2X/",0)==0) {
            // This actor is supplied only at native PC resolution.
            require(sw>0 && sh>0 && sw<=128 && sh<=128,formatError);
            w=sw*2;h=sh*2;
        } else if(crop.x) {
            require(sw==1920 && sh==1080 && crop.x<=sw && crop.y<=sh &&
                    crop.x>0 && crop.y>0 && crop.x%12==0 && crop.y%12==0,formatError);
            w=crop.x/6; h=crop.y/6;
        } else {
            require(sw<=1024 && sh<=1024 && sw%4==0 && sh%4==0,formatError);
            w=sw/2; h=sh/2;
        }
        size_t bytes=size_t(w)*h*4;
        require(bytes>0 && remaining>=bytes,formatError);
        remaining-=bytes;
        Image out{w,h,Bytes(bytes)};
        require(decode(p.data(),int(p.size()),sw,sh,crop.x,crop.y,w,h,out.pixels.data())==1,
                "HD 팩의 PNG를 읽지 못했습니다. 파일이 기기에 다운로드되었는지 확인하세요.");
        return out;
    }
};

struct Part { int id,x,y; };
using Frame=std::vector<Part>;
struct Bank {
    std::map<int,Frame> frames;
    std::map<int,Image> images;

    static Frame parse(const Bytes &data,int index,unsigned maxParts=48) {
        require(data.size()>=30 && !std::memcmp(data.data(),"Frames of Sprite V1.2 ",22),formatError);
        auto count=dword(data,22),parts=dword(data,26);
        require(count<=4096 && parts<=65536 && unsigned(index)<count &&
                data.size()==30+7*count+6*parts,formatError);
        size_t at=30+7*index;
        unsigned n=data[at],start=dword(data,at+1);
        require(n && n<=maxParts && start<=parts && n<=parts-start,formatError);
        Frame result;
        for(unsigned j=0;j<n;j++) {
            auto p=30+7*count+6*(start+j);
            int id=word(data,p),x=int16_t(word(data,p+2)),y=int16_t(word(data,p+4));
            require(id<1024 && x>=-256 && x<=256 && y>=-256 && y<=256,formatError);
            result.push_back({id,x,y});
        }
        return result;
    }
    void add(int first,int last) {
        require(first>=0 && last<4096 && last>=first,formatError);
        for(int i=first;i<=last;++i) frames.try_emplace(i);
    }
    void load(Source &src,const std::string &name,int offset=0) {
        auto data=src.read(src.paths.raw()+("da3/"+name+".MFM"),1024*1024);
        std::map<int,Point> rects;
        const bool rectangles=name=="DISCX" || name=="BOLTX" || name=="NUTX";
        if(rectangles) {
            auto input=src.lines(src.paths.resources+"docs/monster-render.tsv");
            std::string row;
            while(std::getline(input,row)) if(row.rfind(name+"\t",0)==0) {
                std::istringstream line(row);
                int id,x,y,w,h;
                std::string tag,shape;
                require((line>>tag>>id>>shape>>x>>y>>w>>h) && shape=="rectangle" && !x && !y,formatError);
                rects[id]={w,h};
            }
        }
        for(auto &entry:frames) {
            // TALK2X frame 115 layers 83 parts, including individual glyphs.
            entry.second=parse(data,entry.first+offset,name=="TALK2X"?83:name=="TALK4MX"?65:48);
            for(auto part:entry.second) {
                if(images.count(part.id)) continue;
                char label[16];
                std::snprintf(label,sizeof label,"/%04d",part.id);
                if(rectangles)require(rects.count(part.id) && rects[part.id].x>0,formatError);
                // The first five bolt bodies are native 4x, without a canvas.
                if(name=="BOLTX" && part.id<5) {
                    auto img=src.image("characters/"+name+label);
                    require(img.w==30 && img.h==42,formatError);
                    images.emplace(part.id,std::move(img));
                    continue;
                }
                if(name=="TALK2X" || name=="TALK4MX" || name=="TALKPWX") {
                    std::string font=name=="TALK2X"?"dialogue/FNT2X":name=="TALKPWX"?"dialogue/FNTPWX":"dialogue/FNT4MX";
                    images.emplace(part.id,src.image(font+label));
                } else if(name=="B3ROCK") {
                    require(part.id>=96 && part.id<=127,formatError);
                    images.emplace(part.id,src.image(std::string("objects/B3BACK")+label));
                } else if(name=="ROACHX" || name=="BTRANSX" || name=="REGISTX" || name=="DIODX" || name=="CONDENSX" || name=="MOTORX") {
                    require(images.size()<128,formatError);
                    images.emplace(part.id,src.fitted(name+label));
                } else images.emplace(part.id,src.image("characters/"+name+label,0,0,rects[part.id]));
            }
        }
    }
};

inline std::vector<int> numbers(std::string row,int count,int low,int high) {
    std::replace(row.begin(),row.end(),',',' ');
    std::istringstream s(row);
    std::vector<int> out;
    for(int i=0;i<count;++i) {
        int v;
        require((s>>v) && v>=low && v<=high,formatError);
        out.push_back(v);
    }
    s>>std::ws;
    require(s.eof(),formatError);
    return out;
}
struct Attack {
    int first=0;
    std::vector<int> flags;
};
struct RunJump {
    std::vector<int> rise,slide,fall,attackRise;
};
struct ExtraMotion {
    RunJump shortHop,longHop;
    std::vector<int> shortFrames,airFrames,airFlags,airRise,runFrames,runFlags;
    bool enabled() const {return !shortFrames.empty();}
    void load(Source &src,Bank &bank,bool fan) {
        auto file=src.paths.meta()+"native-run-jump.txt";
        if(!src.has(file))return; // compact 0.5 pack
        std::string who=fan?"fan":"cpu",row;
        std::map<std::string,std::string> fields;
        auto input=src.lines(file);
        while(std::getline(input,row))if(row.rfind(who+"|",0)==0) {
            auto bar=row.find('|',4);
            require(bar!=std::string::npos && fields.emplace(row.substr(4,bar-4),row.substr(bar+1)).second,formatError);
        }
        auto loadHop=[&](RunJump &j,std::string id,int size) {
            j.rise=numbers(fields[id+"Rise"],size,-12,12);
            j.slide=numbers(fields[id+"Slide"],17,-12,12);
            j.fall=numbers(fields[id+"Fall"],256,-32768,32767);
            j.attackRise=numbers(fields[id+"AttackRise"],256,-32768,32767);
            // Only the first portion of the original 256-word slices is motion.
            for(int i=0;i<24;++i)require(j.fall[i]<0 && j.fall[i]>=-32,formatError);
            for(int i=0;i<60;++i)require(std::abs(j.attackRise[i])<=32,formatError);
        };
        loadHop(shortHop,"short",31);
        loadHop(longHop,"long",39);
        shortFrames=numbers(fields["shortFrames"],31,0,4095);
        runFrames=numbers(fields["attackFrames"],80,0,4095);
        runFlags=numbers(fields["attackFlags"],80,0,255);
        auto air=src.lines(src.paths.meta()+"air-move-attack.txt");
        while(std::getline(air,row))if(row.rfind(who+"|",0)==0) {
            auto bar=row.find('|',4);
            require(bar!=std::string::npos,formatError);
            airFrames=numbers(row.substr(4,bar-4),32,0,4095);
            airFlags=numbers(row.substr(bar+1),32,1,3);
        }
        auto lift=src.lines(src.paths.meta()+"air-attack-height-deltas.txt");
        while(std::getline(lift,row))if(row.rfind(who+"=",0)==0)
            airRise=numbers(row.substr(4),32,-12,12);
        require(airFrames.size()==32 && airRise.size()==32,formatError);
        for(auto &seq:{&shortFrames,&airFrames,&runFrames})
            for(int f:*seq)bank.add(f,f);
        bank.add(fan?30:62,fan?73:91);
        bank.add(fan?75:93,fan?118:122); // horizontal and up walking
        bank.add(fan?120:124,fan?151:146);
        bank.add(fan?271:266,fan?309:304);
        bank.add(fan?311:306,fan?327:322);
    }
};
struct Motion {
    ExtraMotion extra;
    std::vector<int> jump,rise;
    std::vector<Attack> attacks;
    void load(Source &src,Bank &bank,bool fan) {
        std::string row;
        auto input=src.lines(src.paths.meta()+(fan?"fan-motion.txt":"cpu-motion.txt"));
        while(std::getline(input,row)) {
            if(row.rfind("jumpFrames=",0)==0)jump=numbers(row.substr(11),32,0,4095);
            if(row.rfind("jumpHeightDeltas=",0)==0)rise=numbers(row.substr(17),32,-12,12);
        }
        require(jump.size()==32 && rise.size()==32,formatError);
        int height=0;
        for(auto d:rise) {
            height+=d;
            require(height>=0 && height<=96,formatError);
        }
        require(height==0,formatError);
        for(auto f:jump)bank.add(f,f);
        attacks.resize(fan?4:6); // slot zero is an airborne attack
        auto table=src.lines(src.paths.meta()+"training-attack-profiles.txt");
        while(std::getline(table,row)) {
            std::replace(row.begin(),row.end(),'|',' ');
            std::istringstream line(row);
            std::string who,flags;
            int i,first,n;
            if(!(line>>who) || who!=(fan?"FAN":"CPU"))continue;
            require(bool(line>>i>>first>>n>>flags),formatError);
            if(i==0 || i==-1)continue;
            if(i==-2)i=0;
            require(unsigned(i)<attacks.size() && first>=0 && first<4096 && n>0 && n<=64,formatError);
            bank.add(first,first+n-1);
            attacks[i]={first,numbers(flags,n,1,3)};
        }
        for(auto &a:attacks)require(!a.flags.empty(),formatError);
        extra.load(src,bank,fan);
    }
};
struct Pack {
    Image map,sky,otherMap;
    Floor otherFloor;
    Bytes initialFloor;
    Layout otherLayout;
    Bank items,blades,kid,talk;
    std::array<Image,29> conveyor;
    bool island=false,trade=false;
    Image ramp,diskTop,diskLift,diskPanel,terminalMap,terminalPanel;
    std::array<Image,16> rollers;
    Image candyMap,westStrip,westPost,upperStrip,eastStrip;
    bool westRoute=false;
    // The retail speech outlines have transparent interiors. Fill only the
    // area enclosed between the two edges of each scan line, once on load.
    static void darkenBubble(Image &image) {
        for(int y=0;y<image.h;++y) {
            auto row=image.pixels.data()+4*image.w*y;
            int l=0,r=image.w-1;
            while(l<r && row[4*l+3]<96)++l;
            while(l<r && row[4*r+3]<96)--r;
            for(int i=l+1;i<r;++i) {
                auto p=row+4*i;
                int a=255-p[3];
                for(int c=0;c<3;++c)p[c]=uint8_t(std::min(255,p[c]+(c==2?54:24)*a/255));
                p[3]=255;
            }
        }
    }
    void loadDisk(Source &src) {
        src.remaining+=1408*576*4+2*1024*1024;
        diskTop=src.image("stage-maps/MAP002-disk",1408,576);
        if(src.has(src.paths.art()+"stage-maps/MAP002-terminal.png")) {
            src.remaining+=1408*1344*4+54*46*4;
            terminalMap=src.image("stage-maps/MAP002-terminal",1408,1344);
            terminalPanel=src.image("objects/BACKST2/0031");
            require(terminalPanel.w==54 && terminalPanel.h==46,formatError);
        }
        diskLift=src.image("objects/BACKST2/0029");
        diskPanel=src.image("objects/BACKST2/0030");
        require(diskLift.w==112 && diskLift.h==128 && diskPanel.w==54 && diskPanel.h==46,formatError);
        cast[8].add(0,14);cast[8].add(80,106);cast[8].add(121,168);cast[8].add(196,211);
        cast[8].load(src,"CONDENSX");
    }
    void loadIsland(Source &src) {
        src.remaining+=896*800*4+2*1024*1024;
        entry=src.image("stage-maps/MAP002-island",3584,800);
        trade=src.has(src.paths.art()+"stage-maps/MAP002-candy.png");
        if(trade) {
            src.remaining+=3*1024*1024;
            candyMap=src.image("stage-maps/MAP002-candy",640,800);
            westRoute=src.has(src.paths.art()+"stage-maps/MAP002-west.png");
            if(westRoute) {
                src.remaining+=2048*704*4+1024*1024;
                westStrip=src.image("stage-maps/MAP002-west",2048,704);
                westPost=src.image("objects/BACKST2/0173",0,0);
                if(src.has(src.paths.art()+"stage-maps/MAP002-upper.png")) {
                    src.remaining+=1408*768*4;
                    upperStrip=src.image("stage-maps/MAP002-upper",1408,768);
                    if(src.has(src.paths.art()+"stage-maps/MAP002-east.png")) {
                        src.remaining+=768*1152*4;
                        eastStrip=src.image("stage-maps/MAP002-east",768,1152);
                        if(src.has(src.paths.art()+"stage-maps/MAP002-ramp.png")) {
                            src.remaining+=1792*1536*4+1024*1024;
                            ramp=src.image("stage-maps/MAP002-ramp",1792,1536);
                            if(src.has(src.paths.art()+"stage-maps/MAP002-disk.png"))loadDisk(src);
                            for(int i=0;i<16;++i)
                                rollers[i]=src.image("objects/BACKST2/0"+std::to_string(204+i));
                        }
                    }
                }
            }
            kid.add(16,53);kid.add(55,72);
            talk.add(65,71);talk.add(75,80);talk.add(85,92);
            talk.add(95,115);talk.add(125,130);talk.add(135,152);
        }
        kid.add(0,14);kid.add(74,89);kid.load(src,"KID2X");
        talk.add(0,8);talk.add(10,18);talk.add(20,35);talk.add(40,45);talk.add(50,60);talk.load(src,"TALK2X");
        if(trade)for(int id:{96,97})darkenBubble(talk.images.at(id));
        for(int id:{95,98,100})darkenBubble(talk.images.at(id));
        for(int i=0;i<29;++i) {
            char label[32];
            std::snprintf(label,sizeof label,"objects/BACKST2/%04d",i);
            conveyor[i]=src.image(label);
        }
    }
    bool saws=false,pickupFrames=false;
    void loadBlades(Source &src) {
        auto bytes=src.read(src.paths.raw()+"da3/BACKST2.NFS",28738);
        require(bytes.size()==28738 && !std::memcmp(bytes.data(),"Frames of Sprite V1.2 ",22)
                && dword(bytes,22)==2660 && dword(bytes,26)==2568,formatError);
        if(westRoute) {
            // ControlStage2Event5 uses BACKST2 frames 2654..2659.
            for(int frame=2654;frame<=2659;++frame) {
                auto n=bytes[30+frame*5];
                unsigned start=dword(bytes,31+frame*5);
                require(n>=1 && n<=4 && start<=2568u-n,formatError);
                for(unsigned j=0;j<n;++j) {
                    size_t at=30+2660*5+6*(start+j);
                    int id=word(bytes,at),x=int16_t(word(bytes,at+2)),y=int16_t(word(bytes,at+4));
                    require(id>=159 && id<=172 && std::abs(x)<=64 && std::abs(y)<=100,formatError);
                    blades.frames[frame].push_back({id,x,y});
                    if(!blades.images.count(id))
                        blades.images.emplace(id,src.image("objects/BACKST2/0"+std::to_string(id)));
                }
            }
        }
        for(int frame=2606;frame<=2628;frame++) {
            int n=bytes[30+frame*5];
            unsigned start=dword(bytes,31+frame*5);
            require(n==1 && start<2568,formatError);
            size_t at=30+2660*5+6*start;
            int id=word(bytes,at),x=int16_t(word(bytes,at+2)),y=int16_t(word(bytes,at+4));
            require(id>=146 && id<=158 && std::abs(x)<32 && std::abs(y)<32,formatError);
            blades.frames[frame].push_back({id,x,y});
            if(!blades.images.count(id))
                blades.images.emplace(id,src.image("objects/BACKST2/0"+std::to_string(id)));
        }
    }
    std::array<Image,11> gate;
    Image lift,panel,westPanel,entry,entrySky;
    std::array<Image,11> entryGate;
    Layout entryLayout;
    Floor entryFloor;
    void loadThird(Source &src) {
        // Load only the visible part of the lower strip,
        // starting at Y=1024. Never decode a third full-size board.
        island=src.has(src.paths.art()+"stage-maps/MAP002-island.png");
        saws=island || src.has(src.paths.art()+"stage-maps/MAP002-saws.png");
        crossing=saws || src.has(src.paths.art()+"stage-maps/MAP002-crossing.png");
        if(!crossing && !src.has(src.paths.art()+"stage-maps/MAP002-entry.png"))return;
        auto raw=src.paths.raw()+"da5/";
        auto mapData=src.read(raw+"MAP002.DAT",26526);
        require(mapData.size()==26526 && word(mapData,0)==149 && word(mapData,2)==89,formatError);
        entryFloor.load(src.read(raw+"FLOOR2.DAT",371320));
        require(entryFloor.cols==298 && entryFloor.rows==178 && entryFloor.base==300,formatError);
        src.remaining+=1280*800*4+1312*870*4;
        if(crossing) {
            src.remaining+=640*800*4;
            if(saws) {
                src.remaining+=768*800*4;
                if(island)loadIsland(src);
                else entry=src.image("stage-maps/MAP002-saws",2688,800);
                loadBlades(src);
            } else entry=src.image("stage-maps/MAP002-crossing",1920,800);
            // Tracer1.show uses REGISTX frame 1300 plus the action index.
            cast[6].add(0,53);cast[6].add(75,88);cast[6].add(314,339);
            cast[6].load(src,"REGISTX",1300);
            cast[7].add(0,89);cast[7].add(112,123);cast[7].add(539,601);
            cast[7].load(src,"TRANS2X");
        } else entry=src.image("stage-maps/MAP002-entry",1280,800);
        entrySky=src.image("backdrops/masters/ST2BACKA",1312,870);
        westPanel=src.image("objects/BACKST1/0031");
        for(int i=0;i<11;++i)entryGate[i]=src.image("objects/BACKST2/00"+std::to_string(46+i));
    }
    bool linked() const {return otherMap.w!=0;}
    void loadEntrance(Source &src) {
        // Optional expansion. Decode while the security-scoped grant is live.
        // One more 6400x2400 surface, then swap the two without copying.
        if(!stageEnemies || !src.has(src.paths.raw()+"da5/MAP001.DAT"))return;
        auto data=src.read(src.paths.raw()+"da5/MAP001.DAT",30004);
        require(word(data,0)==200 && word(data,2)==75 && data.size()==30004,formatError);
        otherFloor.load(src.read(src.paths.raw()+"da5/FLOOR1.DAT",420012));
        require(otherFloor.cols==400 && otherFloor.rows==150 && otherFloor.base==300,formatError);
        initialFloor=otherFloor.data;
        src.remaining+=6400*2400*4;
        otherMap=src.image("stage-maps/MAP001",6400,2400);
        for(int i=0;i<11;++i)gate[i]=src.image("objects/BACKST1/00"+std::to_string(59+i));
        lift=src.image("objects/BACKST1/0029");
        panel=src.image("objects/BACKST1/0030");
        // ITEM17.NFS has 5-byte entries, including deliberately blank frames.
        data=src.read(src.paths.raw()+"da3/ITEM17.NFS",1024*1024);
        require(data.size()==42798 && !std::memcmp(data.data(),"Frames of Sprite V1.2 ",22)
                && dword(data,22)==1566 && dword(data,26)==5823,formatError);
        north=src.has(src.paths.raw()+"da3/DIODX.MFM");
        if(north) {
            for(int base:{0,60,120,180}) {
                cast[5].add(base,base+5);cast[5].add(base+7,base+28);
                cast[5].add(base+30,base+40);cast[5].add(base+42,base+58);
            }
            cast[5].load(src,"DIODX");
            loadThird(src);
        }
        const bool rainDisk=src.has(src.paths.art()+"stage-maps/MAP003-key.png");
        const bool lowerDisk=rainDisk && src.has(src.paths.art()+"stage-maps/MAP003-lower.png");
        for(int k=westRoute?14:saws?29:473;k<=(trade?1547:north?589:576);k++) {
            if(k==28)continue;
            const bool disk=ramp.w && k>=1355 && k<=1366;
            const bool center=diskTop.w && k>=1370 && k<=1375;
            const bool reward=rainDisk && k>=1452 && k<=1463;
            const bool silver=lowerDisk && k>=1465 && k<=1480;
            if(!silver && !reward && !disk && !center && k>589 && (k<1377 || k>1404) && k!=1547)continue;
            if(k<473 && k>42 && k!=83 && (k<193 || k>222))continue;
            if(k==577)continue;
            if(k>555 && k<565)continue;
            auto &frame=items.frames[k];
            int n=data[30+5*k];
            unsigned start=dword(data,31+5*k);
            require(n<=16 && (k<=589 || n==1) && start<=5823u-n && (k>=473 || n>0),formatError);
            for(int j=0;j<n;++j) {
                size_t at=30+1566*5+6*(start+j);
                int id=word(data,at),x=int16_t(word(data,at+2)),y=int16_t(word(data,at+4));
                bool valid=silver?id==621:reward?id==620:center?id==560+k-1370:disk?id==548+k-1355:k==1547?id==176:k>=1377?(id>=575 && id<=581):k>=473?(id>=410 && id<=522):((id>=10 && id<=25) || (id>=82 && id<=87));
                require(valid && std::abs(x)<=128 && std::abs(y)<=128,formatError);
                frame.push_back({id,x,y});
                if(!items.images.count(id))
                    items.images.emplace(id,src.image("items/ITEM17/"+std::string(id<100?"00":"0")+std::to_string(id)));
            }
        }
    }
    std::array<Image,6> stairs;
    bool extended() const {return moves[0].extra.enabled();}
    bool stageEnemies=false;
    Bank cast[18];
    Image switchMap,piston,raised,warning;
    std::array<Image,3> glow;
    std::array<Image,8> numerals;
    Image caveMap,booth,phoneSign;
    std::array<Image,16> boulder;
    Image heightsMap,spikeFace,spikeSide,crate,peel;
    Image tunnelMap,goArrow,goText;
    Bank machineTalk;
    std::array<Image,71> machineParts; // B3BACK 25..95
    static constexpr Point machineLines[]={{15,27},{29,29},{31,31},{33,33},{59,59},{61,61},{63,70}};
    void loadMachine(Source &src) {
        src.remaining+=4*1024*1024;
        for(auto line:machineLines)machineTalk.add(line.x,line.y);
        machineTalk.load(src,"TALKPWX");
        for(int id:{66,67,70,71})darkenBubble(machineTalk.images.at(id));
        int id=25;
        for(auto &im:machineParts) {
            char label[32];
            std::snprintf(label,sizeof label,"objects/B3BACK/%04d",id++);
            im=src.image(label);
            require(im.w<=144 && im.h<=144,formatError);
            // The HD sheets tint even the idle rotors red. Keep the
            // saturated color exclusive to the charged animation.
            if(id-1>=71 && id-1<=76)for(size_t k=0;k<im.pixels.size();k+=4) {
                auto c=im.pixels.data()+k;
                int gray=(2*c[0]+c[1]+c[2])/4;
                c[0]=c[1]=c[2]=uint8_t(gray);
            }
        }
    }
    Bank tunnelRocks;
    Floor tunnelFloor;
    Layout tunnelLayout;
    void loadTunnel(Source &src) {
        src.remaining+=12*1024*1024;
        tunnelMap=src.image("stage-maps/MAPBOSS3",3488,608);
        tunnelFloor.load(src.read(src.paths.raw()+"da5/FLOORBS3.DAT",58000));
        require(tunnelFloor.cols==218 && tunnelFloor.rows==38 && tunnelFloor.base==300,formatError);
        goArrow=src.image("objects/B3BACK/0023");goText=src.image("objects/B3BACK/0024");
        tunnelRocks.add(0,52);tunnelRocks.load(src,"B3ROCK");
        auto &roach=cast[17];
        roach.add(19,60);roach.add(282,289);roach.add(312,332);
        roach.add(804,825);roach.add(837,848);roach.add(1132,1179);
        roach.load(src,"ROACHX");
        if(src.has(src.paths.raw()+"da3/TALKPWX.MFM"))loadMachine(src);
    }
    Bank summitTalk;
    Image summitGate;
    // Single-player script. The intervening frames use the two-player text.
    static constexpr Point summitLines[]={
        {0,13},{15,29},{31,42},{59,78},{80,96},{98,117},{119,129},
        {145,150},{160,171},{173,187},{206,227},{254,273},{275,293},
        {295,307},{324,336},{338,362},{391,405},{407,418},{435,451},
        {472,493},{520,541},{543,570},{572,596},{626,634},{636,655},
        {657,674},{696,716}
    };
    void loadEncounter(Source &src) {
        if(src.has(src.paths.raw()+"da3/B3ROCK.MFM"))loadTunnel(src);
        src.remaining+=4*1024*1024;
        for(auto line:summitLines)summitTalk.add(line.x,line.y);
        summitTalk.load(src,"TALK4MX");
        for(int id:{215,216,220})darkenBubble(summitTalk.images.at(id));
        auto &mega=cast[16];
        mega.add(0,97);mega.add(281,374);mega.add(461,559);mega.load(src,"MEGA2X");
        summitGate=src.image("objects/BACKST4/0059");
        require(summitGate.w==128 && summitGate.h==128,formatError);
    }
    void loadCave(Source &src) {
        if(src.has(src.paths.art()+"stage-maps/MAP004-heights.png")) {
            src.remaining+=8*1024*1024;
            if(src.has(src.paths.raw()+"da3/TALK4MX.MFM"))loadEncounter(src);
            heightsMap=src.image("stage-maps/MAP004-heights",2048,960);
            spikeFace=src.image("objects/BACKST4/0011");
            spikeSide=src.image("objects/BACKST4/0012");
            crate=src.image("objects/BACKST4/0010");
            peel=src.image("characters/BANANAX/0000");
            require(spikeFace.w==94 && spikeFace.h==64 && spikeSide.w==42 && spikeSide.h==64 &&
                    crate.w==106 && crate.h==64 && peel.w==50 && peel.h==20,formatError);
        }
        src.remaining+=7*1024*1024;
        caveMap=src.image("stage-maps/MAP004-cave",1536,960);
        booth=src.image("objects/BACKST4/0014");
        phoneSign=src.image("objects/BACKST4/0015");
        require(booth.w==106 && booth.h==128 && phoneSign.w==124 && phoneSign.h==56,formatError);
        for(int i=0;i<16;++i) {
            boulder[i]=src.image("objects/BACKST4/00"+std::to_string(61+i));
            require(boulder[i].w<=72 && boulder[i].h<=64,formatError);
        }
    }
    void loadSwitches(Source &src) {
        if(src.has(src.paths.art()+"stage-maps/MAP004-cave.png"))loadCave(src);
        src.remaining+=15*1024*1024;
        switchMap=src.image("stage-maps/MAP004-switches",2304,1280);
        piston=src.image("objects/BACKST4/0013");
        raised=src.image("objects/BACKST4/0008");
        warning=src.image("objects/BACKST4/0108");
        require(piston.w==108 && piston.h==90 && raised.w==64 && raised.h==50,formatError);
        const char *sides[]={"left","top","right"};
        for(int i=0;i<3;++i) {
            glow[i]=src.image(std::string("switch-pressed/MAP004-")+sides[i]);
            require(glow[i].w==64 && glow[i].h==50,formatError);
        }
        for(int i=0;i<8;++i)numerals[i]=src.image("objects/BACKST4/00"+std::to_string(16+i));
        auto &ghost=cast[15];
        ghost.add(0,22);ghost.add(39,98);ghost.add(191,214);
        ghost.load(src,"GCPUX");
    }
    Image cliffMap,cliffSky;
    std::array<Image,11> cliffDoor;
    Floor cliffFloor;
    Layout cliffLayout;
    void loadCliff(Source &src) {
        auto data=src.read(src.paths.raw()+"da5/MAP004.DAT",24004);
        require(data.size()==24004 && word(data,0)==80 && word(data,2)==150,formatError);
        cliffFloor.load(src.read(src.paths.raw()+"da5/FLOOR4.DAT",336012));
        require(cliffFloor.cols==160 && cliffFloor.rows==300 && cliffFloor.base==300,formatError);
        src.remaining+=18*1024*1024;
        cliffMap=src.image("stage-maps/MAP004-entry",2304,1600);
        if(src.has(src.paths.art()+"stage-maps/MAP004-switches.png"))loadSwitches(src);
        cliffSky=src.image("backdrops/masters/ST4BACK",1280,586);
        for(int i=0;i<11;++i)cliffDoor[i]=src.image("objects/BACKST4/00"+std::to_string(42+i));
    }
    Image rainMap,rainSky,rainBelts,rainGate,rainKeyMap,rainLowerMap,rainEastMap,rainSummit;
    std::array<Image,7> rainArrows;
    std::array<Image,11> summitDoor;
    Image fence,warningSign;
    Floor rainFloor;
    Layout rainLayout;
    void loadRain(Source &src) {
        auto data=src.read(src.paths.raw()+"da5/MAP003.DAT",24004);
        require(data.size()==24004 && word(data,0)==160 && word(data,2)==75,formatError);
        rainFloor.load(src.read(src.paths.raw()+"da5/FLOOR3.DAT",336012));
        require(rainFloor.cols==320 && rainFloor.rows==150 && rainFloor.base==300,formatError);
        src.remaining+=10*1024*1024;
        rainMap=src.image("stage-maps/MAP003-entry",1280,800);
        rainSky=src.image("backdrops/masters/ST3BACKA",1280,839);
        if(src.has(src.paths.art()+"stage-maps/MAP003-belts.png")) {
            src.remaining+=10*1024*1024;
            rainBelts=src.image("stage-maps/MAP003-belts",1536,1440);
            if(src.has(src.paths.art()+"stage-maps/MAP003-gate.png")) {
                src.remaining+=5*1024*1024;
                rainGate=src.image("stage-maps/MAP003-gate",1536,800);
                if(src.has(src.paths.art()+"stage-maps/MAP003-key.png")) {
                    require(items.frames.count(1452),formatError);
                    src.remaining+=8*1024*1024;
                    rainKeyMap=src.image("stage-maps/MAP003-key",1536,800);
                    cast[12].add(338,385);cast[12].add(387,440);
                    cast[12].load(src,"E3CHARX");
                    if(src.has(src.paths.art()+"stage-maps/MAP003-lower.png")) {
                        require(items.frames.count(1465),formatError);
                        src.remaining+=1536*1440*4+2*1024*1024;
                        rainLowerMap=src.image("stage-maps/MAP003-lower",1536,1440);
                        auto &guests=cast[13];
                        guests.add(740,777);guests.add(847,847);
                        guests.add(874,936);guests.add(971,971);
                        guests.add(1000,1026);guests.add(1272,1272);
                        guests.load(src,"E3CHARDX");
                        if(src.has(src.paths.art()+"stage-maps/MAP003-east.png")) {
                            src.remaining+=1536*800*4+2*1024*1024;
                            rainEastMap=src.image("stage-maps/MAP003-east",1536,800);
                            auto &motor=cast[14];
                            motor.add(0,23);motor.add(266,370);motor.add(372,394);
                            motor.load(src,"MOTORX");
                            if(src.has(src.paths.art()+"stage-maps/MAP003-summit.png")) {
                                src.remaining+=1536*1440*4+256*1024;
                                rainSummit=src.image("stage-maps/MAP003-summit",1536,1440);
                                for(int i=0;i<=10;++i) {
                                    const std::string prefix=i<10?"000":"00";
                                    summitDoor[i]=src.image("objects/BACKST3/"+prefix+std::to_string(i));
                                }
                                fence=src.image("objects/BACKST3/0059");
                                warningSign=src.image("objects/BACKST3/0079");
                                if(src.has(src.paths.art()+"stage-maps/MAP004-entry.png"))loadCliff(src);
                            }
                        }
                    }
                }
            }
            for(int i=0;i<7;++i) {
                auto &a=rainArrows[i];
                a=src.image("objects/BACKST3/00"+std::to_string(18+i));
                // Turn the down-left arrow sequence uphill, preserving RGBA.
                for(int p=0;p<a.w*a.h/2;++p)for(int c=0;c<4;++c)
                    std::swap(a.pixels[4*p+c],a.pixels[4*(a.w*a.h-1-p)+c]);
            }
        }
        cast[10].add(0,23);cast[10].add(30,80);cast[10].add(380,390);
        cast[11].add(0,19);cast[11].add(30,120);cast[11].add(540,554);
        cast[10].load(src,"BOLTX");cast[11].load(src,"NUTX");
    }
    Image bossMap,bossSky;
    std::array<Image,6> cans;
    Layout bossLayout;
    Floor bossFloor;
    void loadBoss1(Source &src) {
        auto data=src.read(src.paths.raw()+"da5/MAPBOSS1.DAT",1504);
        require(data.size()==1504 && word(data,0)==30 && word(data,2)==25,formatError);
        bossFloor.load(src.read(src.paths.raw()+"da5/FLOORBS1.DAT",21012));
        require(bossFloor.cols==60 && bossFloor.rows==50 && bossFloor.base==300,formatError);
        src.remaining+=16*1024*1024;
        bossMap=src.image("stage-maps/MAPBOSS1",960,800);
        bossSky=src.image("backdrops/masters/BSWBACK1",1312,960);
        for(int i=0;i<6;++i)cans[i]=src.image("objects/B1BADAK1/009"+std::to_string(i));
        for(int offset:{0,1100}) {
            cast[9].add(offset,offset+35);cast[9].add(offset+37,offset+70);
            cast[9].add(offset+209,offset+245);cast[9].add(offset+247,offset+262);
            cast[9].add(offset+264,offset+286);cast[9].add(offset+288,offset+345);
            cast[9].add(offset+448,offset+562);
        }
        cast[9].add(592,659);
        cast[9].load(src,"HDDBOSS");
    }
    bool crossing=false;
    bool north=false;
    Motion moves[2];
    void load(Source src,Floor &floor) {
        auto mapData=src.read(src.paths.raw()+"da5/MAP000.DAT",1024*1024);
        require(word(mapData,0)==200 && word(mapData,2)==75 && mapData.size()==30004,formatError);
        floor.load(src.read(src.paths.raw()+"da5/FLOOR0.DAT",1024*1024));
        require(floor.cols==400 && floor.rows==150 && floor.base==300,formatError);
        map=src.image("stage-maps/MAP000",6400,2400);
        sky=src.image("backdrops/masters/ST1BACKA",1312,870);
        cast[0].add(0,60); cast[0].add(62,91);
        cast[1].add(0,28); cast[1].add(30,59);
        for(int i=0;i<2;++i) moves[i].load(src,cast[i],i==1);
        if(extended()) {
            for(int i=0;i<6;i++)
                stairs[i]=src.image("objects/BACKST1/00"+std::to_string(39+i));
        }
        cast[2].add(0,extended()?63:37);cast[2].add(250,291);cast[2].add(504,518);cast[2].add(550,580);
        stageEnemies=extended() && (src.has(src.paths.raw()+"da3/BTRANSX.MFM") ||
                                    src.has(src.paths.raw()+"da3/REGISTX.MFM"));
        if(stageEnemies) {
            cast[3].add(0,89);cast[3].add(112,123);cast[3].add(539,601);
            cast[4].add(0,53);cast[4].add(75,88);cast[4].add(314,339);
        } else {
            for(int i:{3,4}) {
                cast[i].add(0,38);cast[i].add(186,220);cast[i].add(398,414);
            }
        }
        const char *names[]={"CPULV1X","FANLV1X","DISCX",stageEnemies?"BTRANSX":"TRANSX",stageEnemies?"REGISTX":"TRANS2X"};
        // 0.7.6 contains both frame tables but lacks six pickup sprite parts.
        pickupFrames=src.has(src.paths.art()+"stage-maps/MAP002-saws.png");
        for(auto part:{"CPULV1X/0288","CPULV1X/0307","CPULV1X/0308","CPULV1X/0343",
                       "FANLV1X/0115","FANLV1X/0267"})
            pickupFrames=pickupFrames && src.has(src.paths.art()+"characters/"+part+".png");
        if(pickupFrames)for(int i:{0,1})cast[i].add(846,862);
        bool boss=src.has(src.paths.art()+"stage-maps/MAPBOSS1.png");
        if(boss) {
            cast[0].add(2104,2210);cast[1].add(2097,2197);
        }
        for(int i=0;i<5;++i)cast[i].load(src,names[i]);
        loadEntrance(src);
        if(boss) {
            require(terminalMap.w!=0,formatError);
            loadBoss1(src);
            if(src.has(src.paths.art()+"stage-maps/MAP003-entry.png"))loadRain(src);
        }
    }
};
}
