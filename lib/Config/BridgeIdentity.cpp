#include "BridgeIdentity.h"

#include <string.h>

#include "RecordFrame.h"

namespace
{

//   [ head ][ address 6 ][ crc32 ]                             (RecordFrame.h)
// A later schema must still read this one: a refused record is a bridge back at
// its factory address.
const uint32_t kMagic = 0x44494243u; // 'C','B','I','D'
const uint16_t kSchema = 1;

const uint16_t kAddressAt = kRecordHeadBytes;
const uint16_t kBytes = kRecordHeadBytes + kIdentityAddressBytes + kRecordCrcBytes;
static_assert(kBytes <= kBlobCapBytes, "the identity record outgrows the key store");

void encode(const BridgeIdentity &identity, uint8_t buf[kBytes])
{
    memcpy(buf + kAddressAt, identity.address, kIdentityAddressBytes);
    recordSeal(buf, kBytes, kMagic, kSchema);
}

bool decode(const uint8_t buf[kBytes], uint16_t len, BridgeIdentity &out)
{
    if (!recordIntact(buf, len, kBytes, kMagic, kSchema))
    {
        return false;
    }
    memcpy(out.address, buf + kAddressAt, kIdentityAddressBytes);
    return true;
}

} // namespace

BridgeIdentity IdentityRecord::choose(const uint8_t held[kIdentityAddressBytes],
                                      const uint8_t entropy[kIdentityEntropyBytes])
{
    BridgeIdentity id;
    memcpy(id.address, entropy, kIdentityAddressBytes);

    id.address[0] = (uint8_t)((id.address[0] & 0xFC) | 0x02);
    uint8_t &last = id.address[kIdentityAddressBytes - 1];
    if (last < 0x10)
    {
        last = (uint8_t)(last | 0x10);
    }
    // Different from the one held; one bit in an octet the rules leave
    // free.
    if (memcmp(id.address, held, kIdentityAddressBytes) == 0)
    {
        id.address[3] ^= 0x01;
    }
    return id;
}

bool IdentityRecord::load(BridgeIdentity &out)
{
    uint8_t buf[kBytes];
    uint16_t len = sizeof buf;
    return blobRead(kIdentityKey, buf, len) == BlobRead::Ok && decode(buf, len, out);
}

bool IdentityRecord::store(const BridgeIdentity &identity)
{
    uint8_t buf[kBytes];
    encode(identity, buf);
    if (!blobWrite(kIdentityKey, buf, kBytes))
    {
        return false;
    }
    // 12.4: true from the backend is not trusted.
    uint8_t back[kBytes];
    uint16_t len = sizeof back;
    return blobRead(kIdentityKey, back, len) == BlobRead::Ok && len == kBytes &&
           memcmp(buf, back, kBytes) == 0;
}
