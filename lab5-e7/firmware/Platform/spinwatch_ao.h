#ifndef SPINWATCH_AO_H
#define SPINWATCH_AO_H
#include <stdbool.h>
#include "FreeRTOS.h"
#include "task.h"


bool spin_control_faulted(void);

void spin_startup(void);
void spin_start(TaskHandle_t *console, TaskHandle_t *control, TaskHandle_t *writer);
#endif
