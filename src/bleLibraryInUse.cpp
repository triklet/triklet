// The core defines this only when the IDF carries a BLE host. This build has
// the controller alone (CONFIG_BT_CONTROLLER_ONLY) and NimBLE-Arduino brings
// its own host, so it is defined here.
extern "C"
{
    bool _bleLibraryInUse = true;
}
