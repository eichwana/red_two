#pragma once
// Save sync with a recomp-saves server (save_sync.cpp; the client, recomp_saves_client.cpp, is
// shared with the other ports). On only when the user folder holds save_server.json
// ({"url": "http://<server>:42420", "token": "<from the server's add-device>", "device": "<name>"});
// without it nothing changes and the menu shows nothing of it.
//
// The memory card image (cardImagePath) is save set "saves" of game "red_two". At start a worker
// asks the server for its newest card: one newer than this device's, with the local card unchanged
// since the last sync, replaces the local card before the game boots (the old one goes to
// saves/sync-backups/); a local card changed since then goes up. When both changed, the launcher
// asks which to keep. During play every finished card write is uploaded, and quitting uploads the
// last one. Each device remembers what it last synced in <card>.sync.json.
#include <string>

namespace rt::savesync {

// At start, after the settings: reads save_server.json and starts the check (a worker thread)
void init();
// main.cpp, just before the game reads its card: waits for the start check (a few seconds at
// most). From here on the card is the game's: a download no longer replaces it.
void beforeBoot();
// hw.cpp cardFlush, around each write to the card's file (uploads wait for a quiet card)
void cardWriteBegin();
void cardWriteEnd();
// Quitting (main.cpp quitToDesktop, after the card is flushed): uploads a card that changed since
// the last upload, waiting a few seconds at most
void finish();

enum class Phase { Off, Checking, Synced, Uploading, Downloading, Conflict, Offline, Failed };
struct Status {
    Phase phase = Phase::Off;
    std::string text;  // one line for the menu ("Up to date with the server: revision 12, ...")
    // Conflict: the two cards
    std::string localWhen;                              // this device's, last written (local time)
    std::string serverDevice, serverWhen, serverNote;   // the server's newest
    int serverRev = 0;
    bool booted = false;  // the game has its card: the server's can only come at the next start
};
Status status();

void keepLocal();  // Conflict: this device's card goes to the server (the server keeps the other)
void useServer();  // Conflict, before boot: the server's card replaces this one (backed up first)
// (an unreachable server is asked again by itself: every 15 s in the launcher, every 60 s in play)

}  // namespace rt::savesync
