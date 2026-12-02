#pragma once

// Winsock's process-wide WSAStartup/WSACleanup, refcounted in one place so two
// socket owners cannot tear it down under each other. No-ops off Windows.

// True if Winsock is usable afterwards. Every socket owner calls this before
// its first socket call and cbWinsockRelease() when it closes.
bool cbWinsockAcquire();

void cbWinsockRelease();
