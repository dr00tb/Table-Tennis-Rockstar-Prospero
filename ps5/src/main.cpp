// Rockstar Games presents Table Tennis - PlayStation 5 host application.
//
// First-boot host: the recompiled game on the stock ReXGlue application flow,
// with console paths. The PC-only features of the Windows host (launcher
// settings, frame-time window, photo mode, updater) are not part of it.

#include "generated/default/tabletennis_init.h"

#include <filesystem>
#include <memory>

#include "../../project/src/button_prompts.h"

#include <rex/cvar.h>
#include <rex/graphics/shared_memory.h>
#include <rex/logging.h>
#include <rex/rex_app.h>

REXCVAR_DECLARE(std::string, button_prompts);

namespace {

// The package is mounted read-only at /app0; the extracted disc sits beside
// the executable. Saves, config and the shader cache go to /data.
constexpr const char* kGameDataRoot = "/app0/game";
constexpr const char* kUserDataRoot = "/data/tabletennis";

void ApplyGameFlags() {
  // The game reads through null pointers in places the console tolerated.
  rex::cvar::SetFlagByName("protect_zero", "false");
  rex::cvar::SetFlagByName("gpu_allow_invalid_fetch_constants", "true");
  // One frame limiter, not two. With guest vsync on, the game waits for the
  // emulated 60 Hz vertical blank as well as for the host limiter in
  // tabletennis::pacing::BeforeSwap, and a frame that takes slightly over
  // 16.7 ms then waits for the next blank: on hardware a match ran at about
  // 40 fps, in slow motion, because the simulation advances 1/60 s per frame.
  // Off, the blank ticks freely and only the host limiter paces the game, as
  // in the Windows build.
  rex::cvar::SetFlagByName("vsync", "false");
  // Write-watch tuning for the console, where a protection change costs about
  // 32 us whatever its size and a write fault about 57 us. Measured in a
  // match with seven settings in turn (--frame_stats --watch_experiment): the
  // engine's defaults spent 11 ms of a 24 ms frame on 340 protection changes
  // (40 fps); a 1 MiB block watched again as a whole spends 4 ms on 125 and
  // holds 60. Smaller blocks fault more, larger ones re-upload more.
  // Compile pipelines before the draw that needs them. With asynchronous
  // compilation a draw whose pipeline is not ready yet is discarded, and this
  // game has draws that happen once and that later frames build on: a match
  // opened with a turquoise block over the top third of the picture that
  // took a second to fade (reproduced in a Linux build of the same code, and
  // gone with this setting). The price is a short hitch the first time a
  // pipeline is needed.
  rex::cvar::SetFlagByName("async_shader_compilation", "false");
  rex::graphics::shared_memory_unwatch_block_log2 = 4;
  rex::graphics::shared_memory_watch_whole_block = true;
}

struct EarlyInit {
  EarlyInit() { ApplyGameFlags(); }
} g_early_init;

class TabletennisPs5App final : public rex::ReXApp {
 public:
  using rex::ReXApp::ReXApp;

  static std::unique_ptr<rex::ui::WindowedApp> Create(rex::ui::WindowedAppContext& ctx) {
    return std::unique_ptr<TabletennisPs5App>(
        new TabletennisPs5App(ctx, "tabletennis", PPCImageConfig));
  }

 protected:
  void OnConfigurePaths(rex::PathConfig& paths) override {
    ApplyGameFlags();
    if (paths.game_data_root.empty()) {
      paths.game_data_root = kGameDataRoot;
    }
    std::error_code ec;
    std::filesystem::create_directories(paths.user_data_root.empty()
                                            ? std::filesystem::path(kUserDataRoot)
                                            : paths.user_data_root,
                                        ec);
    REXLOG_INFO("Table Tennis (PS5): game data {}, user data {}", paths.game_data_root.string(),
                paths.user_data_root.string());
  }

  void OnPostSetup() override {
    // The console's controller is a DualSense: show its symbols unless told
    // otherwise (--button_prompts=xbox). "auto" cannot detect anything here.
    tabletennis::prompts::Init(runtime()->memory(), runtime()->graphics_system());
    const std::string setting = REXCVAR_GET(button_prompts);
    tabletennis::prompts::SetSetting(setting == "xbox" ? setting : "playstation");
  }

  void OnPreSetup(rex::RuntimeConfig& config) override {
    ApplyGameFlags();
    if (config.gpu_plugin.empty()) {
      config.gpu_plugin = "xenos";
    }
  }
};

}  // namespace

REX_DEFINE_APP(tabletennis, TabletennisPs5App::Create)
