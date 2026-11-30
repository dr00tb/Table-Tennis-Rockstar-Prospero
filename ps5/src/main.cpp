// Rockstar Games presents Table Tennis - PlayStation 5 host application.
//
// First-boot host: the recompiled game on the stock ReXGlue application flow,
// with console paths. The PC-only features of the Windows host (launcher
// settings, frame-time window, photo mode, updater) are not part of it.

#include "generated/default/tabletennis_init.h"

#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <filesystem>
#include <memory>
#include <thread>

#include "../../project/src/button_prompts.h"
#include "../../project/src/offline_menu_device.h"
#include "console_settings.h"
#include "intro_skip.h"
#include "pc_features.h"

#include <rex/cvar.h>
#include <rex/filesystem/vfs.h>
#include <rex/graphics/shared_memory.h>
#include <rex/input/input_system.h>
#include <rex/system/kernel_state.h>
#include <rex/logging.h>
#include <rex/platform.h>
#if REX_PLATFORM_PS5
#include <rex/platform/ps5_sce.h>
#endif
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
  // Above 720p, a finished pass is written straight into the texture the game
  // then samples, instead of through the scaled resolve buffer (three or four
  // full-screen copies, 39 times a frame in a match). Measured on a PS5 at
  // 3840x2160: 20.2 ms of GPU time a frame without, 8.4 ms with.
  rex::cvar::SetFlagByName("resolve_to_texture", "true");
#if REX_PLATFORM_PS5  // a Linux test host loads the GPU code as a plugin
  rex::graphics::shared_memory_unwatch_block_log2 = 4;
  rex::graphics::shared_memory_watch_whole_block = true;
#endif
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
    game_data_root_ = paths.game_data_root;
    // The saved choices of the PS5 OPTIONS page, before the runtime reads its flags.
    tabletennis::console_settings::Load(paths.user_data_root.empty()
                                            ? std::filesystem::path(kUserDataRoot)
                                            : paths.user_data_root);
  }

  void OnPostSetup() override {
    // The console's controller is a DualSense: show its symbols unless told
    // otherwise (--button_prompts=xbox). "auto" cannot detect anything here.
    tabletennis::prompts::Init(runtime()->memory(), runtime()->graphics_system());
    const std::string setting = REXCVAR_GET(button_prompts);
    tabletennis::prompts::SetSetting(setting == "xbox" ? setting : "playstation");

    // The game reads the controller only after its startup movies; until
    // then the intro skip asks the input system itself.
    tabletennis::intro::SetStartupPadReader([this] {
      auto* input = static_cast<rex::input::InputSystem*>(runtime()->input_system());
      rex::input::X_INPUT_STATE state{};
      if (!input || input->GetState(0, &state) != 0) return false;
      return uint16_t(state.gamepad.buttons) != 0 || state.gamepad.left_trigger > 30 ||
             state.gamepad.right_trigger > 30;
    });
    tabletennis::console_settings::SetOpenCallback([this] {
      app_context().CallInUIThreadDeferred([this] {
        if (imgui_drawer()) new tabletennis::console_settings::SettingsPage(imgui_drawer());
      });
    });
    // QUIT GAME: end the UI loop; the entry point then returns to the home screen.
    tabletennis::pc::SetQuitCallback([this] {
      app_context().RequestDeferredQuit();
      // An orderly shutdown waits for the game's threads, and they do not all
      // end by themselves. Do not leave the player on a frozen menu: after a
      // few seconds, close the title regardless.
      std::thread([] {
        std::this_thread::sleep_for(std::chrono::seconds(3));
        REXLOG_INFO("Table Tennis (PS5): shutdown did not finish; closing the title");
        std::fflush(nullptr);
#if REX_PLATFORM_PS5
        sceSystemServiceLoadExec("exit", nullptr);
#endif
        std::_Exit(0);
      }).detach();
    });
  }

  void OnShutdown() override {
    tabletennis::intro::SetStartupPadReader({});
    tabletennis::console_settings::SetOpenCallback({});
    tabletennis::pc::SetQuitCallback({});
  }

  // French, German, Spanish and Italian menus: the patched archive for the
  // chosen language is in a folder of its own (ps5/tools/patch_menu_ps5.py)
  // and is put in front of the disc's, as the Windows host does.
  void OnPostLoadXexImage() override {
    const std::string language = rex::cvar::GetFlagByName("game_language");
    if (language.empty() || language == "en") return;
    auto* vfs = runtime()->kernel_state()->file_system();
    const auto folder = game_data_root_ / "assets" / "resource" / "flash" / language;
    if (!vfs || !std::filesystem::exists(folder / "flash.rpf")) {
      REXLOG_WARN("Table Tennis (PS5): no menu archive for language {}; using the English one", language);
      return;
    }
    if (auto* root = vfs->ResolvePath("game:")) {
      auto device = std::make_unique<OfflineMenuDevice>(folder, root->device());
      if (device->Initialize() && vfs->RegisterDevice(std::move(device))) {
        vfs->UnregisterSymbolicLink("game:");
        vfs->UnregisterSymbolicLink("d:");
        vfs->RegisterSymbolicLink("game:", "\\Device\\TabletennisOfflineMenu");
        vfs->RegisterSymbolicLink("d:", "\\Device\\TabletennisOfflineMenu");
        REXLOG_INFO("Table Tennis (PS5): menu archive for {} mounted from {}", language, folder.string());
      }
    }
  }

  void OnPreSetup(rex::RuntimeConfig& config) override {
    ApplyGameFlags();
    if (config.gpu_plugin.empty()) {
      config.gpu_plugin = "xenos";
    }
  }
 private:
  std::filesystem::path game_data_root_;
};

}  // namespace

REX_DEFINE_APP(tabletennis, TabletennisPs5App::Create)
