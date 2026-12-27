#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

// A native input exercise, independent from the DOS stage virtual machine.
// Coordinates are logical pixels. y is depth on the floor, z is jump height.
typedef struct {
    int x,y,z,vz,face,heavy,punch,walk;
    unsigned held;
} EPHero;
typedef struct {
    EPHero one,two;
    int players,tick,x,y,health,impact,score;
} EPPractice;
enum {
    EP_LEFT=1, EP_RIGHT=2, EP_UP=4, EP_DOWN=8, EP_JUMP=16, EP_HIT=32, EP_SWAP=64,
    EP_SOUND_JUMP=1, EP_SOUND_SWING=2, EP_SOUND_HIT=4, EP_SOUND_PICK=8, EP_SOUND_SWAP=16,
    EP_GOAL=5, EP_WIDTH=384, EP_HEIGHT=216
};
void ep_practice_begin(EPPractice *game,int players);
unsigned ep_practice_tick(EPPractice *game,unsigned one,unsigned two,int autoPick);
int ep_practice_draw(const EPPractice *game,uint8_t *pixels,int length);
// One reveal step (1..25) per original 500x480 title coordinate.
int ep_title_order(const char *path,uint8_t *order,int length);

#ifdef __cplusplus
}
#endif
