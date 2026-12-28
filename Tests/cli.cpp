#include "../Core/EPImport.h"
#include <cstdlib>
#include <cstdio>
#include <string>
static int update(void *ctx, const char *, uint64_t done, uint64_t total) {
    auto &last=*static_cast<uint64_t*>(ctx);
    if (done<last || done>total || !total) std::abort();
    last=done;
    return std::getenv("EP_CANCEL") && done>0;
}
int main(int argc, char **argv) {
    if (argc!=4) return 3;
    uint64_t last=0;
    char error[2048]={};
    std::string mode=argv[2];
    int status=mode=="--source"
        ? ep_check_source_play(argv[1],argv[3],0,update,&last,error,sizeof(error))
        : (mode=="--play" || mode=="--sizes")
        ? ep_check_play(argv[1],argv[3],mode=="--sizes",update,&last,error,sizeof(error))
        : ep_process(argv[1],mode=="-"?nullptr:argv[2],argv[3],update,&last,error,sizeof(error));
    if (status) std::fprintf(stderr,"%s\n",error);
    else std::printf("OK %llu\n",(unsigned long long)last);
    return status;
}
