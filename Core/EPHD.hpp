#pragma once
#include "EPStage.h"
#include "EPMap.hpp"
#include <cstdio>
#include <cstring>
#include <sstream>

namespace ep::hd {
constexpr auto formatError="HD 팩의 동작표 또는 이미지 규격을 확인하세요.";
constexpr auto missing="HD 팩에 필요한 파일이 없습니다. assets와 images가 있는 폴더를 선택하세요.";
constexpr auto raw="assets/assets/raw/";
constexpr auto meta="assets/assets/metadata/";
constexpr auto art="images/ImageResources/images/";

struct Image {
    int w=0,h=0;
    Bytes pixels;
};

struct Source {
    fs::path root;
    EPStagePNG decode;
    size_t remaining=112*1024*1024;
    // All names are fixed in the reader or integer indices from bounded tables.
    fs::path path(const std::string &name) const {
        auto p=root;
        for(const auto &part:fs::path(name).parent_path()) {
            p/=part;
            require(fs::is_directory(fs::symlink_status(p)),missing);
        }
        p/=fs::path(name).filename();
        require(fs::is_regular_file(fs::symlink_status(p)),missing);
        return p;
    }
    std::istringstream lines(const std::string &name) const {
        auto data=readFile(path(name),1024*1024);
        return std::istringstream(std::string(data.begin(),data.end()));
    }
    Image image(const std::string &name,int w=0,int h=0,Point crop={}) {
        auto p=path(std::string(art)+name+".png");
        std::array<uint8_t,24> hdr{};
        std::ifstream f(p,std::ios::binary);
        require(fs::file_size(p)<=32*1024*1024 && f.read((char*)hdr.data(),24) &&
            !std::memcmp(hdr.data(),"\211PNG\r\n\032\n\0\0\0\rIHDR",16),formatError);
        auto dim=[&](int i){
            require(!hdr[i] && !hdr[i+1],formatError);
            return hdr[i+2]*256+hdr[i+3];
        };
        int sw=dim(16),sh=dim(20);
        if(w) {
            require(w==6400 ? (sw==12800 && sh==4800) : (sw==3840 && sh==2546),formatError);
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
        require(decode(p.c_str(),sw,sh,crop.x,crop.y,w,h,out.pixels.data())==1,
                "HD 팩의 PNG를 읽지 못했습니다. 파일이 기기에 다운로드되었는지 확인하세요.");
        return out;
    }
};

struct Part { int id,x,y; };
using Frame=std::vector<Part>;
struct Bank {
    std::map<int,Frame> frames;
    std::map<int,Image> images;

    static Frame parse(const Bytes &data,int index) {
        require(data.size()>=30 && !std::memcmp(data.data(),"Frames of Sprite V1.2 ",22),formatError);
        auto count=dword(data,22),parts=dword(data,26);
        require(count<=4096 && parts<=65536 && unsigned(index)<count &&
                data.size()==30+7*count+6*parts,formatError);
        size_t at=30+7*index;
        unsigned n=data[at],start=dword(data,at+1);
        require(n && n<=48 && start<=parts && n<=parts-start,formatError);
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
    void load(Source &src,const std::string &name) {
        auto data=readFile(src.path(raw+("da3/"+name+".MFM")),1024*1024);
        std::map<int,Point> rects;
        if(name=="DISCX") {
            auto input=src.lines("images/ImageResources/docs/monster-render.tsv");
            std::string row;
            while(std::getline(input,row)) if(row.rfind("DISCX\t",0)==0) {
                std::istringstream line(row);
                int id,x,y,w,h;
                std::string tag,shape;
                require((line>>tag>>id>>shape>>x>>y>>w>>h) && shape=="rectangle" && !x && !y,formatError);
                rects[id]={w,h};
            }
        }
        for(auto &entry:frames) {
            entry.second=parse(data,entry.first);
            for(auto part:entry.second) {
                if(images.count(part.id)) continue;
                char label[16];
                std::snprintf(label,sizeof label,"/%04d",part.id);
                if(name=="DISCX") require(rects.count(part.id) && rects[part.id].x>0,formatError);
                images.emplace(part.id,src.image("characters/"+name+label,0,0,rects[part.id]));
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
struct Motion {
    std::vector<int> jump,rise;
    std::vector<Attack> attacks;
    void load(Source &src,Bank &bank,bool fan) {
        std::string row;
        auto input=src.lines(std::string(meta)+(fan?"fan-motion.txt":"cpu-motion.txt"));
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
        auto table=src.lines(std::string(meta)+"training-attack-profiles.txt");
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
    }
};
struct Pack {
    Image map,sky;
    Bank cast[5];
    Motion moves[2];
    void load(Source src,Floor &floor) {
        auto mapData=readFile(src.path(std::string(raw)+"da5/MAP000.DAT"),1024*1024);
        require(word(mapData,0)==200 && word(mapData,2)==75 && mapData.size()==30004,formatError);
        floor.load(readFile(src.path(std::string(raw)+"da5/FLOOR0.DAT"),1024*1024));
        require(floor.cols==400 && floor.rows==150 && floor.base==300,formatError);
        map=src.image("stage-maps/MAP000",6400,2400);
        sky=src.image("backdrops/masters/ST1BACKA",1312,870);
        cast[0].add(0,60); cast[0].add(62,91);
        cast[1].add(0,28); cast[1].add(30,59);
        for(int i=0;i<2;++i) moves[i].load(src,cast[i],i==1);
        cast[2].add(0,37);cast[2].add(250,291);cast[2].add(504,518);cast[2].add(550,580);
        for(int i:{3,4}) {
            cast[i].add(0,38);cast[i].add(186,220);cast[i].add(398,414);
        }
        const char *names[]={"CPULV1X","FANLV1X","DISCX","TRANSX","TRANS2X"};
        for(int i=0;i<5;++i)cast[i].load(src,names[i]);
    }
};
}
