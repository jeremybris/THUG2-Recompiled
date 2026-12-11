#include "app/app.h"
#include "common/debug_dump.h"
#include "common/keyboard.h"
#include "common/options.h"

// what the runtime asks of the game; strings must be set, hooks may stay null
const app::GameInfo app::kGame = {
    .title = L"Tony Hawk's Underground 2",              // window and splash
    .short_title = L"THUG 2",               // message boxes
    .name = L"THUG2",                      // window classes, crash dumps, handover event
    .log = "thug2",                        // log file prefix
    .settings = "settings.toml",          // settings file beside the exe
    .splash = L"splash",                  // optional splash.png or splash.bmp beside the exe
    .missing = L"Put the game in the assets folder: its disc image (.iso), or default.xbe with its folders beside it.",
    .images = {{"default.xbe", "THUG2"}},  // each recompiled xbe and its exe, for title launches
    .options = {{"skip_intros", &game::skip_intros, nullptr}},  // game settings kept in the settings file
    .load = nullptr,                      // reads more from the settings file's toml::table
    .save = nullptr,                      // writes more into it
    .init = nullptr,                      // after the settings load, before the window and boot
    .loaded = nullptr,                    // image in memory, before its entry point runs
    .window = nullptr,                    // the game window is up
    .message = DebugMessage,  // F9 logs the guest threads
    .ui = nullptr,                        // ImGui drawing each frame
    .pad = KeyboardPad,   // keyboard as the port 0 controller
    .rumble = nullptr,                    // changes a rumble before it is set
};
