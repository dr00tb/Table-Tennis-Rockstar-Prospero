// Console settings: the PS5 OPTIONS page and the file it saves to.
//
// The counterpart of the Windows host's launcher and PC SETTINGS page
// (project/src/pc_settings.cpp), which this follows: the patched menu sets a
// flag when its added OPTIONS entry is chosen, the host notices it and draws
// its own page over the game, and the controller goes to that page until it
// is closed. Settings are kept in settings.ini in the user data folder and
// applied at the next start.
#pragma once

#include <cstdint>
#include <filesystem>
#include <functional>
#include <memory>

#include <rex/ui/imgui_dialog.h>

struct PPCContext;

namespace tabletennis::console_settings {

// Reads settings.ini and applies it to the runtime's flags. Call before the
// runtime is set up; a flag given in rex_args.txt wins over the file.
void Load(const std::filesystem::path& user_data_root);

// What opens the page (the host creates a SettingsPage on its UI thread).
void SetOpenCallback(std::function<void()> callback);

// Guest menu thread: has the main menu's / the pause menu's settings entry
// been chosen?
void PollFrontend(PPCContext& ctx, uint8_t* base, uint32_t movie);
void PollPause(PPCContext& ctx, uint8_t* base, uint32_t pause);

// One controller sample on its way to the game, in host byte order. Returns
// true when the page took it, and the game must see nothing.
struct PadSample {
  uint16_t buttons;
  uint8_t left_trigger, right_trigger;
  int16_t thumb_lx, thumb_ly;
};
bool FilterInput(uint32_t user, PadSample& pad);

bool IsOpen();

class SettingsPage final : public rex::ui::ImGuiDialog {
 public:
  explicit SettingsPage(rex::ui::ImGuiDrawer* drawer);
  ~SettingsPage() override;

 private:
  void OnDraw(ImGuiIO& io) override;
  void Change(int delta);
  bool Save();
  struct State;
  std::unique_ptr<State> state_;
};

}  // namespace tabletennis::console_settings
