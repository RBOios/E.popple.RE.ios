#pragma once
#include <algorithm>
#include <array>
#include <cstdint>
#include <filesystem>
#include <fstream>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace ep {
using Bytes=std::vector<uint8_t>;
namespace fs=std::filesystem;
inline void require(bool ok,const char *why="PC판의 MAP000 배치 정보를 읽지 못했습니다.") {
    if (!ok) throw std::runtime_error(why);
}
inline uint16_t word(const Bytes &b,size_t i) {
    require(i<=b.size() && b.size()-i>=2);
    return uint16_t(b[i]) | uint16_t(b[i+1])<<8;
}
inline uint32_t dword(const Bytes &b,size_t i) {
    return uint32_t(word(b,i)) | (uint32_t(word(b,i+2))<<16);
}
inline Bytes readFile(const fs::path &path,size_t limit) {
    require(fs::is_regular_file(fs::symlink_status(path)),"게임 파일을 확인하세요. Play 폴더에서 파일을 읽지 못했습니다.");
    auto n=fs::file_size(path);
    require(n && n<=limit,"게임 파일 크기를 확인하세요.");
    std::ifstream f(path,std::ios::binary);
    Bytes bytes(n);
    require(f.read(reinterpret_cast<char*>(bytes.data()),n).good() && f.peek()==EOF,"파일을 끝까지 읽지 못했습니다.");
    return bytes;
}

struct Point { int x=0,y=0; };
enum class Kind { Disc, Trans, Stander, Capacitor, Belt, Scrap, Gate, Diod, Tracer, Condens };
struct Placement { Kind type; Point at; };
struct EnemyStep {
    int frame,advance;
    bool live;
};
struct GroundPatterns {
    std::array<EnemyStep,42> trans{};
    std::array<EnemyStep,16> stander{};
    std::array<int,23> transHurt{};
    std::array<int,30> standerHurt{};
    void load(const Bytes &b,size_t data) {
        // Tables referenced by Trans1.process and Stander1.process in the
        // verified MAP000 build. Never interpret a motion byte as code.
        auto live=[](int flags){require(flags==1 || flags==3);return flags==3;};
        for(size_t i=0;i<trans.size();++i) {
            int frame=b.at(data+0x1c1c+i),advance=b.at(data+0x1c74+i);
            require(frame>=64 && frame<=89 && advance<=1);
            trans[i]={frame,advance,live(b.at(data+0x1c48+i))};
        }
        for(size_t i=0;i<stander.size();++i)
            stander[i]={int(i),0,live(b.at(data+0x14b8+i))};
        for(size_t i=0;i<transHurt.size();++i) {
            int n=b.at(data+0x1cc8+i);
            require(n>=112 && n<=123);
            transHurt[i]=n;
        }
        for(size_t i=0;i<standerHurt.size();++i) {
            int n=word(b,data+0x1570+2*i);
            require(n>=75 && n<=88);
            standerHurt[i]=n;
        }
    }
};
struct Layout {
    Point min, max, view, back, gate;
    bool second=false,third=false,bossRoom=false,rain=false,cliff=false;
    std::vector<Placement> placed;
    std::array<uint8_t,128> slopes{};
    int width=3200, height=1200; // Fallback bounds for the playable corridor.
    GroundPatterns patterns{};
};

// Only called after matching the supplied retail build. Read two LE objects
// through their page map and locate the Watcom public symbol records.
// Addresses are file offsets only. No code is dispatched or patched.
struct Retail {
    const Bytes &bytes;
    size_t code=0,data=0,debug=0;
    explicit Retail(const Bytes &b):bytes(b) {
        require(word(b,0)==0x5a4d);
        const size_t le=dword(b,60);
        require(dword(b,le)==0x454c && dword(b,le+0x28)==4096 && dword(b,le+0x44)==2);
        auto object=le+dword(b,le+0x40), pages=le+dword(b,le+0x48);
        auto base=dword(b,le+0x80);
        auto offset=[&](int n){
            size_t row=object+n*24;
            auto first=dword(b,row+12),count=dword(b,row+16);
            require(first>0 && count>0 && count<=1024);
            for(unsigned p=0;p<count;++p) {
                size_t slot=pages+(first-1+p)*4;
                auto v=dword(b,slot);
                require((v>>24)==0 && (((v&255)<<16)|(v&0xff00)|((v>>16)&255))==first+p);
            }
            return size_t(base)+4096ULL*(first-1);
        };
        code=offset(0); data=offset(1);
        debug=base+4096ULL*(dword(b,le+0x14)-1)+dword(b,le+0x2c);
        require(code<data && data<debug && debug<b.size());
    }
    uint32_t symbol(const std::string &name,int segment=1) const {
        const auto tag="W?"+name+"$";
        auto it=std::search(bytes.begin()+debug,bytes.end(),tag.begin(),tag.end());
        require(it!=bytes.end());
        const auto pos=size_t(it-bytes.begin());
        require(pos>=10 && word(bytes,pos-6)==segment && bytes[pos-1]>=tag.size());
        auto addr=dword(bytes,pos-10);
        require(addr<(segment==1?data-code:debug-data));
        return addr;
    }
    Layout load() const {
        Layout layout;
        layout.patterns.load(bytes,data);
        size_t init=code+symbol("initViewPlayerStage0");
        auto number=[&](size_t at,uint8_t op) {
            require(bytes.at(at)==op);
            auto n=dword(bytes,at+1);
            require(n<8192);
            return int(n);
        };
        layout.view={number(init+17,0xbb),number(init+22,0xb9)};
        layout.back={number(init+27,0xbe),number(init+32,0xbf)};
        layout.min={number(init+76,0xba),number(init+71,0xbb)};
        layout.max={number(init+109,0xba),number(init+104,0xbb)};
        for(int i=0;i<2;++i) {
            size_t at=data+symbol(i?"BlockType2":"BlockType1",2);
            require(at+64<=debug);
            std::copy_n(bytes.begin()+at,64,layout.slopes.begin()+64*i);
        }
        const std::map<uint32_t,Kind> types={
            {symbol("$ct:Disc1"),Kind::Disc},{symbol("$ct:Trans1"),Kind::Trans},
            {symbol("$ct:Stander1"),Kind::Stander},{symbol("$ct:ExpCondenser"),Kind::Capacitor},
            {symbol("$ct:ConveyerController"),Kind::Belt},{symbol("$ct:Trash1"),Kind::Scrap},
            {symbol("$ct:StageGate"),Kind::Gate}
        };
        size_t first=code+symbol("createObjects0"),end=code+symbol("createObjects1");
        require(end>first && end-first<=8192);
        // The verified build stores each x/y pair just before a named
        // constructor reference. Different save-state branches share positions.
        for(size_t p=first+10;p+5<=end;++p) {
            if(bytes[p]!=0xe8) continue;
            uint32_t target=uint32_t(p-code+5)+dword(bytes,p+1);
            auto match=types.find(target);
            if(match==types.end()) continue;
            size_t pair=p;
            if(bytes[p-2]==0x31 && bytes[p-1]==0xc9) pair-=2;
            Point at{number(pair-5,0xba),number(pair-10,0xbb)};
            auto kind=match->second;
            const auto &v=layout.placed;
            if(std::any_of(v.begin(),v.end(),[&](const Placement &a){
                return kind==a.type && a.at.x==at.x && a.at.y==at.y;
            })) continue;
            layout.placed.push_back({kind,at});
            if(kind==Kind::Gate)layout.gate=at;
        }
        require(layout.placed.size()==41 && layout.gate.x>layout.min.x);
        return layout;
    }
};

// Unpacked original terrain, when provided by a development data directory.
// Two little-endian elevations and three attributes per 8x8 cell.
struct Floor {
    int cols=0,rows=0,base=0;
    Bytes data;
    void load(Bytes input) {
        int x=int(dword(input,0)),y=int(dword(input,4)),z=int(dword(input,8));
        require(x>0 && y>0 && x<=4096 && y<=4096 && z>=0 && z<8192 &&
                input.size()==12+size_t(x)*y*7,"FLOOR 지형 파일 형식을 확인하세요.");
        cols=x; rows=y; base=z; data=std::move(input);
    }
    int heightAt(int x,int y,const Layout &layout) const {
        if(x<0 || x>=cols*8)return 1;
        if(y<0 || y>=rows*8)return 9999;
        size_t cell=12+7*size_t(y/8*cols+x/8);
        int a=word(data,cell);
        if(a&0x8000)return a&0x7fff;
        int which=(a&0x4000)?0:64;
        int index=layout.slopes[which+8*(y%8)+x%8];
        require(index<=1);
        return word(data,cell+2*index)&(which?0x1fff:0x3fff);
    }
};
struct Camera {
    int x,y,backX,backY;
    void follow(int px,int py,int width,int height,bool second=false) {
        const int dx=px-x,dy=py-y;
        for(int t:{100,90,80,40}) x-=dx<t;
        for(int t:{220,230,240,280}) x+=dx>t;
        for(int t:{85,75,55,30}) y-=dy<t;
        for(int t:{160,170,180,190}) y+=dy>t;
        x=std::clamp(x,second?0:1112,width-(second?324:322));
        y=std::clamp(y,0,height-200);
        backX=16+(x/4)%320;
        backY=std::max(second?18:70,98-y/12);
    }
};
}
