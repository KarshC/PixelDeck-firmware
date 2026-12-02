// PixelDeck.ino - a Spotify "now playing" desk display with a pixel pet.
// Board: Waveshare ESP32-S3-Touch-LCD-4.3 (800x480 touch).
//
// File map
//   PixelDeck.ino   setup() + the UI loop (core 1)
//   board.*         screen, touch and I/O-expander drivers
//   ui.*            the Pixel Pet screens (pure C++, testable on a PC)
//   surface.*       off-screen drawing + pixel font; font5x9.h, pets.h are generated data
//   textutil.*      lyrics parser, word wrap, accent folding, pixel downsampling
//   romanize.*      spells Hangul/Cyrillic/Greek/kana/Devanagari in Latin letters
//   shared.*        state shared between the two cores (mutex + snapshot)
//   net.cpp         background network task (core 0)
//   spotify.cpp     Spotify Web API
//   lyrics_net.cpp  LRCLIB lyrics
//   art.cpp         album cover download + JPEG decode
//   weather.cpp     current conditions from Open-Meteo, and the UTC offset with them
//   geo.cpp         where the deck is, from the network (no GPS on this board)
//   geo_util.cpp    checking and converting what that lookup sends back (PC-testable)
//   net_tls.cpp     pinned certificates, bounded replies: the floor under both of those
//   net_tls.h       what that floor offers (kept out of net.h: the UI needs no TLS stack)
//   tls_roots.h     the two certificate authorities the deck will trust, and no others
//   config.h        settings you can tweak; secrets.h holds your passwords (you create it)
#include <Arduino.h>
#include <Preferences.h>
#include <esp_system.h>
#include "config.h"
#include "board.h"
#include "shared.h"
#include "net.h"
#include "ui.h"

// Why did the chip last restart? The ESP32 remembers, which makes crashes and power dips easy to tell apart.
static const char *resetReason() {
  switch (esp_reset_reason()) {
    case ESP_RST_POWERON: return "power on / reset button";
    case ESP_RST_SW: return "software restart";
    case ESP_RST_PANIC: return "CRASH (panic) - the lines before the reboot show where";
    case ESP_RST_INT_WDT: return "CRASH (interrupt watchdog)";
    case ESP_RST_TASK_WDT: return "CRASH (task watchdog: something hung)";
    case ESP_RST_WDT: return "CRASH (watchdog)";
    case ESP_RST_BROWNOUT: return "BROWNOUT - the power dipped; try another USB port or a wall charger";
    case ESP_RST_EXT: return "reset pin";
    case ESP_RST_DEEPSLEEP: return "wake from deep sleep";
    default: return "other";
  }
}

static DeckUI ui;
static Snapshot snap;  // ~16 KB, so it lives in static memory rather than on the stack
static Preferences prefs;

void setup() {
  Serial.begin(115200);
  delay(300);
  Serial.printf("\n[PixelDeck] booting (last reset: %s)\n", resetReason());
  if (!psramFound()) Serial.println("[PixelDeck] No PSRAM! Set Tools > PSRAM to \"OPI PSRAM\".");

  if (!sharedBegin()) Serial.println("[PixelDeck] out of memory (shared state)");
  if (!boardBegin()) Serial.println("[PixelDeck] display failed to start");

  prefs.begin("deck", false);
  int pet = prefs.getInt("pet", -1);  // -1 = never chosen
  bool showPicker = pet < 0 || ALWAYS_SHOW_PICKER;
  if (!ui.begin(boardPush, pet < 0 ? 0 : pet, showPicker)) Serial.println("[PixelDeck] out of memory (UI)");

#if DECK_UI_ONLY
  Serial.println("[PixelDeck] DECK_UI_ONLY: network task not started (screen-only test build).");
#else
  netStart();
#endif
  Serial.printf("[PixelDeck] free heap %u, free PSRAM %u\n", ESP.getFreeHeap(), ESP.getFreePsram());
}

static void send(DeckCmd c) {
  if (xQueueSend(gCmdQueue, &c, 0) != pdTRUE) DLOG("[ui] command queue full, dropped\n");
}

void loop() {
  uint32_t start = millis();
  TouchPoint touch = boardTouch();
  buildSnapshot(snap, start);
  UIAction a = ui.frame(snap, start, touch);

  switch (a.type) {
    case UIAction::PLAY:
    case UIAction::PAUSE: {
      // Optimistic update: flip the button now; the next poll confirms (or corrects) it.
      {
        Locker l;
        uint32_t now = millis();
        g.progressMs = estimatePositionLocked(now);
        g.sampleMs = now;
        g.isPlaying = a.type == UIAction::PLAY;
      }
      send(a.type == UIAction::PLAY ? CMD_PLAY : CMD_PAUSE);
      break;
    }
    case UIAction::NEXT: send(CMD_NEXT); break;
    case UIAction::REFRESH: send(CMD_REFRESH); break;
    case UIAction::PREV: send(CMD_PREV); break;
    case UIAction::PICK_PET: prefs.putInt("pet", a.value); break;
    default: break;
  }

  uint32_t spent = millis() - start;
  if (spent < 33) delay(33 - spent);  // ~30 frames per second
}
