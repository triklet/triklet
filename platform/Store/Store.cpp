#include "Store.h"

#include <nvs.h>

#include "RtosWord.h"

namespace
{
const char kNamespace[] = "cb";

RtosWord<bool> writesAllowed(true);

bool keyName(uint8_t key, char *out)
{
    if (key > 9)
    {
        return false;
    }
    out[0] = 'b';
    out[1] = (char)('0' + key);
    out[2] = 0;
    return true;
}

} // namespace

void storeWritesAllow(bool allow)
{
    writesAllowed.set(allow);
}

BlobRead blobRead(uint8_t key, uint8_t *buf, uint16_t &len)
{
    char name[3];
    if (!keyName(key, name) || buf == nullptr)
    {
        return BlobRead::Failed;
    }

    nvs_handle_t h = 0;
    const esp_err_t eo = nvs_open(kNamespace, NVS_READONLY, &h);
    if (eo != ESP_OK)
    {
        return eo == ESP_ERR_NVS_NOT_FOUND ? BlobRead::Absent : BlobRead::Failed;
    }

    size_t n = len;
    const esp_err_t er = nvs_get_blob(h, name, buf, &n);
    nvs_close(h);

    if (er == ESP_ERR_NVS_NOT_FOUND)
    {
        return BlobRead::Absent;
    }
    if (er != ESP_OK || n > len)
    {
        return BlobRead::Failed;
    }
    len = (uint16_t)n;
    return BlobRead::Ok;
}

bool blobWrite(uint8_t key, const uint8_t *buf, uint16_t len)
{
    char name[3];
    if (!writesAllowed.get() || !keyName(key, name) || buf == nullptr || len == 0)
    {
        return false;
    }

    nvs_handle_t h = 0;
    if (nvs_open(kNamespace, NVS_READWRITE, &h) != ESP_OK)
    {
        return false;
    }

    esp_err_t er = nvs_set_blob(h, name, buf, len);
    if (er == ESP_OK)
    {
        er = nvs_commit(h);
    }
    nvs_close(h);

    return er == ESP_OK;
}

bool blobErase(uint8_t key)
{
    char name[3];
    if (!writesAllowed.get() || !keyName(key, name))
    {
        return false;
    }

    nvs_handle_t h = 0;
    if (nvs_open(kNamespace, NVS_READWRITE, &h) != ESP_OK)
    {
        return false;
    }

    esp_err_t er = nvs_erase_key(h, name);
    if (er == ESP_ERR_NVS_NOT_FOUND)
    {
        er = ESP_OK;
    }
    if (er == ESP_OK)
    {
        er = nvs_commit(h);
    }
    nvs_close(h);
    return er == ESP_OK;
}
