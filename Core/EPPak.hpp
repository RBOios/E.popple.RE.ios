#pragma once
#include "EPMap.hpp"
#include <cstring>
#include <zlib.h>

namespace ep::hd {
// EPPAK01. The directory is prefixed with count, byte length and CRC32.
// Records are name length, stored size, decoded size, CRC32, ASCII name.
// Payloads are contiguous, either raw or one complete zlib stream per record.
// No names from the archive are ever used as paths on the device.
class Pak {
    static constexpr auto invalid="EP Port HD PAK 파일을 확인하세요. 형식이 다르거나 파일이 손상되었습니다.";
    struct Record { size_t offset,stored,size; uint32_t checksum; };
    std::map<std::string,Record> files;
    mutable std::ifstream file;
    static uint32_t crc(const Bytes &b) {
        return uint32_t(crc32(0,b.data(),static_cast<uInt>(b.size())));
    }
    Bytes readAt(size_t offset,size_t n) const {
        Bytes data(n);
        file.seekg(std::streamoff(offset));
        require(bool(file.read(reinterpret_cast<char*>(data.data()),std::streamsize(n))),invalid);
        return data;
    }
public:
    explicit Pak(const fs::path &path) {
        require(fs::is_regular_file(fs::symlink_status(path)),invalid);
        auto length=fs::file_size(path);
        require(length>=20 && length<=514u*1024*1024,invalid);
        file.open(path,std::ios::binary);
        auto header=readAt(0,20);
        require(!std::memcmp(header.data(),"EPPAK01",8),invalid);
        size_t count=dword(header,8),size=dword(header,12);
        require(count && count<=8192 && size>=count*15 && size<=2*1024*1024 && size<=length-20,invalid);
        auto table=readAt(20,size);
        require(crc(table)==dword(header,16),invalid);
        size_t pos=0,offset=20+size,total=0;
        for(size_t i=0;i<count;i++) {
            require(size-pos>=14,invalid);
            size_t n=word(table,pos),stored=dword(table,pos+2),raw=dword(table,pos+6);
            uint32_t checksum=dword(table,pos+10);
            pos+=14;
            require(n && n<=240 && n<=size-pos && stored && stored<=raw && raw<=32*1024*1024 &&
                    stored<=length-offset && raw<=512*1024*1024-total,invalid);
            std::string name(reinterpret_cast<const char*>(table.data()+pos),n);
            require((name.rfind("assets/",0)==0 || name.rfind("images/",0)==0) &&
                    name.find_first_not_of("abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ0123456789._-/")==std::string::npos &&
                    name.find("/.")==std::string::npos && name.find("//")==std::string::npos &&
                    name.back()!='/',invalid);
            require(files.emplace(name,Record{offset,stored,raw,checksum}).second,invalid);
            pos+=n;offset+=stored;total+=raw;
        }
        require(pos==size && length==offset,invalid);
    }
    bool has(const std::string &name) const {return files.count(name)!=0;}
    Bytes read(const std::string &name,size_t limit) const {
        const auto it=files.find(name);
        require(it!=files.end() && it->second.size<=limit,invalid);
        const auto &r=it->second;
        auto bytes=readAt(r.offset,r.stored);
        if(r.stored!=r.size) {
            Bytes decoded(r.size);
            uLongf n=r.size;
            uLong input=r.stored;
            require(uncompress2(decoded.data(),&n,bytes.data(),&input)==Z_OK &&
                    n==r.size && input==r.stored,invalid);
            bytes.swap(decoded);
        }
        require(crc(bytes)==r.checksum,invalid);
        return bytes;
    }
    void verify() const {
        for(const auto &item:files)read(item.first,32*1024*1024);
    }
};
}
