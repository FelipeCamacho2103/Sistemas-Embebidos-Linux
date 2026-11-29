
#ifndef SENSOR_EVENT_H
#define SENSOR_EVENT_H

#include <stdbool.h>
#include <stdint.h>

typedef enum
{
    SENSOR_TYPE_PIR = 0,
    SENSOR_TYPE_MICROPHONE = 1,
    SENSOR_TYPE_REED = 2

} sensor_type_t;

typedef struct
{
    sensor_type_t type;
    bool state;
    int64_t timestamp_us;

} sensor_event_t;

#endif
