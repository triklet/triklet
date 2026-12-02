#include "Identity.h"

#include <esp_idf_version.h>
#include <esp_mac.h>
#include <esp_random.h>
#include <string.h>

#include "FactoryReset.h"

namespace
{

// Most significant octet first.
void identityHeld(uint8_t out[kIdentityAddressBytes])
{
    if (esp_read_mac(out, ESP_MAC_BT) != ESP_OK)
    {
        memset(out, 0, kIdentityAddressBytes);
    }
}

void identityEntropy(uint8_t out[kIdentityEntropyBytes])
{
    esp_fill_random(out, kIdentityEntropyBytes);
}

} // namespace

void identityBegin()
{
    BridgeIdentity identity;
    if (!IdentityRecord::load(identity))
    {
        return;
    }

    // The platform derives each interface's address from a base; the Bluetooth
    // offset is read here, before anything is overridden, not assumed.
    uint8_t base[kIdentityAddressBytes];
    uint8_t bt[kIdentityAddressBytes];
    if (esp_efuse_mac_get_default(base) != ESP_OK || esp_read_mac(bt, ESP_MAC_BT) != ESP_OK)
    {
        return;
    }
    const uint8_t last = kIdentityAddressBytes - 1;
    const uint8_t offset = (uint8_t)(bt[last] - base[last]);

    memcpy(base, identity.address, kIdentityAddressBytes);
    base[last] = (uint8_t)(base[last] - offset);
    (void)esp_base_mac_addr_set(base);
#if ESP_IDF_VERSION_MAJOR >= 5
    // From IDF 5 the read above keeps the derived Bluetooth address, and a later
    // base does not replace it; so it is set directly. IDF 4 derives it again
    // on each read.
    (void)esp_iface_mac_addr_set(identity.address, ESP_MAC_BT);
#endif
}

bool identityFactoryReset()
{
    uint8_t held[kIdentityAddressBytes];
    uint8_t entropy[kIdentityEntropyBytes];
    identityHeld(held);
    identityEntropy(entropy);
    return FactoryReset::run(held, entropy);
}
