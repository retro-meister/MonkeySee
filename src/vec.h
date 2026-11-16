#ifndef MONKEYSEE_VEC_H
#define MONKEYSEE_VEC_H

#include <stdint.h>

typedef struct {
    float x, y, z;
} Vec;

typedef struct {
    int16_t x, y, z;
} S16Vec;

typedef struct {
    float x, y, z, w;
} Quat;

typedef struct {
    float m[3][4];
} Mtx;

#endif
