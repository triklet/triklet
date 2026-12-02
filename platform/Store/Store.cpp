#include "Store.h"

#include <nvs.h>

#include "RtosWord.h"

namespace
{

// The snapshot store's NVS namespace; the backend knows nothing of which
// document it holds.
const char kNamespace[] = "cb";

// storeWritesAllow(); a build may open and close it from more than one task.
RtosWord<bool> writesAllowed(true);

// A key is a small integer above and a string here; the keys in use are
// BlobKeys.h's.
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

    // Opened per operation: nothing is on a hot path, and a held handle has a
    // lifecycle to get wrong against the core's initialisation order.
    // NOT_FOUND, from the open or the get, is the only Absent (BlobStore.h).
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
        // Without it the commit's read-back would verify something a power
        // loss could still take away.
        er = nvs_commit(h);
    }
    nvs_close(h);

    // True is not trusted either: the commit reads back and compares bytes.
    return er == ESP_OK;
}

// One key of the namespace, and never the partition (Store.h).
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

    // A key never written is already what this asks for.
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
