#pragma once
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif
// Source is a verified 320 x 200 Electronic Popple FLI file.
// Frames are RGBA8888 with opaque alpha. Buffer size is 320 * 200 * 4.
void *ep_film_open(const char *path);
int ep_film_frames(void *film);
int ep_film_ticks(void *film);
int ep_film_read(void *film, uint8_t *rgba, int capacity);
void ep_film_close(void *film);
#ifdef __cplusplus
}
#endif
