#ifndef QUEUE_DEFINITIONS_H
#define QUEUE_DEFINITIONS_H

#include <freertos/FreeRTOS.h>
#include <freertos/queue.h>

// Queue for API update requests (SOC value to send)
// Defined in tasks/sofarcomm.cpp
extern QueueHandle_t APIUpdateQueue;

#endif  // QUEUE_DEFINITIONS_H
