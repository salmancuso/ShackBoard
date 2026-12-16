#pragma once
#include <stdint.h>
typedef void *SemaphoreHandle_t;
typedef int BaseType_t;
#define portMAX_DELAY 0
#define pdMS_TO_TICKS(x) (x)
#include <assert.h>
#define xSemaphoreCreateMutex() ((void *)1)
#define xSemaphoreTake(a, b) (assert((a) != NULL && "lock used before it was created"), 1)
#define xSemaphoreGive(a) (assert((a) != NULL && "lock used before it was created"), 1)
#define xTaskCreatePinnedToCore(...) 1
#define vTaskDelay(x) ((void)0)
typedef void *TaskHandle_t;
#define xTaskNotifyGive(t) ((void)(t))
#define ulTaskNotifyTake(a, b) 0
