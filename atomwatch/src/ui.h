// ATOMWATCH screens. New code and new artwork for this fork (GPL-3.0-or-later).
// Everything is drawn from primitives; no image files, no SquachWatch art.
#pragma once
#include <string>
#include <utility>
#include <vector>
#include "canvas.h"
#include "model.h"

struct UiCtx {
    int      clockMin = 14 * 60 + 30;   // wall clock at replay t=0, minutes since midnight
    int      battery = 82;              // percent
    uint32_t nowMs = 0;                 // replay time of "now"
    int      selected = 0;              // highlighted log row
    int      logTop = 0;                // first log row on screen, so a long log scrolls
    std::string status = "LISTENING";   // one line on the home screen: which radios are working
    int      huntDbm = 0;               // smoothed signal of the hunted device
    int      huntTrend = 0;             // +1 getting closer, -1 getting farther, 0 steady
    int      cardPos = 0, cardCount = 0; // "2 of 8" on a card, when there are others to step to
    int      spamCount = 0;              // fake tags in a spam flood under way, 0 when there is none
    int      quietLeftMin = 0;           // minutes of QUIET FOR remaining, 0 when alerts are live
    bool     listHeld = false;           // the list is held still while the highlight is off the top row
    std::string huntOffer;               // hunt screen: "A NEW IPHONE? APPEARED AT -61" when the hunted one went quiet
    std::string notice;                 // a short line shown on the alert card, e.g. "IGNORED"
};

void drawBoot (Canvas& c, const UiCtx& u);
void drawHome (Canvas& c, const UiCtx& u, const ContactStore& s);
// A list of devices. `title` names the list; `rows` is what it holds, in order.
void drawLog  (Canvas& c, const UiCtx& u, const std::vector<const Contact*>& rows, const std::string& title = "FLAGGED");
// Draws the card for `k`, flagged or ordinary; pass nullptr to show the newest flagged contact.
void drawAlert(Canvas& c, const UiCtx& u, const ContactStore& s, const Contact* k = nullptr);
// A large signal meter for walking toward one device.
void drawHunt (Canvas& c, const UiCtx& u, const Contact* k);
// What the device is, why it was flagged, and what is known about it.
void drawInfo (Canvas& c, const UiCtx& u, const Contact* k);

// A list of settings: name on the left, current value on the right, one row highlighted.
void drawSettings(Canvas& c, const std::vector<std::pair<std::string, std::string>>& rows, int selected, const std::string& title = "SETTINGS");
// One line of typing: a title, what it is about, the text so far with a cursor, and the keys.
void drawTextEntry(Canvas& c, const std::string& title, const std::string& about, const std::string& text, const std::string& hint,
                   const std::string& help1 = "LETTERS, NUMBERS, SPACE, DASH. UP TO 12 CHARACTERS.",
                   const std::string& help2 = "LEAVE IT EMPTY TO REMOVE THE NAME.");
// A yes/no question over the whole screen.
// `danger`: drawn in red, for a warning.
void drawConfirm(Canvas& c, const std::string& question, const std::string& hint, bool danger = false);
