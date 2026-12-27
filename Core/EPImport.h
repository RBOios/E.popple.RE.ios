#pragma once
#include "EPFilm.h"
#include <stdint.h>
#ifdef __cplusplus
extern "C" {
#endif

// Runs synchronously on the calling thread. Return nonzero to cancel.
typedef int (*EPProgress)(void *context, const char *name, uint64_t done, uint64_t total);
// sourceZIP == NULL rechecks an existing directory. A new install always
// requires a *new* directory, owned exclusively by this invocation.
// 0: OK, 1: error, 2: cancelled. Error text is UTF-8.
int ep_process(const char *manifest, const char *sourceZIP, const char *directory,
               EPProgress progress, void *context, char *error, int errorCapacity);
#ifdef __cplusplus
}
#endif
