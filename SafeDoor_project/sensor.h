#ifndef SAFEDOOR_SENSOR_H
#define SAFEDOOR_SENSOR_H

#include "event.h"

typedef struct SensorSystem SensorSystem;
typedef void (*SensorEventCallback)(const EventMessage *event, void *user_data);

int sensor_system_init(SensorSystem **out_system);
int sensor_system_poll(SensorSystem *system,
                       SensorEventCallback callback,
                       void *user_data);
void sensor_system_close(SensorSystem *system);

#endif
