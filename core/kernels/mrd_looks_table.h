/* The built-in looks (mrd/looks.h), one row of MRD_LOOK_PARAMS floats per look
** (look k >= 1 is row k - 1), shared by the CPU (core/src/looks.cpp) and the
** device (mrd_looks_device.h) so both read the same numbers. Row layout:
**   0 mono (1 = gray first)       1 saturation
**   2..4 gain r g b (white ->)    5..7 lift r g b (black ->)
**   8 gamma                       9 contrast (S-curve, -2..1)
**   10..12 shadow tint r g b      13..15 highlight tint r g b
**   16 split-tone strength (soft light)   17 split balance (luma pivot) */
#ifndef MRD_LOOKS_TABLE_H
#define MRD_LOOKS_TABLE_H

#define MRD_LOOK_PARAMS 18
#define MRD_LOOK_COUNT 16

#define MRD_LOOK_TABLE \
    /* 1 Teal and Orange */ \
    0.0f, 1.15f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.25f, 0.08f, 0.45f, 0.52f, 1.0f, 0.62f, 0.30f, 0.75f, 0.45f, \
    /* 2 Bleach Bypass */ \
    0.0f, 0.5f, 1.02f, 1.02f, 1.02f, 0.0f, 0.0f, 0.0f, 0.95f, 0.6f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.5f, \
    /* 3 Cross Process */ \
    0.0f, 1.1f, 1.05f, 1.02f, 0.85f, 0.02f, 0.0f, 0.18f, 1.05f, 0.45f, 0.35f, 0.55f, 0.45f, 0.7f, 0.65f, 0.35f, 0.5f, 0.5f, \
    /* 4 Film Print */ \
    0.0f, 0.9f, 0.98f, 0.96f, 0.92f, 0.035f, 0.03f, 0.04f, 1.0f, 0.35f, 0.42f, 0.5f, 0.56f, 0.6f, 0.52f, 0.42f, 0.4f, 0.5f, \
    /* 5 Day for Night */ \
    0.2f, 0.55f, 0.35f, 0.45f, 0.62f, 0.0f, 0.005f, 0.02f, 0.9f, 0.2f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.5f, \
    /* 6 Sepia */ \
    1.0f, 1.0f, 1.0f, 0.92f, 0.76f, 0.08f, 0.05f, 0.02f, 1.0f, 0.1f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.5f, \
    /* 7 Warm */ \
    0.0f, 1.05f, 1.0f, 0.97f, 0.86f, 0.02f, 0.01f, 0.0f, 1.0f, 0.05f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.5f, \
    /* 8 Cool */ \
    0.0f, 1.0f, 0.88f, 0.97f, 1.0f, 0.0f, 0.01f, 0.03f, 1.0f, 0.05f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.5f, \
    /* 9 Faded */ \
    0.0f, 0.75f, 0.92f, 0.91f, 0.89f, 0.1f, 0.1f, 0.11f, 1.05f, -0.1f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.5f, \
    /* 10 Mono Contrast */ \
    1.0f, 1.0f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 0.95f, 0.8f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.5f, \
    /* 11 Vintage */ \
    0.0f, 0.7f, 0.96f, 0.93f, 0.78f, 0.08f, 0.1f, 0.07f, 1.05f, 0.15f, 0.35f, 0.55f, 0.42f, 0.66f, 0.56f, 0.4f, 0.5f, 0.5f, \
    /* 12 Bleak */ \
    0.0f, 0.45f, 0.95f, 0.97f, 1.0f, 0.02f, 0.025f, 0.035f, 0.95f, 0.25f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.5f, \
    /* 13 Vivid */ \
    0.0f, 1.4f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.05f, 0.3f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.5f, \
    /* 14 Noir */ \
    1.0f, 1.0f, 0.96f, 0.98f, 1.02f, 0.0f, 0.0f, 0.01f, 0.8f, 1.0f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.5f, 0.0f, 0.5f, \
    /* 15 Neon */ \
    0.0f, 1.3f, 1.0f, 1.0f, 1.0f, 0.0f, 0.0f, 0.0f, 1.0f, 0.3f, 0.0f, 0.55f, 0.7f, 0.95f, 0.25f, 0.8f, 0.75f, 0.5f, \
    /* 16 Golden Hour */ \
    0.0f, 1.1f, 1.0f, 0.93f, 0.74f, 0.04f, 0.02f, 0.0f, 1.08f, 0.15f, 0.55f, 0.45f, 0.35f, 1.0f, 0.72f, 0.35f, 0.45f, 0.55f

#endif  /* MRD_LOOKS_TABLE_H */
