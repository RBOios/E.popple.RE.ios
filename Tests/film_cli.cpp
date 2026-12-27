#include "../Core/EPFilm.h"
#include <cstdio>
int main(int argc,char** argv) {
    if(argc!=2)return 1;
    void *film=ep_film_open(argv[1]);
    if(!film)return 2;
    unsigned char out[320*200*4];
    int count=ep_film_frames(film);
    std::fprintf(stderr,"%d frames, %d ticks\n",count,ep_film_ticks(film));
    int rc=0;
    for(int i=0;i<count;++i) {
        if(ep_film_read(film,out,sizeof(out))!=1){std::fprintf(stderr,"error frame %d\n",i);rc=3;break;}
        if(std::fwrite(out,1,sizeof(out),stdout)!=sizeof(out)){rc=4;break;}
    }
    if(!rc && ep_film_read(film,out,sizeof(out))!=0)rc=5;
    ep_film_close(film);
    return rc;
}
