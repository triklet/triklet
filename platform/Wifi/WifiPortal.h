#pragma once

// Raises the AP on the first SETUP pass and never lowers it. Runs after
// setupServicePublish() so a reply leaves in its pass.
void wifiUpdate();
