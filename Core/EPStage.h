#pragma once
#include <stdint.h>
#include "EPPractice.h"
#ifdef __cplusplus
extern "C" {
#endif
// Read-only stage data. No x86, Windows or managed code is loaded as executable.
typedef struct {
    int x, y, z, face, heavy, punch, walk, hp, hurt;
} EPStagePlayer;
typedef struct {
    EPStagePlayer hero;
    int cameraX, cameraY, backX, backY, mapWidth, mapHeight;
    int tick, defeated, enemies, complete, hasFloor, phase, remaining;
    int gateX, gateY;
} EPStageState;
enum { EP_STAGE_W=320, EP_STAGE_H=200, EP_STAGE_DAMAGE=32, EP_STAGE_BREAK=64 };
void *ep_stage_open(const char *play, char *error, int capacity);
void ep_stage_reset(void *handle);
void ep_stage_close(void *handle);
unsigned ep_stage_tick(void *handle, unsigned keys);
EPStageState ep_stage_state(const void *handle);
int ep_stage_draw(const void *handle, uint8_t *rgba, int length, int transparent);
#ifdef __cplusplus
}
#endif
