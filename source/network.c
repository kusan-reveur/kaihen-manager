// SPDX-License-Identifier: GPL-2.0-only
#include "network.h"

#include "http.h"

#define RESTART " (console restart might block kaiHEN)"

Network networkCheck(const char* google, const char* nintendo) {
    Network network = {Site_Nok, Site_Nok};
    if (httpReach(google) == HttpReach_Yes) network.google = Site_Ok;
    const HttpReach reach = httpReach(nintendo);
    if (reach == HttpReach_Yes) network.nintendo = Site_Ok;
    // A blocker can answer in Nintendo's place, without its certificate. But when
    // Google's is not accepted either, the console's clock can be wrong.
    else if (reach == HttpReach_Unproven && network.google != Site_Ok)
        network.nintendo = Site_Unclear;
    return network;
}

bool networkWarns(Network network) {
    return network.nintendo == Site_Ok || network.nintendo == Site_Unclear;
}

const char* networkGoogleText(Network network) {
    return network.google == Site_Checking ? "google.com: ..." :
        network.google == Site_Ok ? "google.com: OK" : "google.com: NOK";
}

const char* networkNintendoText(Network network) {
    switch (network.nintendo) {
    case Site_Checking: return "nintendo.com: ...";
    case Site_Ok: return "nintendo.com: OK" RESTART;
    case Site_Unclear: return "nintendo.com: unclear" RESTART;
    default: return "nintendo.com: NOK";
    }
}
