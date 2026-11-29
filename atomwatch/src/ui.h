// ATOMWATCH screens. New code and new artwork for this fork (GPL-3.0-or-later).
// Everything is drawn from primitives; no image files, no SquachWatch art.
#pragma once
#include <string>
#include "canvas.h"
#include "model.h"

struct UiCtx {
    int      clockMin = 14 * 60 + 30;   // wall clock at replay t=0, minutes since midnight
    int      battery = 82;              // percent
    uint32_t nowMs = 0;                 // replay time of "now"
    int      selected = 0;              // highlighted log row
    std::string status = "LISTENING";   // one line on the home screen: which radios are working
};

void drawBoot (Canvas& c, const UiCtx& u);
void drawHome (Canvas& c, const UiCtx& u, const ContactStore& s);
void drawLog  (Canvas& c, const UiCtx& u, const ContactStore& s);
// Draws the alert card for `k`; pass nullptr to show the newest flagged contact.
void drawAlert(Canvas& c, const UiCtx& u, const ContactStore& s, const Contact* k = nullptr);
