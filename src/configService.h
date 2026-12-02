#pragma once

#include "ConfigDocument.h"
#include "ConfigRuntime.h"
#include "Reconcile.h"
#include "SnapshotStore.h"

// The configuration and pair documents, loaded from NVS in BOOT and reconciled.

// Never fails: a load failure is a load result for Diagnostics to raise.
void configBegin();

const ConfigDocument &configDocument();
const PairSet &configPairs();

LoadResult configLoadResult();
LoadResult pairLoadResult();
const Reconciliation &configReconciliation();

// The one commit path (Save Changes, via applySetupRequest). Loop task only.
ConfigRuntime &configRuntime();
