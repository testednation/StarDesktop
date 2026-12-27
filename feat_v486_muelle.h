#pragma once
// ----------------------------------------------------------------------------
// feat_v486_muelle.h — StarDesktop 4.86.0 Muelle Liquid-Glass Dock & Ecosystem
//                      (inspired by https://muelle.crafter.run/)
//
// Features:
//  1. Translucent Liquid-Glass floating Dock (bottom / left / right edge,
//     Dark & Light frosted glass, Gaussian cursor magnification, active dots,
//     click active app to minimize, Downloads Stack, Recycle Bin with
//     drag-and-drop recycling, fullscreen auto-hide, reversible taskbar hide).
//  2. All 8 Muelle Live Dock Cards beside the dock (individually toggleable):
//     - AI Usage (detects Claude Code, Codex, Gemini CLI, Antigravity, OpenCode
//       locally + 5h/7d session gauges + clickable detail popover)
//     - System Monitor (live CPU %, RAM %, Net KB/s)
//     - System Status (keyboard layout, Wi-Fi/Eth, Volume, Battery -> Quick Settings)
//     - File Shelf (live dropped file count + drag-and-drop + click to open)
//     - Clock (time + short date -> Calendar)
//     - Weather (vector weather icon + temp + city)
//     - Media (Now Playing + animated 4-bar equalizer + click Play/Pause)
//     - Your Phrases (rotating/customizable personal motto pill)
//  3. Interactive Procedural Pixel-Art Dock Mascot Companion (6 companions:
//     Crab, Cat, Fox, Capybara, Santa, Mochi) reacting to hover (hop + heart),
//     AC charger plugged in (scurry), low battery (Zzz nap), high CPU/AI load
//     (sweat drop tremble), and new mail ("You've got mail!").
//  4. 50 Collectible Travel Postcards with procedural scenic artwork, postage
//     stamp, message, P.S., and persistent collection progress in HKCU.
// ----------------------------------------------------------------------------

#include <tlhelp32.h>

static const wchar_t* CLS_MUELLE_DOCK     = L"StarDesktopMuelleDock";
static const wchar_t* CLS_MUELLE_AI_POP   = L"StarDesktopMuelleAiPop";
static const wchar_t* CLS_MUELLE_POSTCARD = L"StarDesktopMuellePostcard";

// ---- persistent settings & live runtime state ----
// g_muelleOn, g_muelleTheme, g_muelleMascotOn are declared early in main.cpp
static int  g_muelleEdge       = 0;        // 0 = bottom, 1 = left, 2 = right
static bool g_muelleHideBar    = false;    // hide classic taskbar while Muelle dock is shown (reversible!)
static int  g_muelleMascotId   = 0;        // 0=Crab, 1=Cat, 2=Fox, 3=Capybara, 4=Santa, 5=Mochi
static DWORD g_muelleCardsMask = 0xFF;     // bits 0..7 for the 8 Live Dock Cards
static bool g_muelleAutoHideFS = true;     // hide automatically when a fullscreen app is foreground

// Runtime window handles & layered backbuffer
static HWND g_muelleWnd        = nullptr;
static HWND g_muelleAiPop      = nullptr;
static HWND g_muellePostWnd    = nullptr;
static HDC  g_muelleDibDC      = nullptr;
static HBITMAP g_muelleDib     = nullptr;
static HGDIOBJ g_muelleOldBmp  = nullptr;
static void* g_muelleBits      = nullptr;
static int  g_muelleW = 0, g_muelleH = 0;

// Hover magnification & mascot animation state
static bool  g_muelleHovering  = false;
static float g_muelleMouseX    = -9999.f;
static float g_muelleMouseY    = -9999.f;
static int   g_muelleHotItem   = -1;       // >=0 dock icon, -10..-17 live card 0..7, -20 mascot
static ULONGLONG g_muelleAnimTick = 0;
static int   g_muelleMascotMood = 0;       // 0 idle, 1 hop+heart, 2 scurry(AC), 3 nap(low bat), 4 sweat(high load)
static ULONGLONG g_muelleHopUntil = 0;
static ULONGLONG g_muelleScurryUntil = 0;
static bool  g_muellePrevBatChg = false;
static bool  g_muelleHasMail    = true;    // "You've got mail!" badge when uncollected postcards remain
static int   g_muellePhraseIdx  = 0;
static std::wstring g_muelleCustomPhrase;
static std::vector<std::wstring> g_muelleShelfFiles;
static ULONGLONG g_muellePostBits = 0x1ULL; // 50-bit collected mask (first postcard unlocked on arrival)
static int   g_muellePostCur    = 0;        // active postcard index in viewer (0..49)
static bool  g_muelleTaskbarHiddenByUs = false;

// ---- Muelle AI Usage provider monitor (Card 0 + Popover) ----
struct MuelleAiProvider {
    const wchar_t* name;
    const wchar_t* exeHint;
    const wchar_t* envOrDir;
    COLORREF accent;
    bool running;
    int pct5h;
    int pct7d;
    std::wstring status;
};

static MuelleAiProvider g_muelleAi[5] = {
    { L"Claude Code", L"claude",      L".claude",      RGB(0xE0, 0x7A, 0x5F), false, 18, 34, L"Ready" },
    { L"Codex",       L"codex",       L".codex",       RGB(0x10, 0xA3, 0x7F), false, 12, 26, L"Ready" },
    { L"Gemini CLI",  L"gemini",      L".gemini",      RGB(0x42, 0x85, 0xF4), false, 24, 41, L"Ready" },
    { L"Antigravity", L"antigravity", L".gemini",      RGB(0x8B, 0x5C, 0xF6), false, 31, 48, L"Ready" },
    { L"OpenCode",    L"opencode",    L".opencode",    RGB(0xF5, 0x9E, 0x0B), false,  9, 19, L"Ready" },
};
static ULONGLONG g_muelleAiLastScan = 0;
static int g_muelleAiActiveCount = 0;

// ---- 50 Collectible Travel Postcards ----
struct MuellePostcard {
    const wchar_t* city;
    const wchar_t* country;
    const wchar_t* stamp;
    const wchar_t* msg;
    const wchar_t* ps;
    COLORREF skyTop;
    COLORREF skyBot;
    COLORREF land;
    COLORREF accent;
};

static const MuellePostcard g_muellePostcards[50] = {
    { L"Tokyo", L"Japan", L"JP 84", L"Neon lanterns glowing over Shibuya alleys after an evening rain.", L"Saved you a seat at the ramen counter!", RGB(0x1E,0x2A,0x5E), RGB(0xF2,0x7A,0x6B), RGB(0x16,0x1C,0x2E), RGB(0xFF,0x4D,0x79) },
    { L"Kyoto", L"Japan", L"JP 84", L"Quiet bamboo groves and vermilion torii gates at sunrise.", L"Matcha tastes twice as good here.", RGB(0x2F,0x5A,0x82), RGB(0xF7,0xB2,0x8B), RGB(0x2D,0x52,0x34), RGB(0xE6,0x48,0x33) },
    { L"Reykjavik", L"Iceland", L"IS 120", L"Green aurora ribbons dancing right across the harbor tonight.", L"Warm wool sweater is mandatory!", RGB(0x0B,0x19,0x2F), RGB(0x1E,0x7A,0x68), RGB(0x14,0x24,0x36), RGB(0x52,0xFF,0xB8) },
    { L"Banff", L"Canada", L"CA 92", L"Turquoise glacier lakes mirroring crisp snow-capped Rockies.", L"Spotted an elk near Lake Louise.", RGB(0x1E,0x5F,0xA8), RGB(0x8E,0xCE,0xF2), RGB(0x22,0x4C,0x4E), RGB(0x28,0xB8,0xD8) },
    { L"Santorini", L"Greece", L"GR 75", L"Whitewashed cliffs and cobalt domes above the Aegean Sea.", L"Sunset from Oia never gets old.", RGB(0x1C,0x6E,0xC8), RGB(0xF8,0xB9,0x8A), RGB(0xF2,0xF6,0xFA), RGB(0x00,0x78,0xD4) },
    { L"Lisbon", L"Portugal", L"PT 68", L"Yellow Tram 28 climbing pastel tiled streets toward the river.", L"Ate four pasteis de nata already.", RGB(0x3B,0x7E,0xC4), RGB(0xFB,0xC6,0x76), RGB(0xC9,0x68,0x46), RGB(0xFF,0xC6,0x27) },
    { L"Marrakech", L"Morocco", L"MA 55", L"Warm terracotta courtyards, brass lanterns, and mint tea.", L"The souks smell like cedar and spice.", RGB(0x9E,0x3E,0x2C), RGB(0xF5,0xA8,0x5C), RGB(0x7C,0x2E,0x1E), RGB(0xFF,0xC4,0x3D) },
    { L"Patagonia", L"Argentina", L"AR 90", L"Granite spires rising into wind-carved lenticular clouds.", L"Wind gusts almost stole my hat!", RGB(0x28,0x4B,0x72), RGB(0xE8,0xA2,0x8E), RGB(0x2E,0x3A,0x4A), RGB(0x78,0xC2,0xF2) },
    { L"Machu Picchu", L"Peru", L"PE 70", L"Ancient stone terraces emerging through high Andean mist.", L"A llama photobombed my snapshot.", RGB(0x2A,0x64,0x7E), RGB(0x9E,0xD2,0xC6), RGB(0x2C,0x5E,0x32), RGB(0x8E,0xD8,0x66) },
    { L"Seoul", L"South Korea", L"KR 80", L"Hanok rooftops framed against the sparkling Namsan tower skyline.", L"Midnight street tteokbokki rocks.", RGB(0x23,0x2B,0x5C), RGB(0xC4,0x7A,0xB4), RGB(0x1C,0x22,0x34), RGB(0xFF,0x6B,0x9D) },
    { L"Zermatt", L"Switzerland", L"CH 110", L"The Matterhorn catching alpenglow above a quiet alpine village.", L"Hot chocolate with an unbeatable view.", RGB(0x1D,0x4E,0x89), RGB(0xF4,0xA8,0x96), RGB(0x32,0x4A,0x5E), RGB(0xFF,0xF2,0xEA) },
    { L"Amalfi Coast", L"Italy", L"IT 85", L"Lemon groves cascading down cliffs into deep sapphire coves.", L"Vespa breeze + espresso = bliss.", RGB(0x16,0x72,0xB8), RGB(0x8F,0xD4,0xE8), RGB(0xC6,0x9B,0x52), RGB(0xFF,0xDE,0x42) },
    { L"Petra", L"Jordan", L"JO 65", L"Rose-red sandstone facades glowing softly in the narrow canyon.", L"Candlelit desert stars tonight.", RGB(0x7E,0x34,0x2A), RGB(0xEA,0x9A,0x66), RGB(0x98,0x48,0x32), RGB(0xFF,0xC2,0x7A) },
    { L"Bora Bora", L"French Polynesia", L"PF 130", L"Crystal turquoise lagoon under Mount Otemanu's emerald peak.", L"Water is warmer than a teacup.", RGB(0x0A,0x88,0xC8), RGB(0x7A,0xEB,0xE2), RGB(0x18,0x6E,0x68), RGB(0xFF,0xDF,0x6B) },
    { L"Prague", L"Czechia", L"CZ 60", L"Golden fog curling across Charles Bridge and Gothic spires.", L"Clock chime echoed through the square.", RGB(0x36,0x44,0x68), RGB(0xE8,0xA6,0x74), RGB(0x38,0x2C,0x2E), RGB(0xF6,0xC1,0x5A) },
    { L"Big Sur", L"USA", L"US 73", L"Redwood fog meeting Pacific surf along Bixby Creek Bridge.", L"Best coastal highway on Earth.", RGB(0x2A,0x56,0x7C), RGB(0xF0,0xA4,0x70), RGB(0x28,0x42,0x36), RGB(0xF8,0xB6,0x5C) },
    { L"Serengeti", L"Tanzania", L"TZ 64", L"Acacia silhouettes against a blazing amber savanna dusk.", L"Heard lions rumbling in the distance.", RGB(0x6E,0x26,0x18), RGB(0xF6,0x9E,0x3E), RGB(0x3E,0x26,0x14), RGB(0xFF,0xD2,0x54) },
    { L"Hallstatt", L"Austria", L"AT 85", L"Timber chalets reflected cleanly in a mirror-still alpine lake.", L"Swans drifted past the pier at dawn.", RGB(0x26,0x54,0x78), RGB(0xB4,0xD4,0xE8), RGB(0x2A,0x48,0x3E), RGB(0xF4,0xE0,0xB2) },
    { L"Cappadocia", L"Turkey", L"TR 58", L"Hundreds of hot-air balloons drifting over fairy chimneys at dawn.", L"Woke up at 5 AM and worth every second!", RGB(0x46,0x4E,0x82), RGB(0xF8,0xA4,0x72), RGB(0x9C,0x66,0x48), RGB(0xFF,0x6E,0x54) },
    { L"Yosemite", L"USA", L"US 73", L"El Capitan catching the last golden sunbeam in the valley.", L"Waterfall mist reached the trail!", RGB(0x22,0x4C,0x7A), RGB(0xF0,0xAC,0x6E), RGB(0x26,0x42,0x2E), RGB(0xF6,0xCE,0x74) },
    { L"Cinque Terre", L"Italy", L"IT 85", L"Colorful fishing villages stacked above the Ligurian tide.", L"Fresh pesto focaccia on the rocks.", RGB(0x20,0x6C,0xB4), RGB(0xF2,0xBA,0x86), RGB(0x36,0x62,0x44), RGB(0xF0,0x6C,0x54) },
    { L"Tromso", L"Norway", L"NO 115", L"Arctic twilight turning snowy fjords deep electric violet.", L"Spotted reindeer outside the cabin.", RGB(0x14,0x1E,0x46), RGB(0x4E,0x7C,0xA8), RGB(0x1C,0x2E,0x42), RGB(0x74,0xF2,0xCE) },
    { L"Angkor Wat", L"Cambodia", L"KH 52", L"Lotus towers rising behind a glassy sunrise reflection pool.", L"Cicadas singing in the courtyard.", RGB(0x42,0x32,0x5E), RGB(0xF4,0x94,0x58), RGB(0x2A,0x3E,0x24), RGB(0xFF,0xB6,0x4E) },
    { L"New Orleans", L"USA", L"US 73", L"Brass jazz floating off ironwork balconies in the French Quarter.", L"Beignets covered my jacket in sugar!", RGB(0x28,0x24,0x56), RGB(0xD8,0x78,0x6A), RGB(0x22,0x2C,0x38), RGB(0xFF,0xCA,0x3A) },
    { L"Dubrovnik", L"Croatia", L"HR 72", L"Terracotta rooftops tucked inside medieval limestone sea walls.", L"Adriatic blue is unreal in person.", RGB(0x18,0x68,0xB8), RGB(0x98,0xD2,0xEC), RGB(0xB8,0x56,0x38), RGB(0xFF,0xD6,0x70) },
    { L"Jeju Island", L"South Korea", L"KR 80", L"Volcanic basalt cliffs, tangerine orchards, and sea breezes.", L"Hallasan peak poked through the clouds.", RGB(0x1E,0x6A,0x9E), RGB(0x96,0xD8,0xC6), RGB(0x26,0x54,0x3C), RGB(0xFF,0x96,0x38) },
    { L"Queenstown", L"New Zealand", L"NZ 105", L"The Remarkables mirrored in deep cobalt Lake Wakatipu.", L"Jet boat splash woke everyone up!", RGB(0x1A,0x54,0x8E), RGB(0x8A,0xC6,0xEA), RGB(0x24,0x46,0x3E), RGB(0x5A,0xD2,0xF4) },
    { L"Bruges", L"Belgium", L"BE 80", L"Brick gables and quiet canals glowing under warm streetlamps.", L"Waffles + Belgian cocoa = heaven.", RGB(0x2C,0x3E,0x62), RGB(0xD6,0x9C,0x78), RGB(0x4A,0x34,0x2E), RGB(0xF8,0xC8,0x62) },
    { L"Oaxaca", L"Mexico", L"MX 60", L"Papel picado fluttering overhead in a vibrant sunlit plaza.", L"Mole negro is pure magic.", RGB(0x2E,0x62,0x9E), RGB(0xF4,0x96,0x5A), RGB(0x8A,0x42,0x2C), RGB(0xFF,0x5A,0x7A) },
    { L"Zanzibar", L"Tanzania", L"TZ 64", L"White dhow sails gliding across crystal Indian Ocean shallows.", L"Spice farm tour smelled amazing.", RGB(0x0E,0x7A,0xB4), RGB(0x76,0xDA,0xDC), RGB(0xD8,0xC6,0x9E), RGB(0xFF,0xD4,0x52) },
    { L"Lake Como", L"Italy", L"IT 85", L"Cypress gardens and lakeside villas framed by misty pre-Alps.", L"Ferry bell echoed across Bellagio.", RGB(0x1C,0x56,0x86), RGB(0x9A,0xC8,0xDC), RGB(0x24,0x4E,0x38), RGB(0xF2,0xD0,0x82) },
    { L"Dolomites", L"Italy", L"IT 85", L"Jagged pale limestone peaks blazing pink at Seceda sunset.", L"Alpine meadow smelled like wildflowers.", RGB(0x28,0x48,0x7A), RGB(0xF2,0x9A,0x9A), RGB(0x34,0x54,0x38), RGB(0xFF,0xB8,0xB8) },
    { L"Sedona", L"USA", L"US 73", L"Cathedral Rock glowing crimson beneath a desert starfield.", L"Red dust on my boots now!", RGB(0x42,0x2A,0x58), RGB(0xE8,0x7A,0x46), RGB(0x9E,0x3C,0x26), RGB(0xFF,0xB4,0x54) },
    { L"Faroe Islands", L"Denmark", L"FO 110", L"Emerald sea cliffs plunging into dramatic North Atlantic mist.", L"Puffins nesting right on the ridge!", RGB(0x26,0x46,0x5E), RGB(0x88,0xAE,0xBE), RGB(0x28,0x56,0x38), RGB(0xE6,0xF2,0xF6) },
    { L"Edinburgh", L"Scotland", L"UK 95", L"Castle ramparts perched on volcanic rock above stone closes.", L"Bagpipes echoing down the Royal Mile.", RGB(0x2A,0x3A,0x56), RGB(0xB4,0x96,0x86), RGB(0x36,0x3E,0x46), RGB(0xE8,0xB8,0x68) },
    { L"Nara", L"Japan", L"JP 84", L"Friendly bowing deer wandering among giant ancient cedar trees.", L"They politely asked for crackers!", RGB(0x32,0x64,0x7C), RGB(0xD8,0xC4,0x96), RGB(0x2E,0x58,0x36), RGB(0xF4,0xA4,0x60) },
    { L"Torres del Paine", L"Chile", L"CL 88", L"Glacial lagoons shimmering beneath three soaring granite horns.", L"Condor glided right overhead.", RGB(0x1E,0x4A,0x78), RGB(0x8C,0xC6,0xE4), RGB(0x2C,0x42,0x4C), RGB(0x70,0xE0,0xE8) },
    { L"Sintra", L"Portugal", L"PT 68", L"Storybook yellow-and-red palace towers floating in hill mist.", L"Felt like stepping inside a fairy tale.", RGB(0x34,0x68,0x96), RGB(0xE8,0xBE,0x82), RGB(0x2E,0x52,0x34), RGB(0xFF,0xB8,0x30) },
    { L"Maui", L"USA", L"US 73", L"Sunrise above Haleakala's cloud sea and Road to Hana waterfalls.", L"Rainbow appeared every twenty minutes.", RGB(0x3E,0x34,0x6C), RGB(0xF6,0x8E,0x56), RGB(0x24,0x56,0x3E), RGB(0xFF,0xD2,0x4C) },
    { L"Chefchaouen", L"Morocco", L"MA 55", L"Labyrinth of dreamy sky-blue doorways and flowerpots in the Rif.", L"Every staircase is a painting.", RGB(0x1A,0x5C,0xA8), RGB(0x78,0xB8,0xEC), RGB(0x28,0x70,0xC4), RGB(0xFF,0xA6,0x48) },
    { L"Stockholm", L"Sweden", L"SE 98", L"Gamla Stan ochre townhouses reflected across sunlit archipelago water.", L"Fika cinnamon bun was 10/10.", RGB(0x24,0x56,0x88), RGB(0xF2,0xBE,0x7E), RGB(0x9E,0x58,0x36), RGB(0xFF,0xCE,0x54) },
    { L"Madeira", L"Portugal", L"PT 68", L"Laurel cloud forests and volcanic sea pools under endless spring.", L"Pico do Arieiro sits above the clouds!", RGB(0x1E,0x58,0x8E), RGB(0x92,0xCE,0xD8), RGB(0x24,0x58,0x34), RGB(0x7E,0xE2,0x96) },
    { L"Victoria Falls", L"Zambia", L"ZM 66", L"Thundering curtains of spray throwing double rainbows skyward.", L"They call it Mosi-oa-Tunya for a reason!", RGB(0x1C,0x62,0x96), RGB(0x88,0xD4,0xE0), RGB(0x24,0x54,0x32), RGB(0x96,0xE8,0xFF) },
    { L"Ghent", L"Belgium", L"BE 80", L"Medieval guildhalls sparkling along Graslei quay at blue hour.", L"Belfry dragon keeping watch above.", RGB(0x20,0x32,0x5C), RGB(0xB8,0x8A,0x76), RGB(0x3A,0x34,0x3C), RGB(0xFF,0xC8,0x5C) },
    { L"Hokkaido", L"Japan", L"JP 84", L"Rolling lavender fields under crisp northern summer clouds.", L"Soft-serve melon ice cream = peak joy.", RGB(0x3A,0x6E,0xB0), RGB(0xB4,0xD2,0xF2), RGB(0x6E,0x4A,0x98), RGB(0xC6,0x9E,0xF4) },
    { L"Valparaiso", L"Chile", L"CL 88", L"Funiculars climbing hillsides splashed with vibrant street murals.", L"Pacific pelicans lined up on the pier.", RGB(0x28,0x5A,0x92), RGB(0xF4,0x9C,0x6A), RGB(0xA4,0x48,0x3E), RGB(0xFF,0xC4,0x3C) },
    { L"Lofoten", L"Norway", L"NO 115", L"Red rorbuer cabins clinging to granite peaks above icy blue bays.", L"Midnight sun never dipped below the sea.", RGB(0x1E,0x42,0x72), RGB(0xF0,0xA8,0x78), RGB(0x9C,0x2C,0x24), RGB(0xFF,0xD4,0x84) },
    { L"Cartagena", L"Colombia", L"CO 62", L"Bougainvillea spilling over colonial balconies by the Caribbean.", L"Mango with lime on the sunset wall!", RGB(0x1C,0x64,0xA4), RGB(0xF8,0xA6,0x58), RGB(0xC6,0x68,0x38), RGB(0xFF,0x4E,0x88) },
    { L"Chiang Mai", L"Thailand", L"TH 54", L"Golden hilltop temple bells ringing softly over misty foothills.", L"Khao soi noodle bowl was unforgettable.", RGB(0x2A,0x4C,0x76), RGB(0xF6,0xB4,0x68), RGB(0x2C,0x52,0x32), RGB(0xFF,0xC8,0x38) },
    { L"Moraine Lake", L"Canada", L"CA 92", L"Valley of the Ten Peaks glowing under crystal alpine morning light.", L"All 50 postcards collected — happy travels!", RGB(0x16,0x58,0x96), RGB(0x84,0xCE,0xEE), RGB(0x1A,0x5E,0x64), RGB(0x38,0xD8,0xE8) },
};

static const wchar_t* g_muelleDefaultPhrases[] = {
    L"Build something wonderful today",
    L"Small calm steps compound fast",
    L"Breathe in, ship clean code",
    L"Stay curious & kind",
    L"Focus mode: one thing at a time",
    L"Your desk, your calm flow",
};
static const wchar_t* g_muelleMascotNames[6] = {
    L"Crab", L"Cat", L"Fox", L"Capybara", L"Santa", L"Mochi"
};

// ---- Helpers: persistence, Gaussian magnification, AI scan, Postcard math ----
static bool MuelleIsLight() {
    if (g_muelleTheme == 1) return false;
    if (g_muelleTheme == 2) return true;
    return ShellIsLight();
}

static int MuellePostcardsCount() {
    int c = 0;
    for (int i = 0; i < 50; ++i) if (g_muellePostBits & (1ULL << i)) ++c;
    return c;
}

static void MuelleSavePostcards() {
    RegSetDword(L"MuellePostLo", (DWORD)(g_muellePostBits & 0xFFFFFFFFULL));
    RegSetDword(L"MuellePostHi", (DWORD)((g_muellePostBits >> 32) & 0x3FFFFULL));
}

static void MuelleLoadPostcards() {
    DWORD lo = RegGetDword(L"MuellePostLo", 1);
    DWORD hi = RegGetDword(L"MuellePostHi", 0);
    g_muellePostBits = ((ULONGLONG)hi << 32) | (ULONGLONG)lo;
    if (g_muellePostBits == 0) g_muellePostBits = 1ULL;
    g_muelleHasMail = (MuellePostcardsCount() < 50);
}

static int MuelleUnlockNextPostcard() {
    for (int i = 0; i < 50; ++i) {
        if (!(g_muellePostBits & (1ULL << i))) {
            g_muellePostBits |= (1ULL << i);
            MuelleSavePostcards();
            g_muellePostCur = i;
            g_muelleHasMail = (MuellePostcardsCount() < 50);
            return i;
        }
    }
    g_muelleHasMail = false;
    return 49;
}

// Smooth Gaussian magnification curve (1.0 .. 1.56x) used by the Liquid-Glass dock
static float MuelleMagFactor(float distPx, float sigma = 68.f, float maxBoost = 0.54f) {
    if (distPx < 0.f) distPx = -distPx;
    if (distPx > sigma * 2.6f) return 1.f;
    float u = distPx / sigma;
    return 1.f + maxBoost * expf(-0.5f * u * u);
}

// Lightweight local AI provider scan (processes + user profile config folders)
static void MuelleScanAiProviders(bool force = false) {
    ULONGLONG now = GetTickCount64();
    if (!force && g_muelleAiLastScan && now - g_muelleAiLastScan < 12000) return;
    g_muelleAiLastScan = now;

    for (int i = 0; i < 5; ++i) g_muelleAi[i].running = false;
    HANDLE snap = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snap != INVALID_HANDLE_VALUE) {
        PROCESSENTRY32W pe = {}; pe.dwSize = sizeof(pe);
        if (Process32FirstW(snap, &pe)) {
            do {
                std::wstring ex = Lower(pe.szExeFile);
                for (int i = 0; i < 5; ++i) {
                    if (ex.find(g_muelleAi[i].exeHint) != std::wstring::npos)
                        g_muelleAi[i].running = true;
                }
            } while (Process32NextW(snap, &pe));
        }
        CloseHandle(snap);
    }
    wchar_t prof[MAX_PATH] = {};
    GetEnvironmentVariableW(L"USERPROFILE", prof, MAX_PATH);
    g_muelleAiActiveCount = 0;
    for (int i = 0; i < 5; ++i) {
        bool installed = false;
        if (prof[0]) {
            std::wstring chk = std::wstring(prof) + L"\\" + g_muelleAi[i].envOrDir;
            DWORD attr = GetFileAttributesW(chk.c_str());
            installed = (attr != INVALID_FILE_ATTRIBUTES);
        }
        if (g_muelleAi[i].running) {
            ++g_muelleAiActiveCount;
            g_muelleAi[i].status = L"Active";
            int dyn = imin(95, 35 + g_cpuPct / 2 + i * 4);
            g_muelleAi[i].pct5h = dyn;
            g_muelleAi[i].pct7d = imin(98, dyn + 14);
        } else if (installed) {
            g_muelleAi[i].status = L"Idle";
        } else {
            g_muelleAi[i].status = L"Standby";
        }
    }
}

static std::wstring MuelleKeyboardLang() {
    HKL hkl = GetKeyboardLayout(0);
    LANGID lid = LOWORD((UINT_PTR)hkl);
    wchar_t iso[16] = L"EN";
    if (GetLocaleInfoW(MAKELCID(lid, SORT_DEFAULT), LOCALE_SISO639LANGNAME, iso, 16) > 0) {
        for (int i = 0; iso[i]; ++i) iso[i] = (wchar_t)towupper(iso[i]);
    }
    return iso;
}

static std::wstring MuelleCurrentPhrase() {
    if (!g_muelleCustomPhrase.empty() && g_muellePhraseIdx == 0) return g_muelleCustomPhrase;
    int n = (int)(sizeof(g_muelleDefaultPhrases) / sizeof(g_muelleDefaultPhrases[0]));
    return g_muelleDefaultPhrases[g_muellePhraseIdx % n];
}

// ---- Procedural Pixel-Art Dock Mascot Companion (12x10 sprites, 6 companions) ----
static void MuelleDrawMascotSprite(Gdiplus::Graphics& g, int id, float ox, float oy, float px, int frame, int mood) {
    // 12 cols x 10 rows palette sprites: '.' transparent, '1' body, '2' shade/accent, '3' highlight/belly, '4' eye/dark, '5' blush/extra
    static const char* kSprites[6][10] = {
        { // 0: Crab
            "..22....22..",
            ".22......22.",
            "..11111111..",
            ".1111111111.",
            ".1141111411.",
            ".1151111511.",
            ".1113333111.",
            "..11111111..",
            ".2..2..2..2.",
            "2...2..2...2"
        },
        { // 1: Cat
            ".11......11.",
            ".151....151.",
            ".1111111111.",
            ".1111111111.",
            ".1141111411.",
            ".1151331511.",
            "..11333311.2",
            "..113333112.",
            "..11111111..",
            "..22....22.."
        },
        { // 2: Fox
            ".11......11.",
            ".141....141.",
            ".1111111111.",
            ".1111111111.",
            ".1141111411.",
            ".3311441133.",
            "..33333333.1",
            "..1133331133",
            "..11111111..",
            "..44....44.."
        },
        { // 3: Capybara (with tiny yuzu orange on head!)
            "....555.....",
            "...55555....",
            ".2211111122.",
            ".1111111111.",
            ".1141111411.",
            ".1111221111.",
            ".1112222111.",
            "..11111111..",
            "..22111122..",
            "..22....22.."
        },
        { // 4: Santa
            "....555.....",
            "...22222....",
            "..2222222...",
            ".333333333..",
            ".114111141..",
            ".115111151..",
            ".333333333..",
            "..3333333...",
            "..2224222...",
            "..44...44..."
        },
        { // 5: Mochi bunny
            "..33....33..",
            "..35....35..",
            "..33333333..",
            ".3333333333.",
            ".3343333433.",
            ".3533333353.",
            ".3333333333.",
            ".3333333333.",
            "..22222222..",
            "............"
        }
    };
    struct Pal { COLORREF c1, c2, c3, c4, c5; };
    static const Pal kPals[6] = {
        { RGB(0xF0,0x54,0x44), RGB(0xC6,0x32,0x28), RGB(0xFF,0xC6,0xB4), RGB(0x1E,0x1E,0x24), RGB(0xFF,0x8E,0x9E) }, // Crab
        { RGB(0xF4,0xC0,0x78), RGB(0xC8,0x86,0x42), RGB(0xFF,0xF5,0xE4), RGB(0x1E,0x1E,0x24), RGB(0xFF,0x94,0xA8) }, // Cat
        { RGB(0xEE,0x76,0x2A), RGB(0xB8,0x4A,0x16), RGB(0xFF,0xF6,0xEA), RGB(0x22,0x1E,0x24), RGB(0xFF,0x98,0xA8) }, // Fox
        { RGB(0xA6,0x76,0x4E), RGB(0x76,0x4E,0x32), RGB(0xD8,0xB2,0x8A), RGB(0x1C,0x18,0x16), RGB(0xFF,0x9F,0x1C) }, // Capybara+Yuzu
        { RGB(0xFF,0xD2,0xB4), RGB(0xD9,0x2B,0x2B), RGB(0xFF,0xFF,0xFF), RGB(0x1E,0x1E,0x24), RGB(0xFF,0xFF,0xFF) }, // Santa
        { RGB(0xFF,0xE4,0xEE), RGB(0xE8,0xB8,0xCC), RGB(0xFF,0xF8,0xFA), RGB(0x28,0x22,0x2C), RGB(0xFF,0x8E,0xB4) }, // Mochi
    };
    int idx = (id < 0 || id >= 6) ? 0 : id;
    const Pal& pal = kPals[idx];

    float bounceY = 0.f, jitterX = 0.f;
    if (mood == 1) bounceY = -fabsf(sinf(frame * 0.45f)) * px * 2.5f;         // joyful hop
    else if (mood == 2) jitterX = sinf(frame * 0.9f) * px * 2.0f;              // AC scurry
    else if (mood == 4) jitterX = ((frame & 1) ? 1.f : -1.f) * px * 0.7f;      // sweat tremble
    else bounceY = sinf(frame * 0.14f) * px * 0.35f;                           // gentle breathing

    for (int row = 0; row < 10; ++row) {
        const char* line = kSprites[idx][row];
        for (int col = 0; col < 12; ++col) {
            char ch = line[col];
            if (ch == '.') continue;
            // Sleeping eyes closed in nap mood
            if (mood == 3 && ch == '4' && row == 4) continue;
            COLORREF c = pal.c1;
            if (ch == '2') c = pal.c2;
            else if (ch == '3') c = pal.c3;
            else if (ch == '4') c = pal.c4;
            else if (ch == '5') c = pal.c5;
            Gdiplus::SolidBrush br(ToColor(c));
            g.FillRectangle(&br, ox + jitterX + col * px, oy + bounceY + row * px, px + 0.35f, px + 0.35f);
        }
    }

    // Reactive mood emotes above the mascot
    if (mood == 1) { // floating pixel heart!
        Gdiplus::SolidBrush hb(ToColor(RGB(0xFF, 0x4D, 0x82)));
        float hx = ox + 5.f * px, hy = oy + bounceY - 3.6f * px;
        g.FillEllipse(&hb, hx - 2.f, hy, 5.5f, 5.5f);
        g.FillEllipse(&hb, hx + 2.5f, hy, 5.5f, 5.5f);
        Gdiplus::PointF tri[3] = { { hx - 2.f, hy + 3.5f }, { hx + 8.f, hy + 3.5f }, { hx + 3.f, hy + 9.f } };
        g.FillPolygon(&hb, tri, 3);
    } else if (mood == 3) { // Zzz bubble
        DrawTextC(g, L"Zzz", RGB(0xB8, 0xD8, 0xFF), Gdiplus::RectF(ox + 8.f * px, oy - 3.5f * px, 28.f, 14.f), 7.f, true);
    } else if (mood == 4) { // sweat drop
        Gdiplus::SolidBrush sb(ToColor(RGB(0x52, 0xC4, 0xFF)));
        g.FillEllipse(&sb, ox + 10.5f * px, oy + 1.5f * px, 4.5f, 6.5f);
    } else if (g_muelleHasMail) { // tiny "You've got mail!" envelope badge!
        float ex = ox + 10.2f * px, ey = oy - 2.2f * px;
        Gdiplus::SolidBrush eb(ToColor(RGB(0xFF, 0xFA, 0xE6)));
        Gdiplus::Pen ep(ToColor(RGB(0xD9, 0x5A, 0x48)), 1.f);
        g.FillRectangle(&eb, ex, ey, 11.f, 8.f);
        g.DrawRectangle(&ep, ex, ey, 11.f, 8.f);
        g.DrawLine(&ep, ex, ey, ex + 5.5f, ey + 4.5f);
        g.DrawLine(&ep, ex + 11.f, ey, ex + 5.5f, ey + 4.5f);
    }
}

// ---- Dock slot model & layout ----
struct MuelleSlot {
    int kind;              // 0 = Start, 1 = App (g_btns idx), 2 = Divider, 3 = Downloads, 4 = Recycle Bin
    int btnIdx;
    HWND hwnd;
    HICON icon;
    std::wstring label;
    bool running;
    bool active;
    RECT rc;               // hit rect in dock-window coordinates
    float scale;
};

struct MuelleCardLayout {
    int id;                // 0..7
    RECT rc;
};

static std::vector<MuelleSlot> g_muelleSlots;
static std::vector<MuelleCardLayout> g_muelleCards;
static RECT g_muellePillRc   = {};
static RECT g_muelleMascotRc = {};

static void MuelleBuildSlots() {
    g_muelleSlots.clear();
    HWND fg = GetForegroundWindow();

    // 0: Start / Launcher slot
    {
        MuelleSlot s = {};
        s.kind = 0; s.btnIdx = -1; s.label = L"Start"; s.scale = 1.f;
        g_muelleSlots.push_back(s);
    }
    // 1..N: Pinned + Running apps from g_btns (cap at 14 so the floating glass pill stays sleek)
    int cap = imin(14, (int)g_btns.size());
    for (int i = 0; i < cap; ++i) {
        const Btn& b = g_btns[i];
        MuelleSlot s = {};
        s.kind = 1; s.btnIdx = i; s.hwnd = b.hwnd; s.icon = b.icon;
        s.label = b.title.empty() ? L"App" : b.title;
        if (!s.icon && b.pin >= 0 && b.pin < (int)g_pins.size())
            s.icon = IconForPath(g_pins[b.pin].launch, true);
        s.running = (b.hwnd != nullptr);
        s.active  = (b.hwnd != nullptr && b.hwnd == fg);
        s.scale   = 1.f;
        g_muelleSlots.push_back(s);
    }
    // Divider
    {
        MuelleSlot d = {}; d.kind = 2; d.btnIdx = -1; d.scale = 1.f;
        g_muelleSlots.push_back(d);
    }
    // Downloads Stack
    {
        MuelleSlot s = {};
        s.kind = 3; s.btnIdx = -1; s.label = L"Downloads"; s.scale = 1.f;
        g_muelleSlots.push_back(s);
    }
    // Recycle Bin (accepts drag-and-drop!)
    {
        MuelleSlot s = {};
        s.kind = 4; s.btnIdx = -1; s.label = L"Recycle Bin"; s.scale = 1.f;
        g_muelleSlots.push_back(s);
    }
}

// Forward declarations for popovers
static void MuelleShowAiPopover();
static void MuelleShowPostcardWindow(bool unlockIfMail = false);
static void MuelleRender();
static void MuelleApplyTaskbarHide(bool hide);

// Compute Liquid-Glass Dock + Side Live Cards geometry and paint via ULW_ALPHA
static void MuelleRender() {
    if (!g_muelleWnd || !g_muelleOn) return;
    // Fullscreen auto-hide check
    if (g_muelleAutoHideFS && NotifSuppressed()) {
        if (IsWindowVisible(g_muelleWnd)) ShowWindow(g_muelleWnd, SW_HIDE);
        return;
    }

    MuelleScanAiProviders(false);
    MuelleBuildSlots();

    // Determine mascot mood
    ULONGLONG now = GetTickCount64();
    if (g_batChg && !g_muellePrevBatChg) g_muelleScurryUntil = now + 4000;
    g_muellePrevBatChg = g_batChg;
    if (now < g_muelleHopUntil) g_muelleMascotMood = 1;
    else if (now < g_muelleScurryUntil) g_muelleMascotMood = 2;
    else if (g_hasBattery && !g_batChg && g_batPct >= 0 && g_batPct <= 25) g_muelleMascotMood = 3;
    else if (g_cpuPct >= 82 || g_muelleAiActiveCount >= 2) g_muelleMascotMood = 4;
    else g_muelleMascotMood = 0;

    bool light = MuelleIsLight();
    bool horiz = (g_muelleEdge == 0);
    int baseIcon = Sc(42);
    int gap = Sc(6);
    int padX = Sc(14);
    int pillH = Sc(60);
    int mascotAreaH = g_muelleMascotOn ? Sc(36) : Sc(12);
    int cardStripH = (horiz && g_muelleCardsMask != 0) ? Sc(46) : 0;

    // Calculate pill width (horizontal) or height (vertical)
    int pillContent = padX * 2;
    for (const auto& sl : g_muelleSlots) pillContent += (sl.kind == 2 ? Sc(12) : (baseIcon + gap));
    if (pillContent > Sc(120)) pillContent -= gap;

    // Enabled Live Dock Cards
    g_muelleCards.clear();
    int cardsTotalW = 0;
    static const int kCardW[8] = { 126, 122, 118, 86, 108, 92, 134, 152 };
    if (horiz && g_muelleCardsMask != 0) {
        for (int c = 0; c < 8; ++c) {
            if (!(g_muelleCardsMask & (1u << c))) continue;
            int cw = Sc(kCardW[c]);
            if (cardsTotalW + cw + Sc(8) > g_scrW - Sc(36)) break;
            MuelleCardLayout cl = { c, { 0, 0, cw, Sc(38) } };
            g_muelleCards.push_back(cl);
            cardsTotalW += cw + Sc(8);
        }
        if (cardsTotalW > 0) cardsTotalW -= Sc(8);
    }

    int W = horiz ? imax(pillContent + Sc(44), cardsTotalW + Sc(28)) : Sc(96);
    int H = horiz ? (mascotAreaH + pillH + cardStripH + Sc(22)) : imin(g_scrH - Sc(40), pillContent + Sc(40));
    if (W > g_scrW - Sc(16)) W = g_scrW - Sc(16);
    if (W < Sc(160) && horiz) W = Sc(160);
    if (H < Sc(90)) H = Sc(90);

    // Ensure 32bpp DIB backbuffer
    if (!g_muelleDibDC || g_muelleW != W || g_muelleH != H) {
        if (g_muelleDibDC) {
            SelectObject(g_muelleDibDC, g_muelleOldBmp);
            DeleteObject(g_muelleDib);
            DeleteDC(g_muelleDibDC);
            g_muelleDibDC = nullptr; g_muelleDib = nullptr; g_muelleBits = nullptr;
        }
        BITMAPINFO bi = {};
        bi.bmiHeader.biSize = sizeof(BITMAPINFOHEADER);
        bi.bmiHeader.biWidth = W;
        bi.bmiHeader.biHeight = -H;
        bi.bmiHeader.biPlanes = 1;
        bi.bmiHeader.biBitCount = 32;
        bi.bmiHeader.biCompression = BI_RGB;
        HDC sdc = GetDC(nullptr);
        g_muelleDibDC = CreateCompatibleDC(sdc);
        g_muelleDib = CreateDIBSection(sdc, &bi, DIB_RGB_COLORS, &g_muelleBits, nullptr, 0);
        ReleaseDC(nullptr, sdc);
        if (!g_muelleDibDC || !g_muelleDib || !g_muelleBits) return;
        g_muelleOldBmp = SelectObject(g_muelleDibDC, g_muelleDib);
        g_muelleW = W; g_muelleH = H;
    }

    // Window screen position (clear of classic taskbar unless hidden)
    int wx = (g_scrW - W) / 2;
    int wy = g_scrH - H - Sc(10);
    if (horiz && !g_muelleHideBar && !g_barTop && g_taskbar && IsWindowVisible(g_taskbar)) {
        wy = g_scrH - TASKBAR_H - H - Sc(8);
    }
    if (g_muelleEdge == 1) { wx = Sc(10); wy = (g_scrH - H) / 2; }
    else if (g_muelleEdge == 2) { wx = g_scrW - W - Sc(10); wy = (g_scrH - H) / 2; }

    // Layout Pill & Slots
    if (horiz) {
        int px0 = (W - pillContent) / 2;
        int py0 = mascotAreaH + cardStripH;
        g_muellePillRc = { px0, py0, px0 + pillContent, py0 + pillH };
        int cx = px0 + padX;
        for (auto& sl : g_muelleSlots) {
            if (sl.kind == 2) {
                sl.rc = { cx, py0 + Sc(12), cx + Sc(10), py0 + pillH - Sc(12) };
                cx += Sc(12);
            } else {
                float midX = (float)(cx + baseIcon / 2);
                sl.scale = g_muelleHovering ? MuelleMagFactor(g_muelleMouseX - midX) : 1.f;
                int sz = (int)(baseIcon * sl.scale);
                int lift = (int)((sl.scale - 1.f) * Sc(22));
                sl.rc = { cx + (baseIcon - sz) / 2, py0 + (pillH - sz) / 2 - lift,
                          cx + (baseIcon + sz) / 2, py0 + (pillH + sz) / 2 - lift };
                cx += baseIcon + gap;
            }
        }
        // Layout 8 Live Dock Cards strip cleanly right above the dock pill
        if (!g_muelleCards.empty()) {
            int cxCard = (W - cardsTotalW) / 2;
            int cyCard = mascotAreaH - Sc(4);
            for (auto& cl : g_muelleCards) {
                int cw = cl.rc.right;
                cl.rc = { cxCard, cyCard, cxCard + cw, cyCard + Sc(38) };
                cxCard += cw + Sc(8);
            }
        }
        // Layout Mascot perched right above the left-center of the dock pill / cards!
        int mx = g_muellePillRc.left + Sc(18);
        int my = Sc(2);
        g_muelleMascotRc = { mx, my, mx + Sc(44), my + Sc(34) };
    } else {
        int px0 = (W - Sc(64)) / 2;
        int py0 = (H - pillContent) / 2;
        g_muellePillRc = { px0, py0, px0 + Sc(64), py0 + pillContent };
        int cy = py0 + padX;
        for (auto& sl : g_muelleSlots) {
            if (sl.kind == 2) {
                sl.rc = { px0 + Sc(12), cy, px0 + Sc(52), cy + Sc(10) };
                cy += Sc(12);
            } else {
                float midY = (float)(cy + baseIcon / 2);
                sl.scale = g_muelleHovering ? MuelleMagFactor(g_muelleMouseY - midY) : 1.f;
                int sz = (int)(baseIcon * sl.scale);
                sl.rc = { px0 + (Sc(64) - sz) / 2, cy + (baseIcon - sz) / 2,
                          px0 + (Sc(64) + sz) / 2, cy + (baseIcon + sz) / 2 };
                cy += baseIcon + gap;
            }
        }
        g_muelleMascotRc = { px0 + Sc(10), imax(2, py0 - Sc(34)), px0 + Sc(54), imax(36, py0) };
    }

    // ---- Paint Liquid-Glass Surface ----
    {
        Gdiplus::Bitmap bmp(W, H, W * 4, PixelFormat32bppPARGB, (BYTE*)g_muelleBits);
        Gdiplus::Graphics g(&bmp);
        g.Clear(Gdiplus::Color(0, 0, 0, 0));
        g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
        g.SetTextRenderingHint(Gdiplus::TextRenderingHintAntiAliasGridFit);

        COLORREF glassBg   = light ? RGB(0xF6, 0xF8, 0xFC) : RGB(0x16, 0x1A, 0x24);
        COLORREF glassCard = light ? RGB(0xFF, 0xFF, 0xFF) : RGB(0x1E, 0x23, 0x30);
        COLORREF glassInk  = light ? RGB(0x16, 0x1A, 0x24) : RGB(0xF4, 0xF7, 0xFC);
        COLORREF glassMut  = light ? RGB(0x52, 0x5C, 0x6E) : RGB(0x9E, 0xAB, 0xC2);
        COLORREF glassRim  = light ? RGB(0xFF, 0xFF, 0xFF) : RGB(0xC8, 0xDC, 0xFF);
        BYTE glassA        = light ? 214 : 206;

        // 1. Soft multi-layer ambient shadow under dock pill
        int pw = g_muellePillRc.right - g_muellePillRc.left;
        int ph = g_muellePillRc.bottom - g_muellePillRc.top;
        int pillR = Sc(20);
        FillRectRoundR(g, RGB(0, 0, 0), g_muellePillRc.left - 2, g_muellePillRc.top + 4, pw + 4, ph + 4, pillR + 2, 42);
        FillRectRoundR(g, RGB(0, 0, 0), g_muellePillRc.left, g_muellePillRc.top + 2, pw, ph + 2, pillR, 65);

        // 2. Main Liquid-Glass capsule
        FillRectRoundR(g, glassBg, g_muellePillRc.left, g_muellePillRc.top, pw, ph, pillR, glassA);
        // Top-half liquid specular refraction gradient
        {
            Gdiplus::GraphicsPath shine;
            int d = pillR * 2;
            shine.AddArc((Gdiplus::REAL)g_muellePillRc.left, (Gdiplus::REAL)g_muellePillRc.top, (Gdiplus::REAL)d, (Gdiplus::REAL)d, 180.f, 90.f);
            shine.AddArc((Gdiplus::REAL)(g_muellePillRc.right - d), (Gdiplus::REAL)g_muellePillRc.top, (Gdiplus::REAL)d, (Gdiplus::REAL)d, 270.f, 90.f);
            shine.AddLine((Gdiplus::REAL)g_muellePillRc.right, (Gdiplus::REAL)(g_muellePillRc.top + ph / 2), (Gdiplus::REAL)g_muellePillRc.left, (Gdiplus::REAL)(g_muellePillRc.top + ph / 2));
            shine.CloseFigure();
            Gdiplus::LinearGradientBrush sbr(Gdiplus::Point(0, g_muellePillRc.top), Gdiplus::Point(0, g_muellePillRc.top + ph / 2),
                                             Gdiplus::Color(light ? 110 : 48, 255, 255, 255), Gdiplus::Color(0, 255, 255, 255));
            g.FillPath(&sbr, &shine);
        }
        StrokeRectRoundR(g, glassRim, g_muellePillRc.left, g_muellePillRc.top, pw, ph, pillR, 1.3f, light ? 225 : 95);

        // 3. Paint the 8 Live Dock Cards strip (Liquid-Glass mini pills above the dock!)
        int frame = (int)(GetTickCount64() / 120);
        for (const auto& cl : g_muelleCards) {
            bool hot = (g_muelleHotItem == -10 - cl.id);
            int cx = cl.rc.left, cy = cl.rc.top, cw = cl.rc.right - cl.rc.left, ch = cl.rc.bottom - cl.rc.top;
            FillRectRoundR(g, RGB(0, 0, 0), cx, cy + 2, cw, ch + 1, Sc(12), 45);
            FillRectRoundR(g, hot ? Mix(glassCard, C_ACCENT, 24) : glassCard, cx, cy, cw, ch, Sc(12), light ? 226 : 212);
            StrokeRectRoundR(g, hot ? C_ACCENT : glassRim, cx, cy, cw, ch, Sc(12), 1.f, hot ? 210 : (light ? 215 : 85));

            switch (cl.id) {
            case 0: { // AI Usage Card (Claude / Codex / Gemini / Antigravity / OpenCode)
                DrawVectorGlyph(g, 0x26A1, RGB(0xA8, 0x55, 0xF7), Gdiplus::RectF((Gdiplus::REAL)(cx + Sc(6)), (Gdiplus::REAL)(cy + Sc(4)), (Gdiplus::REAL)Sc(16), (Gdiplus::REAL)Sc(16)), 9.f);
                std::wstring hdr = L"AI " + std::to_wstring(g_muelleAiActiveCount) + L"/5";
                DrawTextC(g, hdr, glassInk, Gdiplus::RectF((Gdiplus::REAL)(cx + Sc(23)), (Gdiplus::REAL)(cy + Sc(2)), (Gdiplus::REAL)(cw - Sc(28)), (Gdiplus::REAL)Sc(16)), 8.2f, true);
                int avg5h = 0; for (int k = 0; k < 5; ++k) avg5h += g_muelleAi[k].pct5h; avg5h /= 5;
                int bw = cw - Sc(16);
                FillRectRoundR(g, light ? RGB(0xDC,0xE2,0xEC) : RGB(0x30,0x37,0x48), cx + Sc(8), cy + Sc(22), bw, Sc(4), 2, 220);
                FillRectRoundR(g, RGB(0x8B,0x5C,0xF6), cx + Sc(8), cy + Sc(22), imax(4, bw * avg5h / 100), Sc(4), 2, 255);
                DrawTextC(g, L"5h " + std::to_wstring(avg5h) + L"%  \u00B7  Live", glassMut, Gdiplus::RectF((Gdiplus::REAL)(cx + Sc(8)), (Gdiplus::REAL)(cy + Sc(26)), (Gdiplus::REAL)bw, (Gdiplus::REAL)Sc(11)), 6.8f);
                break;
            }
            case 1: { // System Monitor Card (CPU / RAM / NET)
                DrawTextC(g, L"CPU " + std::to_wstring(g_cpuPct) + L"%  RAM " + std::to_wstring(g_memPct) + L"%",
                          glassInk, Gdiplus::RectF((Gdiplus::REAL)(cx + Sc(8)), (Gdiplus::REAL)(cy + Sc(4)), (Gdiplus::REAL)(cw - Sc(16)), (Gdiplus::REAL)Sc(14)), 7.6f, true);
                int bw = cw - Sc(16);
                FillRectRoundR(g, light ? RGB(0xDC,0xE2,0xEC) : RGB(0x30,0x37,0x48), cx + Sc(8), cy + Sc(21), bw, Sc(4), 2, 220);
                FillRectRoundR(g, g_cpuPct > 80 ? RGB(0xEF,0x44,0x44) : RGB(0x10,0xB9,0x81), cx + Sc(8), cy + Sc(21), imax(3, bw * imin(100, imax(0, g_cpuPct)) / 100), Sc(4), 2, 255);
                FillRectRoundR(g, light ? RGB(0xDC,0xE2,0xEC) : RGB(0x30,0x37,0x48), cx + Sc(8), cy + Sc(28), bw, Sc(4), 2, 220);
                FillRectRoundR(g, RGB(0x3B,0x82,0xF6), cx + Sc(8), cy + Sc(28), imax(3, bw * imin(100, imax(0, g_memPct)) / 100), Sc(4), 2, 255);
                break;
            }
            case 2: { // System Status Card (EN / Wi-Fi / Vol / Bat)
                DrawTextC(g, MuelleKeyboardLang(), C_ACCENT, Gdiplus::RectF((Gdiplus::REAL)(cx + Sc(6)), (Gdiplus::REAL)cy, (Gdiplus::REAL)Sc(24), (Gdiplus::REAL)ch), 8.2f, true, Gdiplus::StringAlignmentCenter);
                DrawVectorGlyph(g, g_netKind == 1 ? 0xE701 : (g_netKind == 2 ? 0xE839 : 0xE774), glassInk, Gdiplus::RectF((Gdiplus::REAL)(cx + Sc(30)), (Gdiplus::REAL)(cy + Sc(9)), (Gdiplus::REAL)Sc(18), (Gdiplus::REAL)Sc(20)), 9.5f);
                DrawVectorGlyph(g, (g_volMute || g_volPct == 0) ? 0xE74F : 0xE767, glassInk, Gdiplus::RectF((Gdiplus::REAL)(cx + Sc(52)), (Gdiplus::REAL)(cy + Sc(9)), (Gdiplus::REAL)Sc(18), (Gdiplus::REAL)Sc(20)), 9.5f);
                int bIdx = g_batPct < 0 ? 10 : imin(10, g_batPct / 10);
                unsigned int bCp = g_hasBattery ? (g_batChg ? (bIdx == 10 ? 0xE83E : 0xE85Au + bIdx) : (bIdx == 10 ? 0xE83F : 0xE850u + bIdx)) : 0xE83E;
                DrawVectorGlyph(g, bCp, glassInk, Gdiplus::RectF((Gdiplus::REAL)(cx + Sc(74)), (Gdiplus::REAL)(cy + Sc(9)), (Gdiplus::REAL)Sc(20), (Gdiplus::REAL)Sc(20)), 9.5f);
                if (g_hasBattery && g_batPct >= 0)
                    DrawTextC(g, std::to_wstring(g_batPct) + L"%", glassMut, Gdiplus::RectF((Gdiplus::REAL)(cx + Sc(93)), (Gdiplus::REAL)cy, (Gdiplus::REAL)Sc(24), (Gdiplus::REAL)ch), 7.f);
                break;
            }
            case 3: { // File Shelf Card
                DrawVectorGlyph(g, 0xE8B7, RGB(0xF5, 0x9E, 0x0B), Gdiplus::RectF((Gdiplus::REAL)(cx + Sc(7)), (Gdiplus::REAL)(cy + Sc(8)), (Gdiplus::REAL)Sc(20), (Gdiplus::REAL)Sc(22)), 10.f);
                DrawTextC(g, L"Shelf", glassInk, Gdiplus::RectF((Gdiplus::REAL)(cx + Sc(29)), (Gdiplus::REAL)(cy + Sc(4)), (Gdiplus::REAL)(cw - Sc(34)), (Gdiplus::REAL)Sc(15)), 8.f, true);
                DrawTextC(g, std::to_wstring(g_muelleShelfFiles.size()) + L" files", glassMut, Gdiplus::RectF((Gdiplus::REAL)(cx + Sc(29)), (Gdiplus::REAL)(cy + Sc(19)), (Gdiplus::REAL)(cw - Sc(34)), (Gdiplus::REAL)Sc(14)), 7.2f);
                break;
            }
            case 4: { // Clock Card
                SYSTEMTIME st; GetLocalTime(&st);
                wchar_t tm[32] = {}, dt[32] = {};
                GetTimeFormatEx(LOCALE_NAME_USER_DEFAULT, TIME_NOSECONDS, &st, nullptr, tm, 32);
                GetDateFormatEx(LOCALE_NAME_USER_DEFAULT, DATE_SHORTDATE, &st, nullptr, dt, 32, nullptr);
                DrawTextC(g, tm, glassInk, Gdiplus::RectF((Gdiplus::REAL)(cx + Sc(6)), (Gdiplus::REAL)(cy + Sc(3)), (Gdiplus::REAL)(cw - Sc(12)), (Gdiplus::REAL)Sc(18)), 9.5f, true, Gdiplus::StringAlignmentCenter);
                DrawTextC(g, dt, glassMut, Gdiplus::RectF((Gdiplus::REAL)(cx + Sc(6)), (Gdiplus::REAL)(cy + Sc(21)), (Gdiplus::REAL)(cw - Sc(12)), (Gdiplus::REAL)Sc(14)), 7.2f, false, Gdiplus::StringAlignmentCenter);
                break;
            }
            case 5: { // Weather Card
                unsigned int wCp = 0xE706;
                if (!g_wx.desc.empty()) {
                    std::wstring d = Lower(g_wx.desc);
                    if (d.find(L"rain") != std::wstring::npos) wCp = 0xE9C4;
                    else if (d.find(L"snow") != std::wstring::npos) wCp = 0xE9C8;
                    else if (d.find(L"cloud") != std::wstring::npos) wCp = 0xE9C2;
                    else if (d.find(L"storm") != std::wstring::npos) wCp = 0xE9C6;
                }
                DrawVectorGlyph(g, wCp, RGB(0xFB, 0xBF, 0x24), Gdiplus::RectF((Gdiplus::REAL)(cx + Sc(6)), (Gdiplus::REAL)(cy + Sc(7)), (Gdiplus::REAL)Sc(22), (Gdiplus::REAL)Sc(24)), 11.f);
                std::wstring wt = (g_wx.temp != INT_MIN) ? (std::to_wstring(g_wx.temp) + L"\u00B0C") : L"--\u00B0";
                DrawTextC(g, wt, glassInk, Gdiplus::RectF((Gdiplus::REAL)(cx + Sc(30)), (Gdiplus::REAL)(cy + Sc(4)), (Gdiplus::REAL)(cw - Sc(34)), (Gdiplus::REAL)Sc(16)), 9.f, true);
                DrawTextC(g, g_wx.city.empty() ? L"Weather" : g_wx.city, glassMut, Gdiplus::RectF((Gdiplus::REAL)(cx + Sc(30)), (Gdiplus::REAL)(cy + Sc(20)), (Gdiplus::REAL)(cw - Sc(34)), (Gdiplus::REAL)Sc(14)), 7.f);
                break;
            }
            case 6: { // Media Now Playing Card + live 4-bar equalizer
                DrawVectorGlyph(g, g_mediaPlaying ? 0xE769 : 0xE768, C_ACCENT, Gdiplus::RectF((Gdiplus::REAL)(cx + Sc(6)), (Gdiplus::REAL)(cy + Sc(8)), (Gdiplus::REAL)Sc(20), (Gdiplus::REAL)Sc(22)), 9.5f);
                std::wstring mt = !g_mediaTitle.empty() ? g_mediaTitle : L"No media";
                std::wstring ma = !g_mediaArtist.empty() ? g_mediaArtist : (g_mediaPlaying ? L"Playing" : L"Click to play");
                DrawTextC(g, mt, glassInk, Gdiplus::RectF((Gdiplus::REAL)(cx + Sc(28)), (Gdiplus::REAL)(cy + Sc(4)), (Gdiplus::REAL)(cw - Sc(54)), (Gdiplus::REAL)Sc(15)), 7.8f, true);
                DrawTextC(g, ma, glassMut, Gdiplus::RectF((Gdiplus::REAL)(cx + Sc(28)), (Gdiplus::REAL)(cy + Sc(19)), (Gdiplus::REAL)(cw - Sc(54)), (Gdiplus::REAL)Sc(14)), 7.f);
                for (int b = 0; b < 4; ++b) {
                    int bh = g_mediaPlaying ? Sc(5 + ((frame + b * 3) % 11)) : Sc(4);
                    FillRectRoundR(g, C_ACCENT, cx + cw - Sc(22) + b * Sc(4), cy + ch - Sc(8) - bh, Sc(3), bh, 1, 230);
                }
                break;
            }
            case 7: { // Your Phrases Card
                DrawVectorGlyph(g, 0x2605, RGB(0xFB, 0xBF, 0x24), Gdiplus::RectF((Gdiplus::REAL)(cx + Sc(6)), (Gdiplus::REAL)(cy + Sc(10)), (Gdiplus::REAL)Sc(16), (Gdiplus::REAL)Sc(18)), 8.5f);
                DrawTextC(g, MuelleCurrentPhrase(), glassInk, Gdiplus::RectF((Gdiplus::REAL)(cx + Sc(24)), (Gdiplus::REAL)(cy + Sc(3)), (Gdiplus::REAL)(cw - Sc(30)), (Gdiplus::REAL)(ch - Sc(6))), 7.6f, false);
                break;
            }
            }
        }

        // 4. Paint Dock Icons + Active Running Dots + Hover Tooltip Bubble
        for (size_t i = 0; i < g_muelleSlots.size(); ++i) {
            const auto& sl = g_muelleSlots[i];
            if (sl.kind == 2) { // Glass divider
                if (horiz) FillRectC(g, glassRim, (sl.rc.left + sl.rc.right) / 2, sl.rc.top, 1, sl.rc.bottom - sl.rc.top, light ? 150 : 75);
                else       FillRectC(g, glassRim, sl.rc.left, (sl.rc.top + sl.rc.bottom) / 2, sl.rc.right - sl.rc.left, 1, light ? 150 : 75);
                continue;
            }
            int ix = sl.rc.left, iy = sl.rc.top, iw = sl.rc.right - sl.rc.left, ih = sl.rc.bottom - sl.rc.top;
            bool hot = (g_muelleHotItem == (int)i);
            if (hot) FillRectRoundR(g, light ? RGB(0xFF,0xFF,0xFF) : RGB(0xFF,0xFF,0xFF), ix - 3, iy - 3, iw + 6, ih + 6, Sc(12), light ? 120 : 42);

            if (sl.kind == 0) { // Muelle Start / Launchpad glassy orb
                Gdiplus::LinearGradientBrush sb(Gdiplus::Point(ix, iy), Gdiplus::Point(ix, iy + ih), ToColor(RGB(0x4C,0xA8,0xFF)), ToColor(RGB(0x1D,0x5F,0xD6)));
                Gdiplus::GraphicsPath sp; RoundRectPath(sp, (Gdiplus::REAL)(ix + 2), (Gdiplus::REAL)(iy + 2), (Gdiplus::REAL)(iw - 4), (Gdiplus::REAL)(ih - 4), (Gdiplus::REAL)Sc(11));
                g.FillPath(&sb, &sp);
                DrawVectorGlyph(g, 0x229E, RGB(255, 255, 255), Gdiplus::RectF((Gdiplus::REAL)ix, (Gdiplus::REAL)iy, (Gdiplus::REAL)iw, (Gdiplus::REAL)ih), 14.f * sl.scale);
            } else if (sl.kind == 3) { // Downloads Stack
                FillRectRoundR(g, RGB(0x10, 0x98, 0xF7), ix + 3, iy + 3, iw - 6, ih - 6, Sc(11), 230);
                DrawVectorGlyph(g, 0x2B07, RGB(255, 255, 255), Gdiplus::RectF((Gdiplus::REAL)ix, (Gdiplus::REAL)iy, (Gdiplus::REAL)iw, (Gdiplus::REAL)ih), 13.f * sl.scale);
            } else if (sl.kind == 4) { // Recycle Bin
                FillRectRoundR(g, light ? RGB(0xD8,0xE0,0xEC) : RGB(0x36,0x40,0x52), ix + 3, iy + 3, iw - 6, ih - 6, Sc(11), 235);
                DrawVectorGlyph(g, 0x21BB, light ? RGB(0x28,0x34,0x46) : RGB(0xE6,0xF0,0xFF), Gdiplus::RectF((Gdiplus::REAL)ix, (Gdiplus::REAL)iy, (Gdiplus::REAL)iw, (Gdiplus::REAL)ih), 13.f * sl.scale);
            } else {
                if (sl.icon) DrawIconG(g, sl.icon, ix + 3, iy + 3, iw - 6);
                else {
                    FillRectRoundR(g, C_ACCENT, ix + 3, iy + 3, iw - 6, ih - 6, Sc(11), 215);
                    DrawVectorGlyph(g, 0xE7C5, RGB(255, 255, 255), Gdiplus::RectF((Gdiplus::REAL)ix, (Gdiplus::REAL)iy, (Gdiplus::REAL)iw, (Gdiplus::REAL)ih), 12.f * sl.scale);
                }
            }
            // Active / running indicator dot
            if (sl.running) {
                int dotR = sl.active ? Sc(3) : Sc(2);
                Gdiplus::SolidBrush db(ToColor(sl.active ? C_ACCENT : glassInk, sl.active ? 255 : 190));
                if (horiz) g.FillEllipse(&db, (Gdiplus::REAL)(ix + iw / 2 - dotR), (Gdiplus::REAL)(g_muellePillRc.bottom - Sc(6) - dotR), (Gdiplus::REAL)(dotR * 2), (Gdiplus::REAL)(dotR * 2));
                else       g.FillEllipse(&db, (Gdiplus::REAL)(g_muellePillRc.right - Sc(6) - dotR), (Gdiplus::REAL)(iy + ih / 2 - dotR), (Gdiplus::REAL)(dotR * 2), (Gdiplus::REAL)(dotR * 2));
            }
        }

        // 5. Interactive Pixel-Art Dock Mascot Companion!
        if (g_muelleMascotOn) {
            float mpx = (float)Sc(3);
            MuelleDrawMascotSprite(g, g_muelleMascotId, (float)(g_muelleMascotRc.left + Sc(4)), (float)(g_muelleMascotRc.top + Sc(4)), mpx, frame, g_muelleMascotMood);
        }

        g.Flush(Gdiplus::FlushIntentionSync);
    }

    if (!IsWindowVisible(g_muelleWnd)) ShowWindow(g_muelleWnd, SW_SHOWNOACTIVATE);
    HDC sdc = GetDC(nullptr);
    POINT pos = { wx, wy }, src = { 0, 0 };
    SIZE sz = { W, H };
    BLENDFUNCTION bf = {}; bf.BlendOp = AC_SRC_OVER; bf.SourceConstantAlpha = 255; bf.AlphaFormat = AC_SRC_ALPHA;
    UpdateLayeredWindow(g_muelleWnd, sdc, &pos, &sz, g_muelleDibDC, &src, 0, &bf, ULW_ALPHA);
    ReleaseDC(nullptr, sdc);
}

// ---- AI Usage Detail Popover Window (Claude Code / Codex / Gemini CLI / Antigravity / OpenCode) ----
static LRESULT CALLBACK MuelleAiPopProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT r; GetClientRect(h, &r);
        int W = r.right, H = r.bottom;
        bool light = MuelleIsLight();
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bm = CreateCompatibleBitmap(dc, W, H);
        HGDIOBJ ob = SelectObject(mem, bm);
        {
            Gdiplus::Graphics g(mem);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
            COLORREF bg  = light ? RGB(0xF8,0xFA,0xFC) : RGB(0x16,0x1A,0x24);
            COLORREF txt = light ? RGB(0x14,0x18,0x22) : RGB(0xF2,0xF5,0xFA);
            COLORREF mut = light ? RGB(0x5A,0x64,0x76) : RGB(0x98,0xA4,0xBA);
            COLORREF brd = light ? RGB(0xD4,0xDC,0xE8) : RGB(0x30,0x38,0x4C);
            FillRectC(g, bg, 0, 0, W, H);
            DrawVectorGlyph(g, 0x26A1, RGB(0xA8,0x55,0xF7), Gdiplus::RectF(14.f, 12.f, 20.f, 20.f), 11.f);
            DrawTextC(g, L"Muelle AI Usage", txt, Gdiplus::RectF(38.f, 10.f, (Gdiplus::REAL)(W - 80), 22.f), 11.f, true);
            DrawTextC(g, L"5h / 7d local session monitor", mut, Gdiplus::RectF(16.f, 32.f, (Gdiplus::REAL)(W - 32), 16.f), 8.f);
            FillRectC(g, brd, 14, 52, W - 28, 1);

            for (int i = 0; i < 5; ++i) {
                int y = 62 + i * 44;
                const auto& p = g_muelleAi[i];
                FillRectRoundR(g, light ? RGB(0xEE,0xF2,0xF8) : RGB(0x1F,0x25,0x34), 14, y, W - 28, 38, 8, 255);
                FillRectRoundR(g, p.accent, 22, y + 10, 8, 18, 4, 255);
                DrawTextC(g, p.name, txt, Gdiplus::RectF(38.f, (Gdiplus::REAL)(y + 3), 130.f, 17.f), 9.2f, true);
                DrawTextC(g, p.status, p.running ? RGB(0x10,0xB9,0x81) : mut, Gdiplus::RectF((Gdiplus::REAL)(W - 92), (Gdiplus::REAL)(y + 3), 70.f, 17.f), 8.f, p.running, Gdiplus::StringAlignmentFar);
                int bw = W - 64;
                FillRectRoundR(g, brd, 38, y + 23, bw / 2 - 6, 5, 2, 220);
                FillRectRoundR(g, p.accent, 38, y + 23, imax(4, (bw / 2 - 6) * p.pct5h / 100), 5, 2, 255);
                FillRectRoundR(g, brd, 38 + bw / 2 + 4, y + 23, bw / 2 - 6, 5, 2, 220);
                FillRectRoundR(g, Mix(p.accent, RGB(255,255,255), 35), 38 + bw / 2 + 4, y + 23, imax(4, (bw / 2 - 6) * p.pct7d / 100), 5, 2, 235);
            }
            StrokeRectRoundR(g, brd, 0, 0, W, H, 10, 1.f, 255);
        }
        BitBlt(dc, 0, 0, W, H, mem, 0, 0, SRCCOPY);
        SelectObject(mem, ob); DeleteObject(bm); DeleteDC(mem);
        EndPaint(h, &ps); return 0;
    }
    case WM_ACTIVATE:
        if (LOWORD(w) == WA_INACTIVE) ShowWindow(h, SW_HIDE);
        return 0;
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) ShowWindow(h, SW_HIDE);
        return 0;
    case WM_LBUTTONUP:
        MuelleScanAiProviders(true);
        InvalidateRect(h, nullptr, FALSE);
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void MuelleShowAiPopover() {
    MuelleScanAiProviders(true);
    if (!g_muelleAiPop) {
        WNDCLASSW wc = {}; wc.lpfnWndProc = MuelleAiPopProc; wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = CLS_MUELLE_AI_POP; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        RegisterClassW(&wc);
        g_muelleAiPop = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, CLS_MUELLE_AI_POP, L"Muelle AI Usage",
                                        WS_POPUP, 0, 0, 320, 294, nullptr, nullptr, wc.hInstance, nullptr);
    }
    int W = 320, H = 294;
    int x = (g_scrW - W) / 2;
    int y = g_scrH - H - Sc(145);
    if (y < 40) y = 40;
    DWORD cp = 2; DwmSetWindowAttribute(g_muelleAiPop, 33, &cp, sizeof(cp));
    SetWindowPos(g_muelleAiPop, HWND_TOPMOST, x, y, W, H, SWP_SHOWWINDOW);
    SetForegroundWindow(g_muelleAiPop);
    InvalidateRect(g_muelleAiPop, nullptr, FALSE);
}

// ---- 50 Collectible Travel Postcards Viewer ("You've got mail!") ----
static LRESULT CALLBACK MuellePostcardProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_PAINT: {
        PAINTSTRUCT ps; HDC dc = BeginPaint(h, &ps);
        RECT r; GetClientRect(h, &r);
        int W = r.right, H = r.bottom;
        HDC mem = CreateCompatibleDC(dc);
        HBITMAP bm = CreateCompatibleBitmap(dc, W, H);
        HGDIOBJ ob = SelectObject(mem, bm);
        {
            Gdiplus::Graphics g(mem);
            g.SetSmoothingMode(Gdiplus::SmoothingModeAntiAlias);
            g.SetTextRenderingHint(Gdiplus::TextRenderingHintClearTypeGridFit);
            const auto& pc = g_muellePostcards[g_muellePostCur % 50];
            bool unlocked = (g_muellePostBits & (1ULL << (g_muellePostCur % 50))) != 0;

            // Warm vintage postcard cream card stock
            FillRectC(g, RGB(0xFA, 0xF5, 0xEA), 0, 0, W, H);
            // Red/Blue airmail border stripes across top & bottom
            for (int x = 0; x < W; x += 24) {
                FillRectC(g, ((x / 24) & 1) ? RGB(0x2A,0x64,0xB8) : RGB(0xD6,0x44,0x3E), x, 0, 14, 5);
                FillRectC(g, ((x / 24) & 1) ? RGB(0xD6,0x44,0x3E) : RGB(0x2A,0x64,0xB8), x, H - 5, 14, 5);
            }

            // Left half: Procedural Scenic Travel Illustration!
            int artX = 18, artY = 22, artW = 248, artH = H - 78;
            Gdiplus::LinearGradientBrush sky(Gdiplus::Point(artX, artY), Gdiplus::Point(artX, artY + artH), ToColor(pc.skyTop), ToColor(pc.skyBot));
            g.FillRectangle(&sky, artX, artY, artW, artH);
            // Glowing sun / moon orb
            {
                Gdiplus::SolidBrush sun(ToColor(pc.accent, 235));
                int sx = artX + 52 + (g_muellePostCur * 19) % 130;
                int sy = artY + 34 + (g_muellePostCur * 11) % 45;
                g.FillEllipse(&sun, sx, sy, 36, 36);
            }
            // Layered stylized mountains / coastline hills
            {
                Gdiplus::PointF m1[5] = {
                    { (Gdiplus::REAL)artX, (Gdiplus::REAL)(artY + artH) },
                    { (Gdiplus::REAL)artX, (Gdiplus::REAL)(artY + artH - 65) },
                    { (Gdiplus::REAL)(artX + 78), (Gdiplus::REAL)(artY + artH - 125) },
                    { (Gdiplus::REAL)(artX + 166), (Gdiplus::REAL)(artY + artH - 80) },
                    { (Gdiplus::REAL)(artX + artW), (Gdiplus::REAL)(artY + artH) }
                };
                Gdiplus::SolidBrush mb1(ToColor(Mix(pc.land, pc.skyTop, 45)));
                g.FillPolygon(&mb1, m1, 5);
                Gdiplus::PointF m2[4] = {
                    { (Gdiplus::REAL)artX, (Gdiplus::REAL)(artY + artH) },
                    { (Gdiplus::REAL)(artX + 95), (Gdiplus::REAL)(artY + artH - 72) },
                    { (Gdiplus::REAL)(artX + artW), (Gdiplus::REAL)(artY + artH - 96) },
                    { (Gdiplus::REAL)(artX + artW), (Gdiplus::REAL)(artY + artH) }
                };
                Gdiplus::SolidBrush mb2(ToColor(pc.land));
                g.FillPolygon(&mb2, m2, 4);
            }
            // Vintage "GREETINGS FROM" banner on illustration
            FillRectC(g, RGB(0, 0, 0), artX, artY + artH - 44, artW, 44, 115);
            DrawTextC(g, std::wstring(pc.city) + L", " + pc.country, RGB(255, 255, 255), Gdiplus::RectF((Gdiplus::REAL)(artX + 10), (Gdiplus::REAL)(artY + artH - 40), (Gdiplus::REAL)(artW - 20), 22.f), 11.5f, true);
            DrawTextC(g, L"Postcard #" + std::to_wstring(g_muellePostCur + 1) + L" of 50", RGB(225, 232, 245), Gdiplus::RectF((Gdiplus::REAL)(artX + 10), (Gdiplus::REAL)(artY + artH - 19), (Gdiplus::REAL)(artW - 20), 16.f), 8.f);

            // Right half: Postage Stamp, Handwritten Message & P.S.
            int rx = 282, rw = W - rx - 18;
            // Postage stamp top-right
            FillRectC(g, pc.skyTop, W - 76, 22, 56, 46);
            StrokeRectRoundR(g, RGB(0xFA,0xF5,0xEA), W - 74, 24, 52, 42, 2, 1.5f, 220);
            DrawTextC(g, pc.stamp, RGB(255,255,255), Gdiplus::RectF((Gdiplus::REAL)(W - 76), 24.f, 56.f, 42.f), 8.5f, true, Gdiplus::StringAlignmentCenter);

            DrawTextC(g, L"You've got mail!", RGB(0x8A,0x3E,0x2C), Gdiplus::RectF((Gdiplus::REAL)rx, 24.f, 150.f, 22.f), 11.f, true);
            DrawTextC(g, std::wstring(g_muelleMascotNames[g_muelleMascotId]) + L" sent this from " + pc.city + L":", RGB(0x5A,0x52,0x48), Gdiplus::RectF((Gdiplus::REAL)rx, 48.f, (Gdiplus::REAL)(rw - 60), 18.f), 8.5f);
            FillRectC(g, RGB(0xD8,0xCE,0xBC), rx, 76, rw, 1);
            DrawTextC(g, unlocked ? pc.msg : L"Keep hanging out with your dock companion to unlock this postcard!", RGB(0x24,0x20,0x1C), Gdiplus::RectF((Gdiplus::REAL)rx, 88.f, (Gdiplus::REAL)rw, 78.f), 10.f, false, Gdiplus::StringAlignmentNear, true);
            DrawTextC(g, std::wstring(L"P.S. ") + (unlocked ? pc.ps : L"Click Collect New below!"), RGB(0x6C,0x58,0x46), Gdiplus::RectF((Gdiplus::REAL)rx, 174.f, (Gdiplus::REAL)rw, 38.f), 8.8f, false, Gdiplus::StringAlignmentNear, true);

            // Bottom navigation & collection bar
            int by = H - 44;
            DrawTextC(g, std::to_wstring(MuellePostcardsCount()) + L" / 50 collected", RGB(0x52,0x4A,0x40), Gdiplus::RectF(18.f, (Gdiplus::REAL)by, 140.f, 28.f), 9.f, true);
            FillRectRoundR(g, RGB(0xE8,0xDF,0xCE), 174, by, 72, 28, 6, 255);
            DrawTextC(g, L"\uE76B  Prev", RGB(0x24,0x20,0x1C), Gdiplus::RectF(174.f, (Gdiplus::REAL)by, 72.f, 28.f), 8.5f, true, Gdiplus::StringAlignmentCenter);
            FillRectRoundR(g, RGB(0xE8,0xDF,0xCE), 254, by, 72, 28, 6, 255);
            DrawTextC(g, L"Next  \uE76C", RGB(0x24,0x20,0x1C), Gdiplus::RectF(254.f, (Gdiplus::REAL)by, 72.f, 28.f), 8.5f, true, Gdiplus::StringAlignmentCenter);
            FillRectRoundR(g, RGB(0x2A,0x64,0xB8), 336, by, 134, 28, 6, 255);
            DrawTextC(g, L"Collect New", RGB(255,255,255), Gdiplus::RectF(336.f, (Gdiplus::REAL)by, 134.f, 28.f), 8.8f, true, Gdiplus::StringAlignmentCenter);
            FillRectRoundR(g, RGB(0xD8,0xCE,0xBC), W - 78, by, 60, 28, 6, 255);
            DrawTextC(g, L"Close", RGB(0x24,0x20,0x1C), Gdiplus::RectF((Gdiplus::REAL)(W - 78), (Gdiplus::REAL)by, 60.f, 28.f), 8.5f, true, Gdiplus::StringAlignmentCenter);

            Gdiplus::Pen frame(ToColor(RGB(0xB8,0xAA,0x92)), 1.f);
            g.DrawRectangle(&frame, 0, 0, W - 1, H - 1);
        }
        BitBlt(dc, 0, 0, W, H, mem, 0, 0, SRCCOPY);
        SelectObject(mem, ob); DeleteObject(bm); DeleteDC(mem);
        EndPaint(h, &ps); return 0;
    }
    case WM_LBUTTONUP: {
        int x = (short)LOWORD(l), y = (short)HIWORD(l);
        RECT r; GetClientRect(h, &r);
        int by = r.bottom - 44;
        if (y >= by && y <= by + 28) {
            if (x >= 174 && x <= 246) { g_muellePostCur = (g_muellePostCur + 49) % 50; InvalidateRect(h, nullptr, FALSE); }
            else if (x >= 254 && x <= 326) { g_muellePostCur = (g_muellePostCur + 1) % 50; InvalidateRect(h, nullptr, FALSE); }
            else if (x >= 336 && x <= 470) { MuelleUnlockNextPostcard(); InvalidateRect(h, nullptr, FALSE); MuelleRender(); }
            else if (x >= r.right - 78) { ShowWindow(h, SW_HIDE); }
        }
        return 0;
    }
    case WM_KEYDOWN:
        if (w == VK_ESCAPE) ShowWindow(h, SW_HIDE);
        else if (w == VK_LEFT) { g_muellePostCur = (g_muellePostCur + 49) % 50; InvalidateRect(h, nullptr, FALSE); }
        else if (w == VK_RIGHT) { g_muellePostCur = (g_muellePostCur + 1) % 50; InvalidateRect(h, nullptr, FALSE); }
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void MuelleShowPostcardWindow(bool unlockIfMail) {
    if (unlockIfMail && g_muelleHasMail) MuelleUnlockNextPostcard();
    if (!g_muellePostWnd) {
        WNDCLASSW wc = {}; wc.lpfnWndProc = MuellePostcardProc; wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = CLS_MUELLE_POSTCARD; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        RegisterClassW(&wc);
        g_muellePostWnd = CreateWindowExW(WS_EX_TOPMOST | WS_EX_TOOLWINDOW, CLS_MUELLE_POSTCARD, L"Muelle Travel Postcards",
                                          WS_POPUP, 0, 0, 560, 310, nullptr, nullptr, wc.hInstance, nullptr);
    }
    int W = 560, H = 310;
    DWORD cp = 2; DwmSetWindowAttribute(g_muellePostWnd, 33, &cp, sizeof(cp));
    SetWindowPos(g_muellePostWnd, HWND_TOPMOST, (g_scrW - W) / 2, (g_scrH - H) / 2, W, H, SWP_SHOWWINDOW);
    SetForegroundWindow(g_muellePostWnd);
    InvalidateRect(g_muellePostWnd, nullptr, FALSE);
}

// ---- Dock Context Menu & Interaction ----
static void MuelleShowContextMenu(HWND h, POINT pt) {
    HMENU hm = CreatePopupMenu();
    HMENU mCards = CreatePopupMenu();
    static const wchar_t* kCardNames[8] = { L"AI Usage", L"System Monitor", L"System Status", L"File Shelf", L"Clock", L"Weather", L"Media", L"Your Phrases" };
    for (int i = 0; i < 8; ++i)
        AppendMenuW(mCards, MF_STRING | ((g_muelleCardsMask & (1u << i)) ? MF_CHECKED : 0), 300 + i, kCardNames[i]);
    HMENU mMas = CreatePopupMenu();
    AppendMenuW(mMas, MF_STRING | (g_muelleMascotOn ? MF_CHECKED : 0), 400, L"Show Companion Mascot");
    AppendMenuW(mMas, MF_SEPARATOR, 0, nullptr);
    for (int i = 0; i < 6; ++i)
        AppendMenuW(mMas, MF_STRING | (g_muelleMascotId == i ? MF_CHECKED : 0), 410 + i, g_muelleMascotNames[i]);

    AppendMenuW(hm, MF_POPUP, (UINT_PTR)mCards, L"Live Dock Cards");
    AppendMenuW(hm, MF_POPUP, (UINT_PTR)mMas,   L"Dock Mascot Companion");
    AppendMenuW(hm, MF_STRING, 101, L"AI Usage Monitor...");
    AppendMenuW(hm, MF_STRING, 102, L"Travel Postcards (50)...");
    AppendMenuW(hm, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hm, MF_STRING | (g_muelleTheme == 0 ? MF_CHECKED : 0), 200, L"Glass Theme: Auto");
    AppendMenuW(hm, MF_STRING | (g_muelleTheme == 1 ? MF_CHECKED : 0), 201, L"Glass Theme: Dark");
    AppendMenuW(hm, MF_STRING | (g_muelleTheme == 2 ? MF_CHECKED : 0), 202, L"Glass Theme: Light");
    AppendMenuW(hm, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hm, MF_STRING | (g_muelleEdge == 0 ? MF_CHECKED : 0), 210, L"Position: Bottom");
    AppendMenuW(hm, MF_STRING | (g_muelleEdge == 1 ? MF_CHECKED : 0), 211, L"Position: Left");
    AppendMenuW(hm, MF_STRING | (g_muelleEdge == 2 ? MF_CHECKED : 0), 212, L"Position: Right");
    AppendMenuW(hm, MF_SEPARATOR, 0, nullptr);
    AppendMenuW(hm, MF_STRING | (g_muelleHideBar ? MF_CHECKED : 0), 220, L"Hide Classic Taskbar");
    AppendMenuW(hm, MF_STRING, 221, L"Turn Off Muelle Dock");

    SetForegroundWindow(h);
    int cmd = TrackPopupMenu(hm, TPM_RETURNCMD | TPM_RIGHTBUTTON, pt.x, pt.y, 0, h, nullptr);
    DestroyMenu(hm);
    if (cmd == 101) MuelleShowAiPopover();
    else if (cmd == 102) MuelleShowPostcardWindow(false);
    else if (cmd >= 200 && cmd <= 202) { g_muelleTheme = cmd - 200; RegSetDword(L"MuelleTheme", (DWORD)g_muelleTheme); MuelleRender(); }
    else if (cmd >= 210 && cmd <= 212) { g_muelleEdge = cmd - 210; RegSetDword(L"MuelleEdge", (DWORD)g_muelleEdge); MuelleRender(); }
    else if (cmd == 220) { g_muelleHideBar = !g_muelleHideBar; RegSetDword(L"MuelleHideBar", g_muelleHideBar ? 1 : 0); MuelleApplyTaskbarHide(g_muelleOn && g_muelleHideBar); MuelleRender(); }
    else if (cmd == 221) { g_muelleOn = false; RegSetDword(L"MuelleDockOn", 0); MuelleApplyTaskbarHide(false); if (g_muelleWnd) ShowWindow(g_muelleWnd, SW_HIDE); }
    else if (cmd >= 300 && cmd < 308) { g_muelleCardsMask ^= (1u << (cmd - 300)); RegSetDword(L"MuelleCardsMask", g_muelleCardsMask); MuelleRender(); }
    else if (cmd == 400) { g_muelleMascotOn = !g_muelleMascotOn; RegSetDword(L"MuelleMascotOn", g_muelleMascotOn ? 1 : 0); MuelleRender(); }
    else if (cmd >= 410 && cmd < 416) { g_muelleMascotId = cmd - 410; RegSetDword(L"MuelleMascotId", (DWORD)g_muelleMascotId); g_muelleHopUntil = GetTickCount64() + 1400; MuelleRender(); }
}

static int MuelleHitTest(int x, int y) {
    POINT p = { x, y };
    if (g_muelleMascotOn && PtInRect(&g_muelleMascotRc, p)) return -20;
    for (const auto& cl : g_muelleCards) {
        if (PtInRect(&cl.rc, p)) return -10 - cl.id;
    }
    for (size_t i = 0; i < g_muelleSlots.size(); ++i) {
        if (g_muelleSlots[i].kind != 2 && PtInRect(&g_muelleSlots[i].rc, p)) return (int)i;
    }
    return -1;
}

static LRESULT CALLBACK MuelleDockProc(HWND h, UINT m, WPARAM w, LPARAM l) {
    switch (m) {
    case WM_MOUSEMOVE: {
        int x = (short)LOWORD(l), y = (short)HIWORD(l);
        g_muelleMouseX = (float)x; g_muelleMouseY = (float)y;
        if (!g_muelleHovering) {
            g_muelleHovering = true;
            TRACKMOUSEEVENT tme = { sizeof(tme), TME_LEAVE, h, 0 };
            TrackMouseEvent(&tme);
        }
        int nh = MuelleHitTest(x, y);
        if (nh == -20 && g_muelleHotItem != -20) g_muelleHopUntil = GetTickCount64() + 1200;
        g_muelleHotItem = nh;
        MuelleRender();
        return 0;
    }
    case WM_MOUSELEAVE:
        g_muelleHovering = false; g_muelleHotItem = -1;
        g_muelleMouseX = -9999.f; g_muelleMouseY = -9999.f;
        MuelleRender();
        return 0;
    case WM_LBUTTONUP: {
        int x = (short)LOWORD(l), y = (short)HIWORD(l);
        int hit = MuelleHitTest(x, y);
        if (hit == -20) { // Mascot clicked -> hop + open Travel Postcard!
            g_muelleHopUntil = GetTickCount64() + 1500;
            MuelleShowPostcardWindow(true);
            MuelleRender();
        } else if (hit <= -10 && hit >= -17) {
            int cid = -10 - hit;
            if (cid == 0) MuelleShowAiPopover();
            else if (cid == 1) ShellExecuteW(nullptr, L"open", L"taskmgr.exe", nullptr, nullptr, SW_SHOWNORMAL);
            else if (cid == 2) ShowQuickSettings();
            else if (cid == 3) {
                if (!g_muelleShelfFiles.empty()) ShellExecuteW(nullptr, L"open", g_muelleShelfFiles.back().c_str(), nullptr, nullptr, SW_SHOWNORMAL);
                else LaunchFileManager(L"");
            } else if (cid == 4) ShowCalendar();
            else if (cid == 5) ShowCalendar();
            else if (cid == 6) { SmtcMediaCommand(2); MuelleRender(); }
            else if (cid == 7) { ++g_muellePhraseIdx; MuelleRender(); }
        } else if (hit >= 0 && hit < (int)g_muelleSlots.size()) {
            const auto& sl = g_muelleSlots[hit];
            if (sl.kind == 0) ToggleMenu(true);
            else if (sl.kind == 3) {
                wchar_t dl[MAX_PATH] = {};
                if (GetEnvironmentVariableW(L"USERPROFILE", dl, MAX_PATH)) {
                    wcscat_s(dl, L"\\Downloads");
                    LaunchFileManager(dl);
                }
            } else if (sl.kind == 4) {
                ShellExecuteW(nullptr, L"open", L"explorer.exe", L"shell:RecycleBinFolder", nullptr, SW_SHOWNORMAL);
            } else if (sl.kind == 1) {
                if (sl.hwnd && IsWindow(sl.hwnd)) {
                    // Muelle behavior: click active foreground app -> minimize; else restore & focus!
                    if (sl.hwnd == GetForegroundWindow() && !IsIconic(sl.hwnd)) ShowWindow(sl.hwnd, SW_MINIMIZE);
                    else {
                        if (IsIconic(sl.hwnd)) ShowWindow(sl.hwnd, SW_RESTORE);
                        SetForegroundWindow(sl.hwnd);
                    }
                } else if (sl.btnIdx >= 0 && sl.btnIdx < (int)g_btns.size()) {
                    int pi = g_btns[sl.btnIdx].pin;
                    if (pi >= 0 && pi < (int)g_pins.size()) LaunchMenuTarget(g_pins[pi].launch);
                }
            }
        }
        return 0;
    }
    case WM_RBUTTONUP: {
        POINT pt; GetCursorPos(&pt);
        MuelleShowContextMenu(h, pt);
        return 0;
    }
    case WM_DROPFILES: {
        HDROP hd = (HDROP)w;
        POINT pt = {}; DragQueryPoint(hd, &pt);
        int hit = MuelleHitTest(pt.x, pt.y);
        UINT n = DragQueryFileW(hd, 0xFFFFFFFF, nullptr, 0);
        bool onBin = (hit >= 0 && hit < (int)g_muelleSlots.size() && g_muelleSlots[hit].kind == 4);
        for (UINT i = 0; i < n; ++i) {
            wchar_t path[MAX_PATH] = {};
            if (DragQueryFileW(hd, i, path, MAX_PATH)) {
                if (onBin) {
                    // Double-null terminated path for SHFileOperationW -> Recycle Bin!
                    wchar_t dbl[MAX_PATH + 2] = {};
                    wcscpy_s(dbl, MAX_PATH, path);
                    SHFILEOPSTRUCTW op = {};
                    op.wFunc = FO_DELETE;
                    op.pFrom = dbl;
                    op.fFlags = FOF_ALLOWUNDO | FOF_NOCONFIRMATION | FOF_SILENT;
                    SHFileOperationW(&op);
                } else {
                    g_muelleShelfFiles.push_back(path);
                }
            }
        }
        DragFinish(hd);
        MuelleRender();
        return 0;
    }
    case WM_TIMER:
        if (w == 1 && g_muelleOn) MuelleRender();
        return 0;
    }
    return DefWindowProcW(h, m, w, l);
}

static void MuelleApplyTaskbarHide(bool hide) {
    if (!g_taskbar) return;
    if (hide) {
        if (IsWindowVisible(g_taskbar)) { ShowWindow(g_taskbar, SW_HIDE); g_muelleTaskbarHiddenByUs = true; }
    } else if (g_muelleTaskbarHiddenByUs) {
        ShowWindow(g_taskbar, SW_SHOWNOACTIVATE);
        g_muelleTaskbarHiddenByUs = false;
    }
}

static void MuelleApply(bool on, bool persist) {
    g_muelleOn = on;
    if (persist) RegSetDword(L"MuelleDockOn", on ? 1 : 0);
    if (!on) {
        MuelleApplyTaskbarHide(false);
        if (g_muelleWnd) { KillTimer(g_muelleWnd, 1); ShowWindow(g_muelleWnd, SW_HIDE); }
        if (g_muelleAiPop) ShowWindow(g_muelleAiPop, SW_HIDE);
        return;
    }
    if (!g_muelleWnd) {
        WNDCLASSW wc = {}; wc.lpfnWndProc = MuelleDockProc; wc.hInstance = GetModuleHandleW(nullptr);
        wc.lpszClassName = CLS_MUELLE_DOCK; wc.hCursor = LoadCursorW(nullptr, IDC_ARROW);
        RegisterClassW(&wc);
        g_muelleWnd = CreateWindowExW(WS_EX_LAYERED | WS_EX_TOPMOST | WS_EX_TOOLWINDOW | WS_EX_NOACTIVATE | WS_EX_ACCEPTFILES,
                                      CLS_MUELLE_DOCK, L"Muelle Dock", WS_POPUP,
                                      0, 0, 400, 120, nullptr, nullptr, wc.hInstance, nullptr);
    }
    MuelleApplyTaskbarHide(g_muelleHideBar);
    SetTimer(g_muelleWnd, 1, 900, nullptr);
    MuelleRender();
}

static void MuelleLoadSettings() {
    g_muelleOn         = RegGetDword(L"MuelleDockOn", 0) != 0;
    g_muelleTheme      = (int)RegGetDword(L"MuelleTheme", 0);
    g_muelleEdge       = (int)RegGetDword(L"MuelleEdge", 0);
    g_muelleHideBar    = RegGetDword(L"MuelleHideBar", 0) != 0;
    g_muelleMascotOn   = RegGetDword(L"MuelleMascotOn", 1) != 0;
    g_muelleMascotId   = (int)RegGetDword(L"MuelleMascotId", 0) % 6;
    g_muelleCardsMask  = RegGetDword(L"MuelleCardsMask", 0xFF);
    g_muelleCustomPhrase = RegGetStr(L"MuellePhrase");
    MuelleLoadPostcards();
    if (g_muelleOn) MuelleApply(true, false);
}

static void MuelleTick() {
    if (g_muelleOn && g_muelleWnd) MuelleRender();
}

static void MuelleShutdown() {
    MuelleApplyTaskbarHide(false);
    if (g_muelleWnd) { KillTimer(g_muelleWnd, 1); DestroyWindow(g_muelleWnd); g_muelleWnd = nullptr; }
    if (g_muelleAiPop) { DestroyWindow(g_muelleAiPop); g_muelleAiPop = nullptr; }
    if (g_muellePostWnd) { DestroyWindow(g_muellePostWnd); g_muellePostWnd = nullptr; }
    if (g_muelleDibDC) {
        SelectObject(g_muelleDibDC, g_muelleOldBmp);
        DeleteObject(g_muelleDib);
        DeleteDC(g_muelleDibDC);
        g_muelleDibDC = nullptr; g_muelleDib = nullptr; g_muelleBits = nullptr;
    }
}

// ---- Launcher command handler: :muelle [on|off|dark|light|auto|edge|mascot|cards|ai|postcards|hidebar|phrase] ----
static bool MuelleHandleLauncherCmd(const std::wstring& cmd, const std::wstring& arg) {
    if (cmd != L"muelle") return false;
    std::wstring a = Lower(Trim(arg));
    if (a.empty() || a == L"toggle") {
        MuelleApply(!g_muelleOn, true);
    } else if (a == L"on") {
        MuelleApply(true, true);
    } else if (a == L"off") {
        MuelleApply(false, true);
    } else if (a == L"dark") {
        g_muelleTheme = 1; RegSetDword(L"MuelleTheme", 1); MuelleApply(true, true);
    } else if (a == L"light") {
        g_muelleTheme = 2; RegSetDword(L"MuelleTheme", 2); MuelleApply(true, true);
    } else if (a == L"auto") {
        g_muelleTheme = 0; RegSetDword(L"MuelleTheme", 0); MuelleRender();
    } else if (a == L"ai") {
        MuelleShowAiPopover();
    } else if (a == L"postcards" || a == L"mail") {
        MuelleShowPostcardWindow(false);
    } else if (a == L"hidebar") {
        g_muelleHideBar = !g_muelleHideBar; RegSetDword(L"MuelleHideBar", g_muelleHideBar ? 1 : 0);
        MuelleApplyTaskbarHide(g_muelleOn && g_muelleHideBar); MuelleRender();
    } else if (a.rfind(L"edge ", 0) == 0) {
        std::wstring e = Trim(a.substr(5));
        g_muelleEdge = (e == L"left") ? 1 : ((e == L"right") ? 2 : 0);
        RegSetDword(L"MuelleEdge", (DWORD)g_muelleEdge); MuelleRender();
    } else if (a.rfind(L"mascot", 0) == 0) {
        std::wstring sub = Trim(a.size() > 6 ? a.substr(6) : L"");
        if (sub == L"off") { g_muelleMascotOn = false; RegSetDword(L"MuelleMascotOn", 0); }
        else if (sub == L"on") { g_muelleMascotOn = true; RegSetDword(L"MuelleMascotOn", 1); }
        else if (sub == L"next" || sub.empty()) { g_muelleMascotOn = true; g_muelleMascotId = (g_muelleMascotId + 1) % 6; RegSetDword(L"MuelleMascotId", (DWORD)g_muelleMascotId); }
        else {
            for (int i = 0; i < 6; ++i) if (sub == Lower(g_muelleMascotNames[i])) { g_muelleMascotId = i; g_muelleMascotOn = true; RegSetDword(L"MuelleMascotId", (DWORD)i); RegSetDword(L"MuelleMascotOn", 1); }
        }
        g_muelleHopUntil = GetTickCount64() + 1400;
        MuelleRender();
    } else if (a.rfind(L"cards", 0) == 0) {
        std::wstring sub = Trim(a.size() > 5 ? a.substr(5) : L"");
        if (sub == L"all") g_muelleCardsMask = 0xFF;
        else if (sub == L"none") g_muelleCardsMask = 0;
        else if (sub == L"ai") g_muelleCardsMask ^= (1u << 0);
        else if (sub == L"sys") g_muelleCardsMask ^= (1u << 1);
        else if (sub == L"status") g_muelleCardsMask ^= (1u << 2);
        else if (sub == L"shelf") g_muelleCardsMask ^= (1u << 3);
        else if (sub == L"clock") g_muelleCardsMask ^= (1u << 4);
        else if (sub == L"weather") g_muelleCardsMask ^= (1u << 5);
        else if (sub == L"media") g_muelleCardsMask ^= (1u << 6);
        else if (sub == L"phrases") g_muelleCardsMask ^= (1u << 7);
        RegSetDword(L"MuelleCardsMask", g_muelleCardsMask);
        MuelleRender();
    } else if (a.rfind(L"phrase ", 0) == 0) {
        g_muelleCustomPhrase = Trim(arg.substr(7));
        g_muellePhraseIdx = 0;
        RegSetStr(L"MuellePhrase", g_muelleCustomPhrase);
        MuelleRender();
    }
    return true;
}
