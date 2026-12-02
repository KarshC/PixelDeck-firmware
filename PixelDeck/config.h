// config.h - settings you might want to tweak. Secrets go in secrets.h, not here.
#pragma once

// ---- Look -----------------------------------------------------------------
// Show the pet picker on every boot (1) or only the first time / on long-press (0).
#define ALWAYS_SHOW_PICKER 0

// How long to wait for the album cover before giving up and showing the song without it.
// The screen changes once per song - new track, new cover and new colours all at once - so
// this is also how long the previous song can stay up. A 64 px cover is a few KB and
// normally lands in a fraction of a second.
#define ART_BUDGET_MS 3000

// Size of the background cells, in pixels. The background is drawn as a grid of chunky
// squares in three close shades rather than one flat colour, which is what gives the screen
// its pixel-art feel now that the palette is a single album colour. Bigger is blockier;
// 1 would be a flat background again.
#define BG_CELL_PX 16

// How far apart the three background shades are, 0-100. Higher is a louder, more obviously
// pixelated texture; 0 makes the background flat again.
#define BG_TEXTURE 100

// ---- Lyrics ---------------------------------------------------------------
// Show each lyric line this many ms early, so it appears as the singer starts it.
#define LYRIC_LEAD_MS 250

// ---- Spotify polling --------------------------------------------------------
// How often to ask Spotify what's playing. Your app shares one request quota
// across all users, so don't go below ~1500 ms.
#define POLL_PLAYING_MS 2000
#define POLL_PAUSED_MS 5000
#define POLL_IDLE_MS 10000

// The gap between stopping the music and the deck noticing you started it again is however
// long it waits between checks, so the rate decays from the moment the music stops rather
// than dropping straight to the slow one: you are most likely to put something else on soon
// after you stopped. Quick for the first minute, middling for the next four, slow after
// that - and touching the screen puts it straight back to quick.
#define POLL_QUICK_WINDOW_MS 60000    // stay at POLL_PLAYING_MS this long after the music stops
#define POLL_MEDIUM_WINDOW_MS 300000  // then POLL_PAUSED_MS until this long, then POLL_IDLE_MS

// ---- Wi-Fi -------------------------------------------------------------------
// Remember which access point we joined and go straight back to it next boot, instead of
// scanning every channel for the network. Worth a few seconds on a weak signal.
//
// Off by default: on the network this was built against the remembered access point often
// wasn't there any more, so every boot waited WIFI_HINT_MS for it and then scanned anyway -
// slower than just scanning. Worth turning on if you have a single access point on a fixed
// channel and a weak signal; the boot log names the access point it joined, so you can see
// whether it stays the same between boots before bothering.
#define WIFI_REMEMBER_AP 0

// How long to wait for the remembered access point. Going straight to a known channel and
// address should associate in well under a second, so this only has to cover a slow DHCP
// reply - it is a cap on wasted time, not a connection timeout.
#define WIFI_HINT_MS 2500

// ---- Clock -------------------------------------------------------------------
// With nothing playing for this long, the deck turns into a clock and the pet goes to
// sleep. Touch it to go back to the player. 0 keeps the player on screen always.
#define SLEEP_AFTER_MS 120000

// Your time zone, as a POSIX TZ string. It carries the daylight-saving rules with it, so
// the clock stays right across the changeover. Used when DECK_TZ_AUTO below is 0, and as the
// fallback until the first weather reply lands. Some to copy:
//   "EST5EDT,M3.2.0,M11.1.0"      US Eastern
//   "CST6CDT,M3.2.0,M11.1.0"      US Central
//   "MST7MDT,M3.2.0,M11.1.0"      US Mountain
//   "PST8PDT,M3.2.0,M11.1.0"      US Pacific
//   "GMT0BST,M3.5.0/1,M10.5.0"    UK
//   "CET-1CEST,M3.5.0,M10.5.0/3"  Central Europe
//   "IST-5:30"                    India (no daylight saving)
#define DECK_TZ "EST5EDT,M3.2.0,M11.1.0"

// 1 = work the time zone out from where the deck is rather than from the string above. The
// offset arrives free in the weather reply, so this needs the weather switched on and costs no
// extra request. It follows the offset as it currently stands rather than a rule, which means a
// daylight-saving change sorts itself out within WEATHER_REFRESH_MS - and that moving the deck
// to another time zone needs no edit here at all.
#define DECK_TZ_AUTO 1

#define CLOCK_24H 0   // 1 = "21:45", 0 = "9:45 PM"

// ---- Weather -----------------------------------------------------------------
// The forecast comes from Open-Meteo (https://open-meteo.com): free, and the only weather
// service of the three I looked at that needs no API key and no account at all. There is
// nothing to put in secrets.h for this.
//
// 1 = ask the network where the deck is at boot rather than using the coordinates below.
// There is no GPS on this board: the lookup reads the location of your internet connection
// (see geo.cpp), which is accurate to roughly the right town and no better. That is plenty for
// a temperature and a time zone. Moving the deck means unplugging it, and unplugging it means
// a reboot, so one lookup per boot is all it takes to follow you.
//
// What it costs you in privacy: one request per boot to ipwho.is, which learns your IP address
// - the return address on the request, which it sees either way. Nothing else is sent. Set this
// to 0 and no third party is contacted at all.
//
// A VPN will put the deck wherever its exit node is. If the toast at boot names the wrong town,
// that is what happened: set this to 0 and fill in the coordinates yourself.
#define DECK_GEO_AUTO 1

// Where the deck is when it is not looking it up: used when DECK_GEO_AUTO is 0, and as the
// fallback if the lookup fails. Two decimals is about a kilometre, which is as much as the
// weather cares about. The default is New York, to go with the Eastern time zone above.
#define DECK_LAT 40.71
#define DECK_LON -74.01

#define WEATHER_FAHRENHEIT 1   // 1 = "48F", 0 = "9C"

// How often to ask. The weather does not move in two seconds, and asking gently is what
// keeps a free service free. 0 switches the weather off and drops it from both screens.
#define WEATHER_REFRESH_MS 900000   // 15 minutes

// A reading older than this is dropped rather than shown. If the network goes away the deck
// would rather tell you nothing than this morning's temperature.
#define WEATHER_STALE_MS 5400000    // 90 minutes

// ---- Security ----------------------------------------------------------------
// 1 = check the certificate on every connection the deck makes against the specific root CA
// that is supposed to have signed it (see tls_roots.h), and refuse to talk otherwise. That
// covers the Spotify token refresh and API, the lyrics, the location lookup and the weather.
// Without it, a machine on your network can answer for any of them: feed the deck a location
// and a time zone of its choosing, or collect the refresh token on its way past.
//
// Two consequences worth knowing before you flash:
//
//   A certificate is only valid between two dates, so checking one needs a clock. The deck
//   therefore waits for NTP before its first Spotify request, which adds a second or two to
//   boot. If your network blocks NTP, nothing that needs a certificate will work and the
//   screen will say so.
//
//   Pinning breaks if a service changes CA. The symptom is one feature stopping dead with
//   "certificate refused" in the serial log. Setting this to 0 gets it working again while you
//   update the root in tls_roots.h - but note that 0 turns checking off for EVERYTHING, the
//   refresh token included, so treat it as a way to diagnose rather than a place to leave it.
//
// The album cover is the one exception and is not pinned at all, because Spotify serves images
// from several CDNs under different CAs. See the TLS note at the top of art.cpp for what guards
// it instead.
#define DECK_TLS_VERIFY 1

// ---- Display ----------------------------------------------------------------
// Pixel clock for the RGB panel. If the picture still drifts after the bounce buffer below,
// try 14000000 or 12000000.
#define LCD_PCLK_HZ 16000000

// Rows of the screen staged in fast internal RAM for the panel to read from.
//
// The frame buffer lives in PSRAM (768 KB - it has nowhere else to go). With no bounce
// buffer the display hardware reads that frame buffer directly, about 24 MB/s at the pixel
// clock above, and whenever anything else leans on PSRAM - Wi-Fi, TLS, the JPEG decode, the
// drawing surfaces - the display runs dry mid-line and the picture tears or slides sideways.
// A bounce buffer means DMA refills a small internal-RAM staging area ahead of the scan
// instead, which rides out those stalls.
//
// Each row is 1.6 KB and the driver keeps two buffers, so the cost is about 3.2 KB per row:
// 16 rows measured 53,936 bytes of internal RAM on this board, out of roughly 267 KB free at
// that point. Raise it if tearing remains, lower it if you run out of memory - and read the
// figure from the boot log rather than trusting this arithmetic. 0 restores the old
// no-bounce-buffer behaviour, for comparison.
#define LCD_BOUNCE_ROWS 16

// If touches land in the wrong place, flip these (1 = on).
#define TOUCH_SWAP_XY 0
#define TOUCH_INVERT_X 0
#define TOUCH_INVERT_Y 0

// ---- Debug ------------------------------------------------------------------
#define DECK_DEBUG 1   // 1 = print what's happening to the Serial Monitor (115200 baud)

// Set to 1 to boot the screen on its own, with the network task never started. The player
// sits on its "waiting for music" state and the pet still dances, but nothing touches Wi-Fi
// or PSRAM besides the drawing code. It's the A/B test for a tearing picture: if the screen
// is steady like this and tears with the network running, the cause is PSRAM contention
// (raise LCD_BOUNCE_ROWS) rather than panel timing (lower LCD_PCLK_HZ).
#define DECK_UI_ONLY 0
