// Player settings: settings.ini in the user folder (mods::userDir), edited in the in-game menu (F1 or the
// controller's Back/Select button, see gfx/menu.cpp). Automated runs (R2_BACKGROUND,
// R2_HEADLESS, R2_INPUT) neither read nor write the file; R2_SET="key=value;..." overrides
// any setting for them (and for the player's own runs).
#pragma once
#include <string>

namespace rt::settings {

enum class Resolution : int { Window = 0, X1, X2, X3, X4K, Count };  // internal (EFB) resolution
// settings.ini keeps the numbers of the old list: 0 4:3, 1 16:9, 2 16:10, 3 21:9, 4 32:9, 5 match
// the window, 6 48:9 (three 16:9 screens side by side)
enum class Aspect : int { R4_3 = 0, R16_9, R16_10, R21_9, R32_9, R48_9, Window, Count };
// gyro aiming (gyro.cpp): when the controller's gyro steers. Held / Paused / Toggle use gyroButton.
enum class GyroMode : int { Off = 0, Always, Held, Toggle, Paused, Count };

// The widest aspect rendered (52:9: three 16:9 screens with bezel correction, issue #43); a wider
// window gets bars at the sides. Until 2026-11-30 it was 21:9: the Battle of Hoth intro at 32:9
// stopped with "FATAL VM ERROR: Out of ARAM memory", which was the heightmap terrain's span table
// overflowing (found the next day at 21:9 in the cockpit; hle_TerrainRows).
inline constexpr float kMaxAspect = 52.f / 9.f;

// The game's button prompts (gfx/button_icons.cpp): Auto shows PlayStation symbols while port 1's
// controller is a PlayStation one, Switch letters with a Switch one and Xbox buttons otherwise;
// Xbox / PlayStation / Switch always those; GameCube the game's own. settings.ini:
// button_prompts=auto|xbox|playstation|switch|gamecube (the older xbox_buttons=1/0 reads as auto /
// gamecube).
enum class ButtonPrompts : int { Auto = 0, Xbox, PlayStation, Switch, GameCube, Count };

// How the craft's turn and pitch rate follow the control stick (input.cpp mainStickToGame):
// Smooth grows with the deflection to the power 1.5, Linear in proportion, GameCube is the game's
// own curve (half rate up to 80% of the stick, then three times as steep). settings.ini:
// stick_curve=smooth|linear|gamecube
enum class StickCurve : int { Smooth = 0, Linear, GameCube, Count };

// Sound output (audio.cpp): Auto follows the default device's channels (the system's speaker
// setup); 5.1 / 7.1 play the game's Pro Logic II surround on speakers of their own, stereo plays
// it matrix-encoded (a receiver's Pro Logic II decoder unfolds it). settings.ini:
// speakers=auto|stereo|5.1|7.1
enum class Speakers : int { Auto = 0, Stereo, Surround51, Surround71, Count };

// The game's text on the European and Japanese discs (hle_game.cpp hle_TextLoad): they are one
// build holding all seven text sets and pick one with a constant (the UK disc GSWP64 British, the
// Japanese GSWJ13 Japanese); Disc keeps it. The USA disc has English only. settings.ini:
// game_language=disc|english|british|french|german|italian|spanish|japanese
enum class GameLanguage : int { Disc = 0, English, British, French, German, Italian, Spanish, Japanese, Count };

struct Settings {
    // start: the launcher (the settings menu before the game boots, gfx/menu.cpp) or straight
    // into the game. On until the player turns it off; --launcher / R2_LAUNCHER=1 show it anyway.
    bool launcher = true;
    // At start, ask GitHub whether a newer release is out (update.cpp); the menu offers it.
    bool checkUpdates = true;
    // Discord Rich Presence (discord.cpp): the player's Discord profile shows the mission and what
    // they are doing in it, through the Discord app on this computer. Off: nothing goes to Discord.
    bool discordPresence = true;
    // The game disc image chosen in the launcher (its disc page): used at every start unless
    // --disc gives another; empty or unusable: found next to the program, else asked for.
    std::string discPath;
    // display
    bool fullscreen = false;
    // Fullscreen for this session only, not saved: started from RecompLauncher's Big Picture mode
    // (RECOMPLAUNCHER_MODE=bigpicture) with the setting off. F11 or the menu's Fullscreen row ends it
    // (and saves the player's choice). fullscreenNow() is what the window does.
    bool fullscreenSession = false;
    Resolution resolution = Resolution::Window;
    Aspect aspect = Aspect::R4_3;
    bool hudEdges = true;  // widescreen: the flight HUD at the screen edges
    bool tileMenus = true;  // widescreen: menu backgrounds continue into the sides
    bool cinemaBars = false;  // widescreen: letterboxed cinematics keep their 2.1:1 frame with bars (gfx/menu.cpp)
    // The game's own dither: a screen-space texture blended over every frame, sized for 640x480;
    // above that it shows as a coarse grid (the Hoth sky). Off like Dolphin's "Disable Dithering" code.
    bool gameDither = false;
    int fps = 60;  // 60, 90, 120 or 144: the emulated retrace rate
    // V-Sync: frames are shown in step with the display's refresh (WebGPU's FIFO present mode).
    // Off: the newest frame is shown at the next refresh without waiting (mailbox; no tearing in
    // a window or borderless fullscreen), as before. The game paces itself on its emulated retrace
    // either way; with V-Sync on a frame rate above the display's refresh waits for it.
    bool vsync = false;
    bool showFps = false;
    // Multisample anti-aliasing: 1 (off) or 4 samples (WebGPU allows no other count); Aurora sets
    // it up when it starts, so a change applies from the next start
    int msaa = 1;
    // Anisotropic filtering forced on mipmapped, filtered textures: 1 (off: the game's own), 2, 4,
    // 8 or 16 (Aurora patch 0030; applies at once)
    int anisotropy = 1;
    // While a shader compiles, a generic one (Aurora's ubershader) draws the object instead of it
    // being skipped (Dolphin's hybrid ubershaders). Without it a shader never seen before on this
    // PC skips its objects for a few frames: flicker all through a first playthrough (issue #7).
    // On by default (since 1.2): its pipelines take ~20 s to compile once (8 workers here), then
    // load from the cache in under a second. Off on a Steam Deck's first start (slower to compile
    // there) and in automated runs (their shader cache stays as it was).
    bool ubershaders = true;
    // Every shader in the cache compiled before the game starts ("PREPARING SHADERS",
    // gx_bridge.cpp precompileShaders). Off: the game starts at once and they compile while it
    // runs (objects whose shader is not ready yet are skipped for a few frames: pop-in).
    bool precompileShaders = true;
    // SteamOS: the CPU governor "performance" while the game runs, the one found at start again
    // when it quits (cpu_speed.cpp; a Steam Deck otherwise held the cores at 2.4 GHz)
    bool fullCpuSpeed = true;
    // audio
    int volume = 100;            // master volume, 0..100 (output gain (volume/100)^2)
    bool backgroundAudio = true;  // keep playing while the window is in the background
    Speakers speakers = Speakers::Auto;
    // game
    GameLanguage gameLanguage = GameLanguage::Disc;  // European / Japanese discs: the text (next start)
    bool skipLogos = false;      // boot straight past the legal screen, intro and logos
    bool skipCutscenes = false;  // B (or Start) skips the opening crawl and in-game cutscenes
    // the results screen's mission time (and the medal) without the time cutscenes took - the game's
    // own clock runs through them (hle_game.cpp hle_MissionResults; issue #64)
    bool missionTimeNoCutscenes = false;
    // Disc reads at 200 MB/s instead of the drive's 3 MB/s (Dolphin's "Speed up Disc Transfer
    // Rate"): the hangar + Battle of Hoth load read ~50 MiB, ~16 s of it waiting on the drive.
    // Automated runs default to the drive's speed (their input scripts are timed for it).
    bool fastDisc = true;
    // cheats
    bool invincible = false;
    bool infiniteLives = false;
    bool infiniteAmmo = false;  // secondary weapons: torpedoes, bombs, missiles
    bool perfectStats = false;  // mission results: 0:01, every enemy, 100%, nothing lost (hle_game.cpp)
    bool allCraft = false;      // every craft a mission allows in its hangar (passcodes and medals; hle_game.cpp)
    // RetroAchievements (achievements.cpp): softcore only. The account's name and its login token
    // (from logging in with the password in the menu, or Dolphin's RetroAchievements.ini); the
    // password itself is never stored.
    bool achievements = false;
    std::string raUser, raToken;
    bool raNotifications = true;  // pop-ups for unlocks, leaderboards, the game's progress
    bool raEncore = false;        // achievements already unlocked can trigger (and pop up) again
    // mods
    bool customTextures = true;  // texture packs in the textures folder (Dolphin's format; mods.cpp)
    bool prefetchTextures = true;  // the packs loaded into memory up front (Dolphin's prefetch)
    // A folder anywhere (picked in the MODS page's folder browser) whose texture packs load too,
    // besides Red Two's own textures folder: e.g. a pack unpacked in ~/Downloads. Empty: none.
    std::string texturesFolder;
    // controls
    ButtonPrompts buttonPrompts = ButtonPrompts::Auto;  // the game's on-screen button prompts (gfx/button_icons.cpp)
    // Controller sticks (input.cpp shapeStick): a round deadzone in % of the stick's travel that
    // the output rescales from (both sticks), and the control stick's sensitivity in % (output =
    // input x sensitivity, clamped: above 100 full deflection comes sooner, below it never does)
    int stickDeadzone = 15;      // 0..50 (the control stick; the C-stick has its own)
    int cStickDeadzone = 15;     // 0..50
    int cStickSensitivity = 100;  // 25..200
    // The triggers' clicks (full boost / full brake) on LB / RB, the triggers analog only, Z from
    // RB to the right stick click (input.cpp placeClicks: the controllers' bindings)
    bool bumperClicks = false;
    // The half-press bindings (Controls > L / R TRIGGER HALF, issue #83: Tatooine Training's brake
    // lesson wants the trigger squeezed gently, which a key could not): percent of the trigger's
    // analog range up to the click that they give the game (kTriggerHalfMin-kTriggerHalfMax)
    int triggerHalf = 50;
    bool invertY = false;  // in flight: stick up climbs (issue #59)
    // A GameCube controller in Red Two's menus: B (its left face button) goes back and X (the right
    // one) clears, as GameCube menus do; off, they work by position like other controllers' B / X
    bool gcMenuBBack = false;
    int stickSensitivity = 100;  // 25..200
    StickCurve stickCurve = StickCurve::GameCube;  // the game's own response (the user's call, 2026-11-25)
    // Gyro aiming (gyro.cpp): turning and tilting the controller (the Steam Deck itself, a
    // DualSense, a Switch Pro Controller) steers the craft in flight, on top of the stick. The
    // button is an SDL gamepad button name (misc3 is the Deck's left stick touch; "touch" a finger
    // on a touchpad); on a controller without it the gyro uses the first of misc3, touch and
    // leftstick it has. Sensitivities are percent (100: the craft turns as far as the controller).
    GyroMode gyroMode = GyroMode::Off;
    std::string gyroButton = "misc3";
    int gyroSpeedX = 100, gyroSpeedY = 100;
    bool gyroInvertY = false;
    // Mouse aiming (gyro.cpp): in flight the pointer is locked to the window and moving the mouse
    // turns the craft (as far as the mouse moved, at mouseSpeed percent), the left button fires
    // (A) and the right one the secondary weapon (B). Off in menus, cutscenes and the pause screen.
    bool mouseAim = false;
    int mouseSpeed = 100;      // percent (kGyroSpeedMin-kGyroSpeedMax)
    bool mouseInvertY = false;  // off: mouse up = nose up
    // What the mouse's buttons press while mouse aiming steers (issue #81), by kMouseButtonNames:
    // a GameCube control's name from kMouseTargets ("" none)
    std::string mouseButtons[5] = {"a", "b", "", "", ""};
    // save states (savestate.cpp): the slot the hotkeys use, and the hotkeys (hotkeys.cpp), each a
    // combination held together: controller buttons by SDL name, keys by SDL key name, " + "
    // between them; empty = none
    int stateSlot = 1;
    std::string hotkeyPad[6] = {"back + rightshoulder", "back + leftshoulder", "back + dpright", "back + dpleft", "back + dpup",
                                "leftstick"};
    std::string hotkeyKeys[6] = {"F5", "F8", "F7", "F6", "F9", "C"};
};
// hotkey actions (the index into hotkeyPad / hotkeyKeys)
// (HkToggleTextures: texture packs hidden / shown at once, mods.cpp toggleTexturesShown;
// HkCommentary: the audio commentary paused / resumed, hle_game.cpp)
enum HotkeyAction : int { HkSaveState = 0, HkLoadState, HkNextSlot, HkPrevSlot, HkToggleTextures, HkCommentary, HkCount };
const char* hotkeyDefault(int action, bool pad);

Settings& get();
void load();  // once at startup, before anything reads the settings
bool save();  // after a change in the menu (no-op for automated runs); false: the file could not be written
inline bool fullscreenNow() { return get().fullscreen || get().fullscreenSession; }
std::string summary();  // every setting on one line (the session log)

const char* resolutionName(Resolution r);
const char* aspectName(Aspect a);
const char* buttonPromptsName(ButtonPrompts p);  // as settings.ini writes it
const char* gyroModeName(GyroMode m);
const char* speakersName(Speakers s);  // as settings.ini writes it
const char* gameLanguageName(GameLanguage l);  // as settings.ini writes it
const char* stickCurveName(StickCurve c);  // as settings.ini writes it
inline constexpr int kGyroSpeedMin = 10, kGyroSpeedMax = 400;
inline constexpr int kTriggerHalfMin = 10, kTriggerHalfMax = 90;
// the mouse buttons settings.ini names (mouse_<name>), in mouseButtons' order: SDL's left, right,
// middle, X1 (back) and X2 (forward)
inline constexpr const char* kMouseButtonNames[5] = {"left", "right", "middle", "back", "forward"};
// what a mouse button can press, by its name in settings.ini, and its label in the menu ("" none)
struct MouseTarget {
    const char* name;
    const char* label;
};
inline constexpr MouseTarget kMouseTargets[] = {
    {"", "NOTHING"},   {"a", "A"},         {"b", "B"},           {"x", "X"},           {"y", "Y"},
    {"z", "Z"},        {"l", "L"},         {"r", "R"},           {"lhalf", "L HALF"},  {"rhalf", "R HALF"},
    {"start", "START"}, {"up", "D-PAD UP"}, {"down", "D-PAD DOWN"}, {"left", "D-PAD LEFT"}, {"right", "D-PAD RIGHT"},
};
float resolutionScale(Resolution r);  // Aurora frame buffer scale; 0 = the window's own size
float aspectValue(Aspect a);          // width / height (4:3 = the game's own); -1 = the window's
inline constexpr int kFpsChoices[] = {60, 90, 120, 144};

}  // namespace rt::settings
