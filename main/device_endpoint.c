#include "device_endpoint.h"
#include <string.h>

// The legacy IEEE represents the lowest endpoint for each cluster. Additional
// endpoints with the same cluster get independent, stable logical identities.
uint8_t device_cluster_endpoint(const device_record_t *dev, uint16_t cluster, uint8_t logical)
{
    uint8_t first = 0, selected = 0;
    for (unsigned i = 0; dev && i < dev->endpoint_count; ++i) {
        const endpoint_record_t *ep = &dev->endpoints[i];
        for (unsigned j = 0; j < ep->in_cluster_count; ++j) {
            if (ep->in_clusters[j] != cluster)
                continue;
            if (!first || ep->endpoint_id < first)
                first = ep->endpoint_id;
            if (ep->endpoint_id == logical)
                selected = logical;
            break;
        }
    }
    return logical ? (selected == first ? 0 : selected) : first;
}

bool device_extra_endpoint(const device_record_t *dev, uint8_t endpoint)
{
    static const uint16_t exposed[] = {1, 6, 8, 0x400, 0x402, 0x403, 0x405, 0x406, 0x500, 0xb04};
    for (unsigned i = 0; endpoint && i < sizeof(exposed) / sizeof(*exposed); ++i)
        if (device_cluster_endpoint(dev, exposed[i], endpoint))
            return true;
    return false;
}

bool device_split_id(const char *id, char base[19], uint8_t *endpoint)
{
    if (!id || strlen(id) < 23 || strncmp(id, "0x", 2) || strncmp(id + 18, "/ep/", 4) ||
        id[22] < '1' || id[22] > '9')
        return false;
    for (unsigned i = 2; i < 18; ++i)
        if (!strchr("0123456789abcdefABCDEF", id[i]))
            return false;
    unsigned value = 0;
    for (const char *p = id + 22; *p; ++p) {
        if (*p < '0' || *p > '9')
            return false;
        value = value * 10 + (*p - '0');
        if (value > 240)
            return false;
    }
    memcpy(base, id, 18);
    base[18] = 0;
    *endpoint = (uint8_t)value;
    return true;
}
