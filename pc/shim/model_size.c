#include "model_size.h"

int modelSizeHeight(const int *xyz, int n) {
    int i, lo, hi;

    if (n <= 0) {
        return 0;
    }
    lo = hi = xyz[1];
    for (i = 1; i < n; i++) {
        if (xyz[3 * i + 1] < lo) {
            lo = xyz[3 * i + 1];
        }
        if (xyz[3 * i + 1] > hi) {
            hi = xyz[3 * i + 1];
        }
    }
    return hi - lo;
}

int modelSizeCentre(const int *xyz, int n) {
    int i, lo, hi;

    if (n <= 0) {
        return 0;
    }
    lo = hi = xyz[1];
    for (i = 1; i < n; i++) {
        if (xyz[3 * i + 1] < lo) {
            lo = xyz[3 * i + 1];
        }
        if (xyz[3 * i + 1] > hi) {
            hi = xyz[3 * i + 1];
        }
    }
    return (lo + hi) / 2;
}

#define SIZE_SLOTS 64

static struct {
    int fighter, height, centre;
} sSizes[SIZE_SLOTS];

int pcModelCentre(int fighter) {
    int i;

    for (i = 0; i < SIZE_SLOTS; i++) {
        if (sSizes[i].fighter == fighter) return sSizes[i].centre;
    }
    return 0;
}

int pcModelSize(int fighter) {
    int i;

    for (i = 0; i < SIZE_SLOTS; i++) {
        if (sSizes[i].fighter == fighter) return sSizes[i].height;
    }
    return 0;
}

void modelSizeSet(int fighter, int height, int centre) {
    int i;

    for (i = 0; i < SIZE_SLOTS; i++) {
        if (sSizes[i].fighter == fighter || sSizes[i].fighter == 0) {
            sSizes[i].fighter = fighter, sSizes[i].height = height, sSizes[i].centre = centre;
            return;
        }
    }
}
