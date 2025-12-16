#ifndef ENERGY_ORB_H
#define ENERGY_ORB_H

#include "entity.h"

typedef enum {
    ENERGY_ORB_SMALL = 1,
    ENERGY_ORB_MEDIUM = 3,
    ENERGY_ORB_LARGE = 5
} EnergyOrbSize;

typedef struct {
    EnergyOrbSize size;
    int energy_amount;
} EnergyOrbData;

Entity* energy_orb_spawn(GFC_Vector3D position, EnergyOrbSize size);

#endif // ENERGY_ORB_H
