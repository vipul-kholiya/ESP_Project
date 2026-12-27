
#ifndef SENSOR_TYPES_H

#define SENSOR_TYPES_H

#include <stdint.h>


typedef struct{
    uint32_t sensor_id;
    uint32_t value; // for temp i have to use int number
    uint64_t timestamp;
} GEN_SENSOR_DATA;


#endif
