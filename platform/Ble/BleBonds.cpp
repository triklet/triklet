#include "BleBonds.h"

#if defined(CB_CAMERA)

#include "BleAddr.h"

// Not in NimBLE's public headers; the call ble_gap_unpair makes.
extern "C" int ble_hs_pvcy_remove_entry(uint8_t addr_type, const uint8_t *addr);

BleBonds::BleBonds()
    : up_(false), list_() {}

BleBonds &bleBonds()
{
    static BleBonds bonds;
    return bonds;
}

// The one walk every NimBLEDevice bond call makes (isBonded, getNumBonds,
// getBondedAddress), made once. A failed walk reads as an empty store, as it
// does there.
void BleBonds::readStack()
{
    ble_addr_t peers[BondList::kEntries];
    int n = 0;
    if (ble_store_util_bonded_peers(peers, &n, BondList::kEntries) != 0)
    {
        n = 0;
    }
    list_.clear();
    for (int i = 0; i < n; i++)
    {
        list_.push(bondOf(NimBLEAddress(peers[i])));
    }
}

const BondList &BleBonds::fresh()
{
    if (up_)
        readStack();
    return list_;
}

bool BleBonds::holds(const BleBond &b)
{
    return fresh().holds(b);
}

uint8_t BleBonds::count()
{
    return fresh().count();
}

bool BleBonds::at(uint8_t index, BleBond &out)
{
    return fresh().at(index, out);
}

bool BleBonds::remove(const BleBond &b)
{
    if (!up_)
    {
        return false;
    }
    const NimBLEAddress addr = addrOf(b);
    const ble_addr_t *peer = addr.getBase();
    last_.attempts++;
    last_.scanActive = ble_gap_disc_active() != 0;

    // ble_gap_unpair's steps without its BLE_HS_EBUSY refusal, which deletes
    // nothing for a peer with an identity key while Setup scans. The address
    // is already the identity one the store lists.
    struct ble_gap_conn_desc desc;
    if (ble_gap_conn_find_by_addr(peer, &desc) == 0)
    {
        ble_gap_terminate(desc.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }
    // Best effort: the controller may refuse while it scans, and the list is
    // rebuilt from the store at the next host start.
    last_.pvcyRc = (uint16_t)ble_hs_pvcy_remove_entry(peer->type, peer->val);
    const int rc = ble_store_util_delete_peer(peer);
    last_.rc = (int8_t)rc;
    readStack();
    // The delete answers 0 where there was nothing to delete.
    return rc == 0 && !list_.holds(b);
}

void BleBonds::hostStarted()
{
    up_ = true;
    readStack();
}

#endif // CB_CAMERA
