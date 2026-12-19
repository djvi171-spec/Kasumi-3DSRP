#ifndef N3DS_HELP_CONTENT_H
#define N3DS_HELP_CONTENT_H

#define HELP_PAGE_COUNT 9
#define HELP_PAGE_LINES 11
#define HELP_LINE_WIDTH 39
/* Each point has its own row and a blank row below it. Body ends at row 23;
 * navigation remains separate at rows 27 and 28 on the 30-row display. */
#define HELP_LINE_ROW(point) (3u + 2u * (point))

static const char *const help_page_titles[HELP_PAGE_COUNT] = {
    "Getting started",
    "Physical controls",
    "Touch controls",
    "Session and exit",
    "Settings",
    "Bottom views",
    "Magnifier",
    "Consoles and pairing",
    "Credits and license",
};

static const char *const help_pages[HELP_PAGE_COUNT][HELP_PAGE_LINES] = {
    {
        "- Connect uses the selected pairing.",
        "- First setup: Consoles > Add console.",
        "- Turn it on if wake is unavailable.",
        "- In menus: Up/Down selects; A opens.",
        "- B returns from a submenu.",
        "- Ready screen: Y opens Settings.",
        "- Ready screen: B returns to Kasumi.",
        "- During play: START opens Session.",
        "- SELECT opens the local magnifier.",
        "- Release controls before resuming.",
    },
    {
        "- 3DS B sends PS Cross.",
        "- 3DS A sends PS Circle.",
        "- 3DS Y sends PS Square.",
        "- 3DS X sends PS Triangle.",
        "- L / R send L2 / R2.",
        "- ZL / ZR send L1 / R1.",
        "- Circle Pad moves the left stick.",
        "- C-stick moves the right stick.",
        "- START / SELECT are local controls.",
    },
    {
        "- Grid: SHARE, PS, OPTION, L3 and R3.",
        "- PAD opens the large touch surface.",
        "- Lift after opening, then touch again.",
        "- Drag to swipe; keep touching to hold.",
        "- Lift to end the finger contact.",
        "- Pad edges: LEFT / RIGHT click.",
        "- BACK restores the previous controls.",
        "- After BACK, lift before touching.",
        "- One finger only; no multitouch.",
        "- Buttons and sticks still work.",
    },
    {
        "- START opens the Session menu.",
        "- Resume or B returns to gameplay.",
        "- Settings and Help open locally.",
        "- Settings > Sixaxis toggles motion.",
        "- Sixaxis starts OFF on entry.",
        "- Disconnect: keep awake or enter rest.",
        "- Rest Mode is not a full power off.",
        "- Back to Kasumi disconnects too.",
        "- Ready: B returns to the hub.",
        "- Confirmations start with Cancel.",
    },
    {
        "- Up/Down selects; Left/Right edits.",
        "- Video changes apply next connection.",
        "- Touch grid shows/hides the overlay.",
        "- Hidden touch controls stay active.",
        "- Bottom view has three choices.",
        "- Hold for HUD opens button settings.",
        "- A reopens the selected Hold setup.",
        "- Push Options: send Options on entry.",
        "- Also sends Options when resuming.",
        "- Options may pause a game.",
        "- B / START returns to the prior menu.",
    },
    {
        "- Blank: black with an optional grid.",
        "- HUD: show the chosen magnified crop.",
        "- Resize HUD: SELECT twice, then L/R.",
        "- Hold: enabled buttons show the crop.",
        "- In Hold setup, A/Left/Right toggles.",
        "- Keep one ON; choose Blank otherwise.",
        "- Selected buttons reach the console.",
        "- Grid toggle affects normal controls.",
        "- PAD mode replaces the bottom view.",
    },
    {
        "- SELECT: Reading, then HUD setup.",
        "- SELECT again returns to gameplay.",
        "- Circle Pad pans the selected crop.",
        "- L zooms out; R zooms in.",
        "- Y centres the selected crop.",
        "- B returns directly to game controls.",
        "- START opens the Session menu.",
        "- Both crop positions persist.",
        "- These controls are local to the 3DS.",
    },
    {
        "- Up/Down highlights; A sets Primary.",
        "- * marks the address used by Connect.",
        "- X adds an address; reuses pairing.",
        "- Add console asks for its IP address.",
        "- PS4 needs system software 8.0+.",
        "- PS4: Remote Play > Add Device.",
        "- PS5: Remote Play > Link Device.",
        "- Enter a Base64 PSN account ID.",
        "- Enter its 8-digit pairing code.",
        "- Y edits the highlighted IP address.",
        "- Edit keeps pairing; no PIN needed.",
    },
    {
        "- Powered by Chiaki-ng.",
        "- Thanks to Chiaki / chiaki-ng authors.",
        "- 3DS port/interface: AuroraStudios84.",
        "- AGPLv3 with the OpenSSL exception.",
        "- No warranty; see COPYING.",
        "- Share and modify under the AGPLv3.",
        "- Source/build details: README.",
        "- Keep original credits and licenses.",
        "- Contact:",
        "  github.com/aurorastudios84",
    },
};

#endif
