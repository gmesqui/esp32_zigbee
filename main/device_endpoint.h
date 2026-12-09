#pragma once
#include "device_manager.h"
#include <stddef.h>

uint8_t device_cluster_endpoint(const device_record_t *dev, uint16_t cluster, uint8_t logical);
bool device_extra_endpoint(const device_record_t *dev, uint8_t endpoint);
bool device_split_id(const char *id, char base[19], uint8_t *endpoint);
