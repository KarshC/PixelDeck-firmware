# Pixel Deck firmware

A Spotify "now playing" desk display for the **Waveshare ESP32-S3-Touch-LCD-4.3** (800x480 touch).
It shows the real album cover in chunky pixels, synced lyrics from LRCLIB, play/pause/skip
buttons, and a pixel pet (pick from nine) that dances while music plays. Each pet brings its own
colour scheme from whatever is playing - the whole palette is built from one colour off the album
cover - and lyrics in other alphabets are spelled out in Latin letters so you can still sing
along. Leave the music off
for a couple of minutes and it becomes a clock with the pet asleep under it.

![Player screen](screenshots/pixel-deck-player.png)

## What you need

| | |
| --- | --- |
| Board | **Waveshare ESP32-S3-Touch-LCD-4.3** - 800x480 capacitive touch, 8 MB flash, 8 MB PSRAM. The firmware is written against this board's pin map and display timings; it will not run on a different panel unchanged. |
| Cable | USB-C. The board has two USB ports - the one labelled **UART** is the one you flash over. |
| Account | **Spotify Premium.** The playback endpoints this uses are Premium-only, so a free account will log in fine and then never show a song. |
| Anything else | No. Lyrics (LRCLIB), weather (Open-Meteo) and location (ipwho.is) are all free, keyless and account-free. |

## Setup

About twenty minutes, most of it waiting for the Arduino IDE to install things.

### 1. Arduino IDE and libraries

Install the [Arduino IDE](https://www.arduino.cc/en/software) 2.x, then:

1. **File > Preferences > Additional boards manager URLs** - add
   `https://espressif.github.io/arduino-esp32/package_esp32_index.json`
2. **Tools > Board > Boards Manager** - search `esp32`, install **esp32 by Espressif Systems** (3.x).
3. **Tools > Manage Libraries** - install all three:
   - **GFX Library for Arduino** (by Moon On Our Nation)
   - **ArduinoJson** 7.x
   - **JPEGDEC**

### 2. Make yourself a Spotify app

The deck logs in as *your own* Spotify app, so you need to create one. It is free and takes a minute.

1. Open the [Spotify developer dashboard](https://developer.spotify.com/dashboard) and click **Create app**.
2. Call it anything. Under **Redirect URIs** add exactly this, and click Add:

   ```
   http://127.0.0.1:8888/callback
   ```

3. Tick **Web API**, agree and save.
4. Open the app's **Settings** and copy the **Client ID**, then **View client secret** and copy that too.

A fresh app sits in *development mode*, which is all this needs: it allows up to five listeners and
requires the owner to have Premium. There is nothing to submit for review.

### 3. Get a refresh token

Open `tools/get_token.py` and paste your client ID and secret into the two lines at the top. Then run
it on the computer you browse from:

```bash
python tools/get_token.py
```

It opens Spotify in your browser; approve the request, and the script prints a long **refresh token**
to the terminal. That one string is what lets the deck log itself back in forever without you.

### 4. Fill in your secrets

```bash
cp PixelDeck/secrets_template.h PixelDeck/secrets.h
```

Then edit `PixelDeck/secrets.h`:

```c
#define WIFI_SSID      "your-2.4GHz-network"
#define WIFI_PASS      "your-wifi-password"
#define CLIENT_ID      "from step 2"
#define CLIENT_SECRET  "from step 2"
#define REFRESH_TOKEN  "from step 3"
```

The ESP32-S3 has no 5 GHz radio, so that has to be a **2.4 GHz** network. If your router serves both
bands under one name it will usually still work, but a separate 2.4 GHz SSID is the reliable answer.

`secrets.h` is the only file here with anything private in it, and it is listed in `.gitignore`. Keep
it that way - and if you fork this, don't commit `tools/get_token.py` after pasting your own
credentials into it.

### 5. Flash it

Open `PixelDeck/PixelDeck.ino` and set **Tools** to:

| Setting | Value |
| --- | --- |
| Board | ESP32S3 Dev Module |
| Flash Size | 8MB (64Mb) |
| PSRAM | OPI PSRAM |
| Partition Scheme | 8M with spiffs (3MB APP/1.5MB SPIFFS) |
| Upload Speed | 921600 |

Plug into the **UART** port, select it under **Tools > Port**, and hit Upload. Then open the **Serial
Monitor at 115200 baud**: the boot log narrates every step, and it is the first place to look if
anything below goes wrong.

### 6. First boot

Pick a pet and tap **PLAY WITH (name)**, then start a song on any Spotify device. Long-press the pet
to swap it, tap it to make it hop, and touch anywhere on the clock to get back to the player.

Nothing else is configured by hand - the deck works out its own location, time zone and weather.

## If something does not work

The deck explains itself on screen rather than just failing, and the Serial Monitor has the detail.

| What you see | What it means |
| --- | --- |
| `Connecting to Wi-Fi...` and it stays there | Not a 2.4 GHz network, or `WIFI_SSID` / `WIFI_PASS` is wrong. Both are case-sensitive. |
| `Refresh token rejected` | The `REFRESH_TOKEN` is stale or got truncated when pasted. Re-run `get_token.py` and copy the whole string. |
| `CLIENT_ID or CLIENT_SECRET looks wrong` | They don't match the dashboard app, or the client ID got pasted into both lines. |
| `No active device. Start Spotify on your phone or PC first.` | Working as intended - Spotify only reports a song once something is actually playing somewhere. |
| `LRCLIB doesn't have this one yet` | That track has no synced lyrics in the public database. Nothing to fix. |
| It stalls before the clock appears | NTP hasn't answered yet. Checking a certificate needs a real clock, so the deck waits rather than trusting whoever replies. |
| The toast at boot names the wrong town | A VPN - the lookup sees the exit node. Set `DECK_GEO_AUTO` to 0 in `config.h` and fill in `DECK_LAT` / `DECK_LON`. |
| The picture tears or slides sideways | See [If the picture tears](#if-the-picture-tears) below. |

## Running the UI on a PC

You do not need the board to work on the UI. `pc-preview/` compiles the drawing, lyrics and
romanization code against a stub, runs 7620 assertions, and renders every screen to a `.ppm` image:

```bash
sh pc-preview/build.sh
```

It needs a C++17 compiler (g++ or clang); on Windows use WSL or MSYS2. The resulting `out_*.ppm`
files open in GIMP, IrfanView or `ffmpeg`. This is how the screenshots above were made.

## Regenerating the generated headers

`pets.h` and `font5x9.h` are checked in, so you only need these if you change a sprite or a glyph:

```bash
python tools/make_pets_h.py tools/pets.json PixelDeck/pets.h
```

```bash
python tools/make_font.py PixelDeck/font5x9.h
```

On the device: tap a pet and then PLAY WITH (name) on first boot. Long-press the pet to pick another
one, and tap it to make it hop. When the clock comes up, touch anywhere to go back to the player.
The deck works out where it is on its own, so there is nothing to set for the weather or the clock.
If the toast at boot names the wrong town - a VPN will do that - set `DECK_GEO_AUTO` to 0 in
`config.h` and fill in `DECK_LAT` and `DECK_LON` yourself.
The cover is always shown at its own 64 px resolution - that is what Spotify sends, so it is as much
of the artwork as the deck has.

## Folders

| Folder | What's in it |
| --- | --- |
| `PixelDeck/` | The Arduino sketch (see the file map at the top of `PixelDeck.ino`) |
| `tools/` | `get_token.py` (Spotify login), `pets.json` + `make_pets_h.py` (pets and their sprites), `make_font.py` (the pixel font) |
| `pc-preview/` | Runs the UI and lyrics code on a PC: 7620 checks, plus screen renders (`build.sh`) |
| `screenshots/` | What the screens look like |

## How it works

Two FreeRTOS tasks, one per CPU core:

- **Core 0, network task (`net.cpp`):** keeps Wi-Fi up and refreshes the Spotify token. It polls
  `currently-playing` every 2 s while music plays, and right away after you press a button or touch
  the screen. On a new song it downloads the 64 px cover (`art.cpp`) and the lyrics (`lyrics_net.cpp`).
  Once the music stops the rate decays rather than dropping straight to the slow one - see below.
- **Core 1, UI loop (`PixelDeck.ino`):** about 30 times a second it reads touch and copies the shared state
  under a mutex (`shared.cpp`). It then lets `ui.cpp` redraw only what changed. Between polls, the song position is
  estimated from `millis()`, so lyrics stay smooth.

All drawing happens in small off-screen buffers (`surface.cpp`), which are copied to the screen in one go,
so you never see half-drawn text. That code has no hardware dependencies, which is why the PC preview can
run it unchanged.

## Lyrics in other alphabets

The pixel font is ASCII, so anything else has to be spelled out in Latin letters first
(`romanize.cpp`, about 3.4 KB of flash and no RAM):

| Script | What happens |
| --- | --- |
| Korean (Hangul) | Spelled out. Every one of the 11,172 syllables comes from a formula, not a table. |
| Russian, Ukrainian, Greek | Spelled out from a small table. |
| Japanese kana | Spelled out, including the small tsu doubling a consonant and the katakana long mark. |
| Hindi (Devanagari) | Spelled out, dropping the inherent "a" at the end of a word. |
| Kanji, Chinese, Arabic, Thai, ... | No mechanical reading exists without a big dictionary, so the panel hums along instead: the line becomes a stand-in like "la la la" and the heading reads LYRICS (HUMMING ALONG). |

Syllables are spelled one at a time with no sound-change rules, so Korean comes out
"gamsahapnida" where a speaker would say "gamsahamnida". It is meant for reading along with a
song, not for studying the language.

A line that romanizes into scraps - a Kanji lyric with a few kana in it, which would come out as
`?no?ga?koeru` - is treated as unreadable and hums instead.

## Where the colours come from

Every colour on screen is built from one colour taken off the album cover, so the deck changes with
what is playing. Nothing is hand-picked and the pets carry no palette of their own.

When a cover arrives the network task runs two passes over it. `dominantColour()` finds the busiest
bucket of vivid, mid-bright pixels - weighted so a dark background or a white border can't win on
area alone - and that gives the hue. `coverLuma()` averages the whole image, and that decides the
direction: a dark sleeve gives a dark deck. The two are deliberately separate, because a dark cover
with one bright detail on it should still read as dark.

`themeFromColour()` then places that hue at ten different lightnesses and saturations, one per role
- low saturation over the big areas, because a strongly coloured background is tiring, and full
saturation on the small ones, because a strongly coloured play icon is the point.

The safety argument is the part worth knowing. Every pair that ends up as text on something is
measured, and whichever is too close has its lightness pushed away until it clears. The accent is
scanned rather than nudged: it has to be dark enough to read on an ink-filled button, light enough
to stand out from a card, and clear of its own label - and how far it must travel to get there
depends enormously on hue, since green carries most of a colour's luminance and blue almost none.
The PC tests sweep 216 cover colours in both directions and check all ten pairs on every one.

A sleeve with no real colour on it returns nothing, and rather than snapping back to a default the
deck simply keeps the last palette. That is also what happens when the music stops, so the clock
holds the mood of whatever played last. `DEFAULT_THEME` in `ui.cpp` covers first boot only.

Every song prints what it found:

```
[art] cover colour #C8324B
[art] cover is dark overall
```

## The pixelated background

The background isn't flat. It is a grid of `BG_CELL_PX` squares in three close shades of the
palette, which is what gives the screen its pixel-art feel now that the cover supplies the colour.
`BG_TEXTURE` sets how far apart those shades are; 0 makes it flat again.

The shade of each cell comes from a hash of its position **on the screen**, not within the panel
being drawn. The screen is painted as separate surfaces pushed at different offsets, so deriving
the pattern locally would restart the grid at every panel and leave a visible seam down each edge.

## The time and weather strip

The space above the cover used to be empty. It now carries the time and date on the left and middle
and the current conditions on the right, and on the sleep screen the same strip carries the weather
alone - the time is already there in 14x, and saying it twice would be silly.

It costs no memory. The strip is 752x24, which is exactly the pet picker's header, and you can never
be on both screens at once, so the two share one surface.

It sits at y 8 rather than hard against the top bezel. Every other edge of this layout is inset - 24 px
at the sides, 24 below the bottom bar - and the picker's own header already sat at y 20, so row zero
was the odd one out. The panels below moved down by the same 8 px, taken from the gap above the
bottom bar, so nothing changed size. All three items are drawn bold; note that bolding this font
draws each glyph twice a pixel apart, so the right-aligned weather has to measure itself bold or it
hangs a pixel off the end.

The weather comes from [Open-Meteo](https://open-meteo.com): free, and the only service of the three
I looked at that wants no API key and no account, so there is nothing to add to `secrets.h`.
`WEATHER_FAHRENHEIT` picks the unit and `WEATHER_REFRESH_MS` of 0 switches the whole thing off.

It is asked for once every fifteen minutes, and never before a Spotify poll has gone out, so the
thing you are actually waiting for at boot never queues behind the weather. A failed fetch retries in
a minute rather than every time round the loop, and a reading older than `WEATHER_STALE_MS` is
dropped rather than shown - if the network goes away the deck would rather tell you nothing than this
morning's temperature.

Open-Meteo answers with a WMO code, the standard vocabulary for "light drizzle" or "thunderstorm with
hail". The deck stores the raw number and `ui.cpp` decides what to call it and which of seven icons
to draw, so the wording lives next to the font that has to fit it. The icons are 7x8 rect lists like
the transport buttons, drawn at 14x16, and deliberately blunt: three fat raindrops read as rain from
across a desk where five thin ones turn to mush. A code nobody recognises gets a plain cloud and the
word "Weather" rather than a confident guess.

The icon is drawn in the album accent, but only where that clears a contrast ratio of 3 against the
background - otherwise it falls back to ink. Text is protected by the palette generator's own floors;
an icon is a graphic and has none, so a cover whose colour lands near its own background would
otherwise hide the weather completely.

```
[weather] 47F, code 53, dark (in 412 ms)
```

## Where it thinks it is, and what time that makes it

Neither the location nor the time zone is configured by hand. There is no GPS on this board and it
does not need one: the deck sits on a desk and only moves when you unplug it, and unplugging it is a
reboot, so one lookup per boot is enough to follow you anywhere.

The lookup is [ipwho.is](https://ipwho.is) - free, no API key, no account, and unlike the free tier of
the other candidate it answers over HTTPS, so the reply can be authenticated rather than merely
received. It reads the location of your internet connection, which is accurate to roughly the right
town. The three services I compared placed one address in three different towns about 30 km apart;
that is the honest resolution, and it is plenty for a temperature and a zone. A toast at boot names
the town it settled on, because the failure mode here is silent and two seconds of reading beats
wondering in July why it is 4 degrees.

The time zone then arrives free. Open-Meteo takes `timezone=auto` and returns `utc_offset_seconds`
in the reply the deck was already fetching, so there is no second service and no extra request. That
offset becomes a POSIX `TZ` string - the IANA name it also sends (`America/Chicago`) is useless here,
because the zone database that would turn it into an offset is not on the board. Note the sign flip
on the way: POSIX counts westward as positive, so US Central is `UTC6` and India is `UTC-5:30`.

Because the offset is the live one rather than a rule, the quarter-hourly refresh is also what
carries the clock across a daylight-saving change - a few minutes late, at two in the morning, with
no `M3.2.0,M11.1.0` to get wrong. `DECK_TZ` is still there as the fallback, and `DECK_TZ_AUTO` of 0
goes back to using it.

```
[geo] 32.7767, -96.7970 - Dallas (in 388 ms, verified)
[weather] 54F, code 0, daylight (in 412 ms, verified)
[time] zone is UTC6 (UTC offset -21600 s)
```

## What the deck trusts

Every connection the deck makes is pinned, bar one. `tls_roots.h` carries the specific root CA that
signs each service, and a certificate from any other CA on earth is refused, valid or not:

| Connection | Pinned to | What it would cost you |
|---|---|---|
| `accounts.spotify.com` | Certainly R1 **+** Starfield G2 | the refresh token and client secret |
| `api.spotify.com` | DigiCert Global Root G2 | the access token, and control of playback |
| `lrclib.net` | GTS Root R4 | wrong lyrics |
| `ipwho.is` | GTS Root R4 | a location of someone else's choosing |
| `api.open-meteo.com` | ISRG Root X2 | a temperature, and the clock's time zone |

Every root was fetched from its issuer, or from the Mozilla CA bundle with the bundle's published
fingerprint checked against the file, over a connection the host's own trust store validated - not
copied out of a search result. Each was then tested against the endpoint it is for *and* against one
it is not, so the pinning is known to be tight rather than merely present. With a CA set, mbedTLS
also checks the name on the certificate against the host asked for, so both halves of "is this
really them" are covered.

The Spotify token connection needs **two** roots, and the reason is a good illustration of why
pinning wants testing rather than assuming. `accounts.spotify.com` sends a leaf signed by "Certainly
Intermediate R1" and stops there - it never sends a root. That intermediate exists twice over: once
signed by Certainly's own root, and once cross-signed by Starfield Root CA G2, which is what the
server actually sends today. Pinning the obvious root fails outright; pinning only the one in use
works until the day the server switches. Both are in, either chain validates, and the pair was
checked to still reject `api.spotify.com`.

Checking a certificate needs a clock, because validity is a pair of dates, and the ESP32 boots in
1970 - so every verified connection waits for NTP rather than failing for a reason that has nothing
to do with the network. **This now includes Spotify**, which used to go out immediately, so expect a
second or two more before the first song appears. If NTP never answers, the screen says so and the
deck keeps waiting rather than quietly dropping back to trusting whoever replies: blocking NTP would
otherwise be a way to switch the pinning off from outside.

NTP itself is unauthenticated UDP, which makes the clock a way to attack the certificate check: wind
it back far enough and an expired certificate looks current again. Hence the floor in `net_tls.cpp`,
set near the build date, below which the deck treats the time as not yet known.

Nothing in either reply is believed before it has been range-checked. Coordinates have to be on Earth
and not exactly (0, 0), which is what a service returns when it has no idea and is a thousand
kilometres off West Africa. Offsets have to fall between UTC-12 and UTC+14. Temperatures have to be
within 150 degrees of zero. The town name is the only part that reaches the screen as text, so it is
ASCII-folded, stripped to printable characters, bounded, required to contain a letter, and has `%`
removed - no town has one, and it means the name is harmless even somewhere a printf format string
belongs. Replies are read into fixed buffers that refuse anything bigger instead of growing to meet
it, because `getString()` would happily accept a hundred megabytes from a service having a bad day.
Redirects are refused outright, since following one would send the request to a host the pinned root
was never meant to vouch for.

Everything above is checked by `testGeoHostile()` and `testArtHostCheck()` in
`pc-preview/host_test.cpp`, including a sentinel past the end of every output buffer. Each guard was
then deliberately broken to confirm the tests fail without it - which is also how two of them turned
out not to be doing the work they appeared to: the scheme check in `urlHostHasSuffix` needed a test
with an eight-character scheme before anything caught its removal, and the userinfo handling in the
same function changes no answer at all, for reasons written down next to it.

And the privacy side, since it is a request to a stranger either way: ipwho.is learns your IP
address, which is the return address on the request and which it would see whatever the request
asked about. Nothing else is sent - no account, no identifier, no Spotify token, and a deliberately
generic `User-Agent`. `DECK_GEO_AUTO` of 0 means the request is never made at all.

**The album cover is the exception**, and deliberately so. Spotify serves images from several hosts
behind different authorities - `i.scdn.co` and `image-cdn-*.spotifycdn.com` are DigiCert,
`mosaic.scdn.co` is GlobalSign on an intermediate rotated every quarter. Pinning that would mean
covers silently vanishing whenever Spotify moved a CDN, and what an impostor gains there is a wrong
picture rather than a credential. So instead: the URL arrives over the pinned, authenticated
`api.spotify.com` connection so nobody can substitute it; the host is checked against Spotify's own
image domains, because this is the only request whose address the deck did not write itself; and the
body is capped with a reply that won't declare its length refused outright. The residual risk is a
crafted JPEG against the decoder - pin it to `ROOT_DIGICERT_G2` if you would rather have that than
playlist mosaics.

**What none of this covers.** The refresh token also sits in NVS and inside the compiled binary as
plain text, so anyone who can read the board's flash can read the token. A certificate cannot help
with that; ESP32-S3 flash encryption is the answer if you need one.

## The sleep clock

With nothing playing for `SLEEP_AFTER_MS` (two minutes by default; 0 turns it off), the deck shows
the time in big pixel digits with the pet asleep underneath. Touch anywhere to go back to the
player, or just start a song - it leaves the clock on its own.

The time comes from NTP as soon as Wi-Fi is up, and the clock only appears once that has answered,
so it never shows 1970. `DECK_TZ` is a POSIX time-zone string that carries the daylight-saving rules
with it, so the deck handles the changeover by itself; `config.h` lists a few to copy. `CLOCK_24H`
switches between "9:45 PM" and "21:45".

It is cheap to leave running: one surface holds the time, the date and the sleeping pet, and the
whole thing is pushed once a second for the blinking colon.

## How quickly it notices

Spotify has no way to push playback changes to a device like this, so the deck asks, and the gap
between asking is how long it can take to notice you pressed play somewhere else.

Asking slowly whenever nothing is playing gets that backwards: it is slowest exactly when you are
most likely to be walking back to it. So the rate decays from the moment the music stops instead:

| Since the music stopped | Asks every |
| --- | --- |
| playing right now | `POLL_PLAYING_MS` (2 s) |
| under `POLL_QUICK_WINDOW_MS` (1 min) | `POLL_PLAYING_MS` (2 s) |
| under `POLL_MEDIUM_WINDOW_MS` (5 min) | `POLL_PAUSED_MS` (5 s) |
| longer | `POLL_IDLE_MS` (10 s) |

Touching the screen anywhere resets that to the quick rate and asks immediately, so a deck that has
been idle all afternoon still catches up the moment you walk up to it. The transport buttons already
force a check of their own, so they don't ask twice. The current rate is printed when it changes:

```
[spotify] checking every 5000 ms
```

## Boot time

Most of a cold boot is joining Wi-Fi, and how long that takes depends on signal: measured on this
board, 1.9 s at -61 dBm and 6.3 s at -72 dBm, because finding the network means scanning every
channel for it.

So the deck remembers the channel and the access point's address in flash and goes straight there
next time, which skips the scan. If that AP doesn't answer within five seconds it falls back to a
normal scan and stops trying the remembered one until the next reboot - so moving the deck, or a
router that changes channel, costs five seconds once rather than on every attempt. The remembered
AP is tagged with a fingerprint of `WIFI_SSID`, so changing networks in `secrets.h` discards it,
and it is only rewritten when it actually changes, because an NVS write is a flash write and that
stalls the PSRAM the display is reading from.

The Spotify access token gets the same treatment. It is valid for an hour but used to be thrown
away on every reboot, costing a TLS round trip to accounts.spotify.com to fetch a new one. It is
now kept in flash with its expiry, under the same tag as the refresh token - so pasting a new
`REFRESH_TOKEN` into `secrets.h` discards it along with everything else from the old login. A
restored token is used straight away and checked against the clock once NTP answers; one that
turns out to be dead comes back as a 401, which was always refreshed and retried anyway.

The boot log says which path it took and how long it took:

```
[wifi] trying the remembered access point on channel 6
[wifi] connected in 980 ms, IP 192.168.0.209, signal -66 dBm
```

## Settings (`config.h`)

`BG_CELL_PX`, `BG_TEXTURE`, `ART_BUDGET_MS`, `LYRIC_LEAD_MS`, the poll rates and their windows, `SLEEP_AFTER_MS`,
`DECK_TZ`, `DECK_TZ_AUTO`, `CLOCK_24H`, `DECK_GEO_AUTO`, `DECK_LAT` and `DECK_LON`,
`WEATHER_FAHRENHEIT`, `WEATHER_REFRESH_MS`, `WEATHER_STALE_MS`, `DECK_TLS_VERIFY`, `LCD_BOUNCE_ROWS` and `LCD_PCLK_HZ` (see below), `DECK_UI_ONLY` and the
touch axis flips.

## If the picture tears

The frame buffer is 768 KB, so it has to live in PSRAM. The display hardware reads it about
24 MB/s, and this firmware puts almost everything else in PSRAM too: the JPEG buffers, the JSON
documents, the lyric array and all ten drawing surfaces. When they collide the display runs dry
mid-line and the picture tears or slides sideways.

`LCD_BOUNCE_ROWS` (config.h) is the fix. DMA stages that many rows in fast internal RAM ahead of
the scan, so a stall in PSRAM no longer reaches the panel. It defaults to 16 rows. Each row is
1.6 KB and the driver keeps two buffers, so budget about 3.2 KB per row - 16 rows measured 53,936
bytes. The boot log prints what it actually took, so check rather than assume:

```
[board] panel up: 16000000 Hz pixel clock, bounce buffer 16 rows (53936 bytes of internal RAM), 213452 free
```

If it still tears, work through these in order:

1. **Raise `LCD_BOUNCE_ROWS`** to 24 or 32 - that is roughly 80 KB or 108 KB. Watch the "free"
   figure in that boot line: Wi-Fi and TLS want tens of KB of internal RAM to work in, and with
   keep-alive on the API connection holds its buffers open between polls as well.
2. **Find out whether it's bandwidth or timing.** Set `DECK_UI_ONLY 1` and reflash. The network
   task never starts, so the screen draws with nothing else touching PSRAM. Steady here but torn
   with the network running means bandwidth, so keep going down this list. Torn even here means
   panel timing instead, so go to step 4.
3. **Lower the pet's frame rate.** It redraws a 220x364 surface 25 times a second, which is the
   largest steady PSRAM load the UI makes. The two `now - lastPetDraw_ >= 40` checks in `ui.cpp`
   (the player's pet and the picker's) are that interval in milliseconds; 50 or 60 costs little
   visually.
4. **Lower `LCD_PCLK_HZ`** to 14000000 or 12000000. This reduces how fast the panel demands
   pixels, at the cost of refresh rate.

Note that `prefs.putInt`/`putString` write to flash, which briefly stalls PSRAM too - so a single
glitch exactly when you pick a pet, or once an hour when the Spotify token rotates, is expected
and not worth chasing.

## Notes

- Every connection except the album cover is pinned to a specific root CA and refuses anything else
  (`DECK_TLS_VERIFY 1`, the default - see [What the deck trusts](#what-the-deck-trusts)). Setting it
  to 0 falls back to encrypted-but-unverified, which is a fair trade for a gadget on your own network
  but is not a pattern to copy into production code.
- The refresh token also lives in NVS and inside the compiled binary as plain text, so anyone who can
  read the board's flash can read it. ESP32-S3 flash encryption is the answer if that matters to you.
- Spotify developer apps in development mode allow up to five users and need the owner to have Premium.
- The UI/lyrics code was tested on a PC. The board-specific code (display timings, touch, Wi-Fi) was
  written from Waveshare's pin map and community examples for this board, but it gets its first real run
  on your hardware.

## License

[MIT](LICENSE) - do what you like with it, just keep the copyright notice. The pixel font, the pet
sprites and the UI code are original work and covered by it; the Arduino libraries, the Spotify and
LRCLIB APIs and the root certificates in `tls_roots.h` are their owners.
