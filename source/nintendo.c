// SPDX-License-Identifier: GPL-2.0-only
#include "nintendo.h"

#include <stdbool.h>
#include <stddef.h>
#ifdef __SWITCH__
#include <switch.h>
#else
#include "host.h"
#endif
#include "http.h"

static bool isOnline(void) {
#ifdef __SWITCH__
    // Not known: then the console counts as online.
    if (R_FAILED(nifmInitialize(NifmServiceType_User))) return true;
    NifmInternetConnectionType type;
    NifmInternetConnectionStatus status;
    u32 strength = 0;
    // It fails in airplane mode, and without a known network.
    const bool online = R_SUCCEEDED(nifmGetInternetConnectionStatus(&type, &strength, &status)) &&
        status == NifmInternetConnectionStatus_Connected;
    nifmExit();
    return online;
#else
    return hostIsOnline();
#endif
}

NintendoStatus nintendoCheck(const char* address) {
    switch (httpReach(address)) {
    case HttpReach_Yes: return Nintendo_Reachable;
    case HttpReach_Unproven: return Nintendo_Unclear;
    default: return isOnline() ? Nintendo_Blocked : Nintendo_Offline;
    }
}

const char* nintendoText(NintendoStatus status) {
    switch (status) {
    case Nintendo_Checking: return NINTENDO_HOST ": checking";
    case Nintendo_Reachable: return NINTENDO_HOST ": reachable";
    case Nintendo_Unclear: return NINTENDO_HOST ": unclear";
    case Nintendo_Blocked: return NINTENDO_HOST ": not reachable";
    default: return NINTENDO_HOST ": not reachable, console offline";
    }
}

const char* nintendoWarning(NintendoStatus status) {
    // Only these two: nothing here can prove that a restart is safe.
    if (status == Nintendo_Reachable) return "Do not restart the console: it can reach Nintendo.";
    if (status == Nintendo_Unclear) return "Do not restart the console: it may reach Nintendo.";
    return NULL;
}
