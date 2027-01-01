#include "EPImport.h"
#include <zlib.h>
#ifdef __APPLE__
#include <CommonCrypto/CommonDigest.h>
#else
#include <openssl/evp.h>
#endif
#include <algorithm>
#include <array>
#include <chrono>
#include <cstdint>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <limits>
#include <map>
#include <stdexcept>
#include <string>
#include <vector>

namespace {
namespace fs = std::filesystem;
using U64 = uint64_t;
using Bytes = std::vector<unsigned char>;
using std::string;
constexpr size_t chunk = 256 * 1024;
struct Cancelled {};
void check(bool ok, const string &message = "ZIP 구조를 확인하세요.") {
    if (!ok) throw std::runtime_error(message);
}
struct Digest {
#ifdef __APPLE__
    CC_SHA256_CTX state;
    Digest() { check(CC_SHA256_Init(&state) == 1); }
    void update(const void *p, size_t n) { check(CC_SHA256_Update(&state, p, (CC_LONG)n) == 1); }
    void finish(unsigned char *out) { check(CC_SHA256_Final(out, &state) == 1); }
#else
    EVP_MD_CTX *state = EVP_MD_CTX_new();
    Digest() { check(state && EVP_DigestInit_ex(state, EVP_sha256(), nullptr) == 1); }
    ~Digest() { EVP_MD_CTX_free(state); }
    void update(const void *p, size_t n) { check(EVP_DigestUpdate(state, p, n) == 1); }
    void finish(unsigned char *out) { check(EVP_DigestFinal_ex(state, out, nullptr) == 1); }
#endif
    string hex() {
        unsigned char digest[32];
        finish(digest);
        const char *alphabet = "0123456789abcdef";
        string s;
        for (auto v : digest) { s += alphabet[v >> 4]; s += alphabet[v & 15]; }
        return s;
    }
};
struct Meter {
    EPProgress progress;
    void *context;
    U64 done = 0, total = 0;
    std::chrono::steady_clock::time_point last{};
    void report(const string &name, bool force = false) {
        auto now = std::chrono::steady_clock::now();
        if (!force && now - last < std::chrono::milliseconds(90)) return;
        last = now;
        if (progress && progress(context, name.c_str(), done, total)) throw Cancelled{};
    }
};
struct Entry {
    string hash, original;
    U64 size = 0, offset = 0, packed = 0;
    unsigned method = 0, flags = 0, crc = 0;
};
using Entries = std::map<string,Entry>;
bool safe(const string &name) {
    if (name.empty() || name[0]=='/' || name.find_first_of("\\:") != string::npos ||
        name.find('\0') != string::npos || name.find("//") != string::npos) return false;
    auto full = "/" + name + "/";
    return full.find("/../")==string::npos && full.find("/./")==string::npos;
}
Entries manifestAt(const char *path, Meter &meter) {
    Entries items;
    std::ifstream f(path);
    string line;
    const string invalid = "설치 목록을 읽을 수 없습니다.";
    while (std::getline(f, line)) {
        if (!line.empty() && line.back()=='\r') line.pop_back();
        auto a = line.find('\t'), b = line.find('\t', a+1);
        check(a > 0 && a <= 12 && b == a+65 && b < line.size() &&
              line.find_first_not_of("0123456789") == a, invalid);
        string name = line.substr(b+1);
        Entry entry;
        entry.hash = line.substr(a+1,64);
        entry.size = std::stoull(line.substr(0,a));
        check(safe(name) && name.back()!='/' && entry.size <= (8ULL<<30) &&
              entry.hash.find_first_not_of("0123456789abcdef")==string::npos &&
              items.emplace(name,entry).second, invalid);
        meter.total += entry.size;
    }
    check(f.eof() && !items.empty() && meter.total > 0 && items.size()<=1024, invalid);
#ifndef EP_TEST_FIXTURES
    check((items.size()==260 && meter.total==4440402993ULL) ||
          (items.size()==259 && (meter.total==4437520696ULL || meter.total==4432831677ULL)) ||
          (items.size()==5 && meter.total==101893086ULL), invalid);
#endif
    return items;
}
// Size selects a candidate manifest only. Always verify the whole edition
// together so a mix of 1.0 and 1.1 files cannot pass the initial import.
constexpr U64 pc11CacheSize=43068665;
constexpr auto cacheName="Play/Remaster/packs/cache.pak";
bool isPC11Folder(fs::path root,bool external) {
    if(!external)root/="Play";
    if(!fs::is_directory(fs::symlink_status(root)))return false;
    for(auto part:{"Remaster","packs","cache.pak"}) {
        root/=part;
        if(fs::is_symlink(fs::symlink_status(root)))return false;
    }
    return fs::is_regular_file(root) && fs::file_size(root)==pc11CacheSize;
}
U64 le(const Bytes &b, size_t off, size_t n) {
    check(off<=b.size() && n<=b.size()-off && n<=8);
    U64 result = 0;
    for (size_t i=0; i<n; ++i) result |= U64(b[off+i]) << (8*i);
    return result;
}
struct Archive {
    // A ZIP disk offset is relative to one part. Read across parts directly,
    // keeping a single stream open, with no 4 GB intermediate file.
    std::ifstream file;
    std::vector<fs::path> paths;
    std::vector<U64> base;
    U64 size=0, start=0, position=0;
    size_t current=std::numeric_limits<size_t>::max();
    explicit Archive(const char *path) {
        fs::path last(path);
        check(fs::is_regular_file(last), "ZIP을 열 수 없습니다. 파일을 먼저 기기에 내려받으세요.");
        size=fs::file_size(last);
        check(size>=22 && size<=(16ULL<<30));
        paths.push_back(last);
        base.push_back(0);
    }
    void openParts(size_t total) {
        check(total>=1 && total<=99, "분할 파일 수가 올바르지 않습니다.");
        if (total==1) return;
        fs::path last=paths.front();
        file.close();
        current=std::numeric_limits<size_t>::max();
        size=0; paths.clear(); base.clear();
        for (size_t i=1;i<=total;++i) {
            fs::path path=last;
            if (i<total) {
                string num=(i<10 ? "0" : "")+std::to_string(i);
                path.replace_extension(".z"+num);
                if (!fs::is_regular_file(path)) path.replace_extension(".Z"+num);
                check(fs::is_regular_file(path), "분할 파일 .z"+num+"을 찾지 못했습니다. 분할 파일 "+std::to_string(total)+"개가 든 폴더를 선택하세요.");
            }
            U64 length=fs::file_size(path);
            check(length>0 && length<=(16ULL<<30)-size);
            paths.push_back(path); base.push_back(size); size+=length;
        }
    }
    U64 absolute(U64 disk,U64 offset) const {
        check(disk<base.size());
        auto limit=disk+1<base.size()?base[disk+1]:size;
        check(offset<limit-base[disk]);
        return base[disk]+offset;
    }
    void seek(U64 at) {
        check(at<=size);
        position=at;
        size_t i=size_t(std::upper_bound(base.begin(),base.end(),at)-base.begin()-1);
        if (i!=current) {
            if (file.is_open()) file.close();
            file.clear();
            file.open(paths[i],std::ios::binary);
            check(file.good(),"분할 파일을 열 수 없습니다. 파일 앱에서 기기에 내려받으세요.");
            current=i;
        }
        file.seekg(static_cast<std::streamoff>(at-base[i]));
        check(file.good());
    }
    void read(void *out, size_t n) {
        check(n<=size-position);
        char *dest=static_cast<char*>(out);
        while (n) {
            auto limit=current+1<base.size()?base[current+1]:size;
            if (position==limit) { seek(position); continue; }
            size_t count=(size_t)std::min<U64>(n,limit-position);
            file.read(dest,std::streamsize(count));
            check(file.good(),"ZIP을 끝까지 읽지 못했습니다.");
            dest+=count; position+=count; n-=count;
        }
    }
    Bytes take(U64 off, size_t n) {
        check(n <= 262144 && off<=size && n<=size-off);
        seek(off);
        Bytes v(n); read(v.data(),n); return v;
    }
    // Read only the central directory and local headers. Never use ZIP
    // path strings to choose a destination. Every write uses the bundled TSV.
    void index(Entries &items, const fs::path &manifest, Meter &meter) {
        std::map<string,U64> lengths;
        auto tail = take(size-std::min<U64>(size,65557),std::min<U64>(size,65557));
        size_t end = tail.size()-22;
        while (le(tail,end,4)!=0x06054b50 || end+22+le(tail,end+20,2)!=tail.size()) {
            check(end>0,"ZIP의 끝을 찾지 못했습니다. 마지막 .zip 파일을 확인하세요.");
            --end;
        }
        U64 finalDisk=le(tail,end+4,2), cdDisk=le(tail,end+6,2);
        check(finalDisk<99 && cdDisk==finalDisk && le(tail,end+8,2)==le(tail,end+10,2),
              "마지막 ZIP에 파일 목록이 모두 있어야 합니다.");
        openParts(size_t(finalDisk+1));
        U64 footer = size-tail.size()+end;
        U64 count=le(tail,end+10,2), length=le(tail,end+12,4);
        start=le(tail,end+16,4);
        bool has64=end>=20 && le(tail,end-20,4)==0x07064b50;
        if (has64 || count==65535 || length==0xffffffff || start==0xffffffff) {
            check(footer>=20);
            auto loc=take(footer-20,20);
            check(le(loc,0,4)==0x07064b50 && le(loc,4,4)==finalDisk && le(loc,16,4)==finalDisk+1);
            footer=absolute(finalDisk,le(loc,8,8));
            auto head=take(footer,56);
            check(le(head,0,4)==0x06064b50 && le(head,4,8)>=44 &&
                  le(head,16,4)==finalDisk && le(head,20,4)==cdDisk &&
                  le(head,24,8)==le(head,32,8));
            count=le(head,32,8); length=le(head,40,8); start=le(head,48,8);
        }
        start=absolute(cdDisk,start);
        check(count<=1024 && start<=footer && length<=footer-start && length<=(32ULL<<20));
        U64 pos=start;
        for (U64 i=0;i<count;++i) {
            auto h=take(pos,46);
            check(le(h,0,4)==0x02014b50 && le(h,34,2)<base.size());
            size_t nameSize=le(h,28,2), extraSize=le(h,30,2);
            check(nameSize>0 && nameSize<=4096);
            auto bytes=take(pos+46,nameSize+extraSize);
            pos+=46+nameSize+extraSize+le(h,32,2);
            check(pos<=start+length);
            string original(bytes.begin(),bytes.begin()+nameSize), name=original;
            std::replace(name.begin(),name.end(),'\\','/');
            check(safe(name),"허용되지 않는 경로가 있습니다.");
            const string prefix="EPv1.0.2612211015/";
            if (name.compare(0,prefix.size(),prefix)==0) name.erase(0,prefix.size());
            const string pcPrefix="PoppleHD-V1.0/";
            if (name.compare(0,pcPrefix.size(),pcPrefix)==0) name.erase(0,pcPrefix.size());
            const string pc11Prefix="PoppleHD-V1.1.261231/";
            if (name.compare(0,pc11Prefix.size(),pc11Prefix)==0) name.erase(0,pc11Prefix.size());
            if (name=="\xc0\xd0\xbe\xee\xc1\xd6\xbc\xbc\xbf\xe4.txt" ||
                name=="읽어주세요.txt") name="읽어주세요.txt";
            auto it=items.find(name);
            if (it==items.end()) continue;
            auto &e=it->second;
            check(e.original.empty(),"중복된 파일 • "+name);
            e.original=original; e.flags=(unsigned)le(h,8,2); e.method=(unsigned)le(h,10,2);
            e.crc=(unsigned)le(h,16,4);
            check(!(e.flags & 0x41) && (e.method==0 || e.method==8),
                  "암호 없이 저장 또는 Deflate 방식으로 압축한 ZIP이 필요합니다.");
            check((le(h,38,4)>>28)!=10,"심볼릭 링크는 지원하지 않습니다.");
            e.offset=le(h,42,4); e.packed=le(h,20,4);
            U64 raw=le(h,24,4);
            if (raw==0xffffffff || e.packed==0xffffffff || e.offset==0xffffffff) {
                size_t p=nameSize;
                while (p+4<=bytes.size() && le(bytes,p,2)!=1) p+=4+le(bytes,p+2,2);
                check(p+4<=bytes.size() && le(bytes,p,2)==1);
                size_t stop=p+4+le(bytes,p+2,2); p+=4;
                check(stop<=bytes.size());
                for (U64 *v : {&raw,&e.packed,&e.offset}) if (*v==0xffffffff) {
                    check(p+8<=stop); *v=le(bytes,p,8); p+=8;
                }
            }
            e.offset=absolute(le(h,34,2),e.offset);
            lengths.emplace(name,raw);
        }
        check(pos==start+length);
        auto cache=lengths.find(cacheName);
        if(manifest.filename()=="pcfiles.tsv" && cache!=lengths.end() && cache->second==pc11CacheSize) {
            meter.total=0;
            auto next=manifestAt((manifest.parent_path()/"pc11.tsv").c_str(),meter);
            check(next.size()==items.size());
            for(auto &[name,e]:items) {
                const auto &record=next.at(name);
                e.size=record.size;e.hash=record.hash;
            }
        }
        size_t missing=0; string first;
        for (auto &pair:items) {
            auto &e=pair.second;
            if (e.original.empty()) {
                if (!missing++) first=pair.first;
                continue;
            }
            check(lengths.at(pair.first)==e.size,"파일 크기가 다릅니다 • "+pair.first);
            check(e.packed<=e.size+67108864 && (e.method!=0 || e.packed==e.size));
            auto local=take(e.offset,30);
            check(le(local,0,4)==0x04034b50 && le(local,6,2)==e.flags &&
                  le(local,8,2)==e.method && le(local,26,2)==e.original.size());
            auto name=take(e.offset+30,e.original.size());
            check(string(name.begin(),name.end())==e.original);
            e.offset+=30+e.original.size()+le(local,28,2);
            check(e.offset<=start && e.packed<=start-e.offset);
        }
        check(!missing,std::to_string(missing)+"개 파일 누락 • "+first+"\n원본 ZIP 버전을 확인하세요.");
    }
};
struct Inflater {
    z_stream s{};
    Inflater() { check(inflateInit2(&s,-MAX_WBITS)==Z_OK,"압축 해제를 시작할 수 없습니다."); }
    ~Inflater() { inflateEnd(&s); }
};
// Do not enumerate or copy unrelated files. Check all components, including
// subdirectories, before processing a multi-gigabyte file from a provider.
Entries externalFiles(const Entries &all, const fs::path &play, Meter &meter) {
    Entries result;
    meter.total=0;
    check(fs::is_directory(fs::symlink_status(play)), "Play 폴더를 열 수 없습니다.");
    for (const auto &pair:all) {
        if (pair.first.compare(0,5,"Play/")!=0 || pair.first=="Play/Remaster/game-settings.ini") continue;
        auto name=pair.first.substr(5);
        auto current=play;
        for (const auto &part:fs::path(name)) {
            current/=part;
            auto st=fs::symlink_status(current);
            check(!fs::is_symlink(st), "폴더 연결에서 링크 파일은 지원하지 않습니다 • "+name);
            check(fs::exists(st), "파일 누락 • "+name);
        }
        check(fs::is_regular_file(current) && fs::file_size(current)==pair.second.size,
              "파일 크기가 다릅니다 • "+name);
        result.emplace(name,pair.second);
        meter.total+=pair.second.size;
    }
    check(!result.empty(), "Play 폴더의 데이터가 없습니다.");
    return result;
}
void process(Entries &items, Meter &meter, Archive *zip, const fs::path &root) {
    Bytes in(chunk), out(chunk);
    for (const auto &item : items) {
        const auto &name=item.first;
        const auto &e=item.second;
        auto path=root/name;
        Digest digest;
        U64 used=0;
        uLong crc=crc32(0,Z_NULL,0);
        meter.report(name);
        std::ofstream dest;
        auto consume=[&](const unsigned char *p, size_t n) {
            check(n<=e.size-used, "크기 초과 • "+name);
            if (zip) {
                dest.write(reinterpret_cast<const char*>(p),std::streamsize(n));
                check(dest.good(),"저장 실패 • 여유 공간을 확인하세요.");
                crc=crc32(crc,p,(uInt)n);
            }
            digest.update(p,n);
            used+=n; meter.done+=n;
            meter.report(name);
        };
        if (zip) {
            fs::create_directories(path.parent_path());
            dest.open(path,std::ios::binary | std::ios::trunc);
            check(dest.good(),"저장 실패 • "+name);
            zip->seek(e.offset);
            U64 left=e.packed;
            if (e.method==0) {
                while (left) {
                    auto n=(size_t)std::min<U64>(in.size(),left);
                    zip->read(in.data(),n); left-=n; consume(in.data(),n);
                }
            } else {
                Inflater decoder;
                auto &s=decoder.s;
                for (;;) {
                    if (!s.avail_in && left) {
                        auto n=(size_t)std::min<U64>(in.size(),left);
                        zip->read(in.data(),n); left-=n;
                        s.next_in=in.data(); s.avail_in=(uInt)n;
                    }
                    auto before=s.avail_in;
                    s.next_out=out.data(); s.avail_out=(uInt)out.size();
                    int rc=inflate(&s,Z_NO_FLUSH);
                    size_t n=out.size()-s.avail_out;
                    if (n) consume(out.data(),n);
                    if (rc==Z_STREAM_END) break;
                    check(rc==Z_OK && (n || before!=s.avail_in),"압축 해제 실패 • "+name);
                    if (!n) meter.report(name);
                }
                check(!left && !s.avail_in,"압축 크기 오류 • "+name);
            }
            dest.close();
            check(dest.good(),"저장 실패 • "+name);
            check(crc==e.crc,"CRC 불일치 • "+name);
        } else {
            check(fs::is_regular_file(fs::symlink_status(path)) && fs::file_size(path)==e.size,
                  "파일 누락 또는 크기 오류 • "+name);
            std::ifstream source(path,std::ios::binary);
            while (used<e.size) {
                size_t n=(size_t)std::min<U64>(in.size(),e.size-used);
                source.read(reinterpret_cast<char*>(in.data()),std::streamsize(n));
                check(source.good(),"읽기 실패 • "+name);
                consume(in.data(),n);
            }
        }
        check(used==e.size && digest.hex()==e.hash,"SHA-256 불일치 • "+name);
    }
    meter.report("검증 완료",true);
}
} // namespace

static int runImport(const char *manifest, const char *sourceZIP, const char *directory,
                     EPProgress progress, void *context, char *error, int errorCapacity,
                     bool external, bool sizesOnly, bool sourceFolder=false) {
    bool created=false;
    int code=1;
    auto fail=[&](const char *why) {
        if (error && errorCapacity>0) std::snprintf(error,(size_t)errorCapacity,"%s",why);
    };
    try {
        check(manifest && directory && *directory,"경로를 확인하세요.");
        Meter meter{progress,context};
        fs::path selected=manifest;
        if(!sourceZIP && !sourceFolder && selected.filename()=="pcfiles.tsv" &&
           isPC11Folder(directory,external))selected=selected.parent_path()/"pc11.tsv";
        auto entries=manifestAt(selected.c_str(),meter);
        if (sourceFolder) {
            // The unbundled remaster has no PAK files or Windows stage app.
            // The Play root and audio still match the PC manifest exactly.
            check(external && entries.size()==259,"PC판 설치 목록을 확인하세요.");
            for(auto it=entries.begin();it!=entries.end();) {
                const auto &name=it->first;
                if(name.rfind("Play/",0)==0 && (name.find('/',5)==string::npos ||
                   name.rfind("Play/Remaster/assets/audio/",0)==0))++it;
                else it=entries.erase(it);
            }
            check(entries.size()==142,"PC판 소스 폴더의 검사 목록이 잘못되었습니다.");
        }
        if (external) {
            entries=externalFiles(entries,directory,meter);
            if (sizesOnly) return 0;
        }
        meter.report(sourceZIP ? "ZIP 검사" : "데이터 검사",true);
        if (sourceZIP && !external) {
            Archive zip(sourceZIP);
            zip.index(entries,selected,meter);
            check(fs::create_directory(directory),"임시 폴더를 만들 수 없습니다.");
            created=true;
            std::error_code ec;
            auto space=fs::space(directory,ec);
            const bool small=meter.total<=102000000ULL;
            check(!ec && space.available>=meter.total+(small?98000000ULL:1500000000ULL),
                  small ? "기기에 약 200MB의 여유 공간을 확보하세요." :
                          "기기에 약 6GB의 여유 공간을 확보하세요. ZIP 저장 공간은 별도입니다.");
            process(entries,meter,&zip,directory);
        } else {
            process(entries,meter,nullptr,directory);
        }
        return 0;
    } catch (const Cancelled &) {
        fail("작업을 취소했습니다."); code=2;
    } catch (const fs::filesystem_error &) {
        fail("저장 공간과 파일 접근 권한을 확인하세요.");
    } catch (const std::exception &e) {
        fail(e.what());
    } catch (...) {
        fail("처리 중 오류가 발생했습니다.");
    }
    if (created) {
        std::error_code ec;
        fs::remove_all(directory,ec);
    }
    return code;
}

extern "C" int ep_process(const char *manifest, const char *sourceZIP, const char *directory,
                         EPProgress progress, void *context, char *error, int errorCapacity) {
    return runImport(manifest,sourceZIP,directory,progress,context,error,errorCapacity,false,false);
}

extern "C" int ep_check_play(const char *manifest, const char *play, int sizesOnly,
                            EPProgress progress, void *context, char *error, int errorCapacity) {
    return runImport(manifest,nullptr,play,progress,context,error,errorCapacity,true,sizesOnly!=0);
}

extern "C" int ep_check_source_play(const char *manifest,const char *play,int sizesOnly,
                                   EPProgress progress,void *context,char *error,int errorCapacity) {
    return runImport(manifest,nullptr,play,progress,context,error,errorCapacity,true,sizesOnly!=0,true);
}
