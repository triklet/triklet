#include "BleBonds.h"

#if defined(CB_CAMERA)

#include "BleAddr.h"

extern "C" int ble_hs_pvcy_remove_entry(uint8_t addr_type, const uint8_t *addr);

BleBonds::BleBonds()
    : up_(false), list_() {}

BleBonds &bleBonds()
{
    static BleBonds bonds;
    return bonds;
}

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

    struct ble_gap_conn_desc desc;
    if (ble_gap_conn_find_by_addr(peer, &desc) == 0)
    {
        ble_gap_terminate(desc.conn_handle, BLE_ERR_REM_USER_CONN_TERM);
    }
    last_.pvcyRc = (uint16_t)ble_hs_pvcy_remove_entry(peer->type, peer->val);
    const int rc = ble_store_util_delete_peer(peer);
    last_.rc = (int8_t)rc;
    readStack();
    return rc == 0 && !list_.holds(b);
}

void BleBonds::hostStarted()
{
    up_ = true;
    readStack();
}

void BleBonds::hostStopped()
{
    up_ = false;
}

#endif
