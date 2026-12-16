#pragma once
#include <stdio.h>
#define ESP_LOGW(t, ...) (printf("W %s: ", t), printf(__VA_ARGS__), puts(""))
#define ESP_LOGI(t, ...) (printf("I %s: ", t), printf(__VA_ARGS__), puts(""))
#ifndef ESP_LOGE
#define ESP_LOGE(t, ...) (printf("E %s: ", t), printf(__VA_ARGS__), puts(""))
#endif
