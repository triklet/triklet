#pragma once

#include "ConfigDocument.h"
#include "ConfigRuntime.h"
#include "Reconcile.h"
#include "SnapshotStore.h"

void configBegin();

const ConfigDocument &configDocument();
const PairSet &configPairs();

LoadResult configLoadResult();
LoadResult pairLoadResult();
const Reconciliation &configReconciliation();

ConfigRuntime &configRuntime();
