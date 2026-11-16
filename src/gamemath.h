#ifndef MONKEYSEE_GAMEMATH_H
#define MONKEYSEE_GAMEMATH_H

#include <stdint.h>

#include "iso.h"

#define SIN_TABLE_SIZE 0x4001
#define ATAN_TABLE_SIZE 0x2000

typedef struct {
    int game;
    float sin[SIN_TABLE_SIZE];
    float atan[ATAN_TABLE_SIZE];
} GameMath;

const char *game_math_load(Iso *iso, GameMath *m);
float gm_sin(const GameMath *m, int16_t angle);
void gm_sin_cos(const GameMath *m, int16_t angle, float *sin_out, float *cos_out);
int16_t gm_atan2(const GameMath *m, double y, double x);
float gm_sqrt(const GameMath *m, double n);
float gm_rsqrt(const GameMath *m, double n);

#endif
