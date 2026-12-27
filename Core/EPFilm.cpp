#include "EPFilm.h"
#include <algorithm>
#include <array>
#include <cstring>
#include <fstream>
#include <vector>

namespace {
using Byte=uint8_t;
constexpr int width=320,height=200,area=width*height;
void require(bool test) { if(!test) throw 1; }
struct Reader {
    const Byte *data;
    size_t size;
    unsigned byte() {
        require(size>0); --size;
        return *data++;
    }
    unsigned word() { unsigned lo=byte(); return lo | (byte()<<8); }
    unsigned dword() { unsigned lo=word(); return lo | (word()<<16); }
    Reader take(size_t n) {
        require(n<=size); Reader sub{data,n}; data+=n; size-=n;
        return sub;
    }
};
struct Film {
    std::ifstream input;
    unsigned frames=0, tick=0, index=0;
    std::array<Byte,area> pixels{};
    std::array<std::array<Byte,4>,256> palette{};
    std::vector<Byte> compressed;
    void read(Byte *buffer, size_t n) {
        input.read(reinterpret_cast<char*>(buffer),std::streamsize(n));
        require(input.good());
    }
    explicit Film(const char *path):input(path,std::ios::binary) {
        Byte h[128];
        read(h,sizeof h);
        Reader r{h,sizeof h}; r.dword();
        require(r.word()==0xaf11);
        frames=r.word();
        require(frames>0 && frames<=2048 && r.word()==width && r.word()==height && r.word()==8);
        r.word(); tick=r.word(); require(tick>0 && tick<=70);
        for(auto &c:palette)c[3]=255;
    }
    void colors(Reader r,bool six) {
        unsigned n=r.word(), i=0;
        while(n--) {
            i+=r.byte(); unsigned count=r.byte();
            if (!count) count=256;
            require(i+count<=256);
            for(;count;--count,++i) for(unsigned k=0;k<3;++k) {
                unsigned v=r.byte();
                palette[i][k]=Byte(six?((v<<2)|(v>>4)):v);
            }
        }
    }
    void span(Reader &r,unsigned row,unsigned &x,unsigned count,bool repeat) {
        require(row<height && count>0 && x+count<=width);
        auto *dest=pixels.data()+row*width+x;
        if (repeat) std::memset(dest,int(r.byte()),count);
        else std::memcpy(dest,r.take(count).data,count);
        x+=count;
    }
    void brun(Reader r) {
        for(unsigned y=0;y<height;++y) {
            r.byte();
            unsigned x=0;
            while(x<width) {
                unsigned n=r.byte();
                span(r,y,x,n>=128?256-n:n,n<128);
            }
        }
    }
    void delta(Reader r) {
        unsigned y=r.word(), count=r.word();
        require(y+count<=height);
        for(;count;--count,++y) {
            unsigned packets=r.byte(),x=0;
            while(packets--) {
                x+=r.byte();
                unsigned n=r.byte();
                if(n) span(r,y,x,n>=128?256-n:n,n>=128);
                else require(x<=width);
            }
        }
    }
    bool next(Byte *rgba) {
        // The extra ring frame returns to frame zero. It is not part of playback.
        if(index>=frames)return false;
        Byte h[16];
        read(h,sizeof h);
        Reader frame{h,sizeof h};
        auto bytes=frame.dword();
        require(bytes>=sizeof h && bytes<=1024*1024 && frame.word()==0xf1fa);
        unsigned n=frame.word();
        compressed.resize(bytes-sizeof h);
        if(!compressed.empty())read(compressed.data(),compressed.size());
        Reader inputData{compressed.data(),compressed.size()};
        while(n--) {
            unsigned len=inputData.dword(), type=inputData.word();
            require(len>=6);
            // The final COPY chunk in these two films counts 4 header bytes
            // instead of 6. Accept only this exact case with a full frame left.
            if(type==16 && len==area+4 && n==0 && inputData.size==area) len+=2;
            auto chunk=inputData.take(len-6);
            switch(type) {
                case 4: case 11: colors(chunk,type==11); break;
                case 12: delta(chunk); break;
                case 13: pixels.fill(0); break;
                case 15: brun(chunk); break;
                case 16: std::memcpy(pixels.data(),chunk.take(area).data,area); break;
                default: throw 1;
            }
        }
        for(auto pixel:pixels) {
            std::memcpy(rgba,palette[pixel].data(),4);
            rgba+=4;
        }
        ++index;
        return true;
    }
};
}
extern "C" void *ep_film_open(const char *path) {
    if(!path)return nullptr;
    try { return new Film(path); } catch(...) { return nullptr; }
}
extern "C" int ep_film_frames(void *f) {return f?int(static_cast<Film*>(f)->frames):0;}
extern "C" int ep_film_ticks(void *f) {return f?int(static_cast<Film*>(f)->tick):0;}
extern "C" int ep_film_read(void *f,uint8_t *pixels,int capacity) {
    if(!f || !pixels || capacity<area*4)return -1;
    try {return static_cast<Film*>(f)->next(pixels)?1:0;} catch(...) {return -1;}
}
extern "C" void ep_film_close(void *f) { delete static_cast<Film*>(f); }
