#pragma once
#include <stddef.h>
#include <stdint.h>
#include <string.h>
typedef void *QueueHandle_t; typedef void *SemaphoreHandle_t; typedef int nvs_handle_t; typedef int esp_err_t;
#define ESP_OK 0
#define ESP_ERR_NVS_NOT_FOUND 100
#define NVS_READWRITE 1
#define pdTRUE 1
#define pdPASS 1
#define portMAX_DELAY 0xffffffffu
#define pdMS_TO_TICKS(x) (x)
QueueHandle_t xQueueCreate(unsigned,unsigned);SemaphoreHandle_t xSemaphoreCreateMutex(void);int xSemaphoreTake(SemaphoreHandle_t,unsigned);void xSemaphoreGive(SemaphoreHandle_t);void vSemaphoreDelete(SemaphoreHandle_t);void vQueueDelete(QueueHandle_t);int xTaskCreate(void (*)(void *),const char *,unsigned,void *,int,void *);int xQueueSend(QueueHandle_t,const void *,unsigned);int xQueueReceive(QueueHandle_t,void *,unsigned);int64_t esp_timer_get_time(void);uint32_t esp_random(void);int nvs_open(const char *,int,nvs_handle_t *);int nvs_get_blob(nvs_handle_t,const char *,void *,size_t *);int nvs_set_blob(nvs_handle_t,const char *,const void *,size_t);int nvs_commit(nvs_handle_t);

void vTaskDelay(unsigned);
