#ifndef FREERTOS_TASK_H_STUB
#define FREERTOS_TASK_H_STUB

#include "freertos/FreeRTOS.h"

#define taskSCHEDULER_RUNNING 1

int xTaskGetSchedulerState(void);
void vTaskDelay(TickType_t ticks);

#endif
