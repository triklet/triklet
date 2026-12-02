#include "Ota.h"

#include <Update.h>

#if defined(CB_MAINT_BENCH)
#include <esp_ota_ops.h>
#include <stdio.h>
#endif

bool updaterBegin()
{
    // The updater refuses to open while open, silently; only the transaction
    // opens it, so anything open is ours to give up.
    if (Update.isRunning())
    {
        Update.abort();
    }
    // The inactive application slot, its size the slot's own.
    return Update.begin(UPDATE_SIZE_UNKNOWN, U_FLASH);
}

bool updaterWrite(const uint8_t *data, size_t len)
{
    return Update.write(const_cast<uint8_t *>(data), len) == len;
}

// Writes what is still buffered and the image's withheld first bytes, then has
// the platform check the stored image and select it.
bool updaterFinish()
{
    return Update.end(true);
}

void updaterAbort()
{
    Update.abort();
}

UpdateFailure updaterFailure()
{
    // The updater fails without an error code in one case, a buffer it could
    // not allocate, in begin() and in write().
    if (!Update.hasError())
    {
        return UpdateFailure::NoMemory;
    }
    switch (Update.getError())
    {
    case UPDATE_ERROR_WRITE:
        return UpdateFailure::Write;
    case UPDATE_ERROR_ERASE:
        return UpdateFailure::Erase;
    case UPDATE_ERROR_READ:
        return UpdateFailure::Read;
    case UPDATE_ERROR_SPACE:
        return UpdateFailure::Space;
    case UPDATE_ERROR_SIZE:
        return UpdateFailure::Size;
    case UPDATE_ERROR_STREAM:
        return UpdateFailure::Stream;
    case UPDATE_ERROR_MD5:
        return UpdateFailure::Md5;
    case UPDATE_ERROR_MAGIC_BYTE:
        return UpdateFailure::MagicByte;
    case UPDATE_ERROR_ACTIVATE:
        return UpdateFailure::Activate;
    case UPDATE_ERROR_NO_PARTITION:
        return UpdateFailure::NoPartition;
    case UPDATE_ERROR_BAD_ARGUMENT:
        return UpdateFailure::BadArgument;
    case UPDATE_ERROR_ABORT:
        return UpdateFailure::Abort;
    case UPDATE_ERROR_DECRYPT:
        return UpdateFailure::Decrypt;
    case UPDATE_ERROR_SIGN:
        return UpdateFailure::Sign;
    case UPDATE_ERROR_SHA256:
        return UpdateFailure::Sha256;
    case UPDATE_ERROR_SHA512:
        return UpdateFailure::Sha512;
    }
    return UpdateFailure::Unknown;
}

#if defined(CB_MAINT_BENCH)
const char *benchOtaClaimSlot()
{
    // Static: the caller prints it whenever it likes.
    static char note[80];

    const esp_partition_t *running = esp_ota_get_running_partition();
    if (running == nullptr)
    {
        return "ota: no running partition";
    }

    esp_ota_img_states_t state = ESP_OTA_IMG_UNDEFINED;
    const esp_err_t read = esp_ota_get_state_partition(running, &state);
    if (read != ESP_OK)
    {
        // A factory partition or a bootloader with no states: nothing can
        // revert this image.
        snprintf(note, sizeof note, "ota: %s, state unreadable (0x%x): nothing to claim",
                 running->label, (unsigned)read);
        return note;
    }
    if (state != ESP_OTA_IMG_PENDING_VERIFY)
    {
        snprintf(note, sizeof note, "ota: %s, state %d, nothing to claim",
                 running->label, (int)state);
        return note;
    }

    // The one case that loses a campaign. Marking valid writes otadata only,
    // never the other slot, which still holds the receiver firmware BOOT_OTHER
    // returns to.
    const esp_err_t mark = esp_ota_mark_app_valid_cancel_rollback();
    snprintf(note, sizeof note, "ota: %s, was pending verify, marked valid%s",
             running->label, mark == ESP_OK ? "" : " -- FAILED");
    return note;
}

// set_boot_partition verifies the slot's image first, so a slot holding no
// valid app is declined rather than booted.
OtaBootOther benchOtaBootOther()
{
    const esp_partition_t *running = esp_ota_get_running_partition();
    const esp_partition_t *other = esp_ota_get_next_update_partition(NULL);
    if (other == nullptr || other == running)
    {
        return OtaBootOther::NoOtherSlot;
    }
    return esp_ota_set_boot_partition(other) == ESP_OK ? OtaBootOther::Ok
                                                       : OtaBootOther::BadImage;
}
#endif
