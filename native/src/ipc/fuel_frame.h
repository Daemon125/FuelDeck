#ifndef FUEL_FRAME_H
#define FUEL_FRAME_H

#include <stdint.h>

enum { FUEL_PORT=42865, FUEL_STALE_MS=5000 };
enum { FUEL_LEVEL, FUEL_ETHANOL, FUEL_COUNT };

/* value[FUEL_LEVEL] = tank percent full (OBD 01 2F). value[FUEL_ETHANOL] = ethanol
 * percent (DME monitor 2C 88 01, reply byte 17). sample[] = sender bd_mono_ms when
 * valid, 0 otherwise. */
struct fuel_frame {
    uint64_t sample[FUEL_COUNT];
    double value[FUEL_COUNT];
};

#endif
