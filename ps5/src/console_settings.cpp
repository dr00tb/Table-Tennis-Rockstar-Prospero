// Console settings - see console_settings.h.

#include "console_settings.h"

#include "generated/default/tabletennis_init.h"

#include <array>
#include <atomic>
#include <cfloat>
#include <cstring>
#include <fstream>
#include <iterator>
#include <mutex>
#include <string>
#include <vector>

#include <imgui.h>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/system/kernel_state.h>

#include "../../project/src/button_prompts.h"
#include "../../project/src/settings_store.h"

namespace tabletennis::console_settings {
namespace {

// A setting, the runtime flags it stands for, and its choices. `flags` lists
// the flags each choice sets, in the order of `values`.
struct Row {
  const char* key;
  const char* label;
  const char* help;
  std::vector<const char*> values;
  std::vector<const char*> labels;
  int selected;
  bool restart;
};

std::vector<Row> DefaultRows() {
  return {
      {"resolution", "3D RESOLUTION",
       // 3840x2160 needs resolve_to_texture (set in main.cpp): without it a
       // match costs about 20 ms of GPU time a frame on a PS5 and plays in
       // slow motion; with it, about 8.5 ms.
       "The size the game is drawn at before it is scaled to the screen. Higher is sharper. "
       "Applies after restarting the game.",
       {"720p", "1440p", "4k"},
       {"1280 X 720 (ORIGINAL)", "2560 X 1440", "3840 X 2160"},
       0, true},
      {"aa", "ANTI-ALIASING",
       "Smooths jagged edges in the finished picture. Applies after restarting the game.",
       {"none", "fxaa", "fxaa_extreme"},
       {"OFF", "FXAA", "FXAA EXTREME"},
       0, true},
      {"post", "SHARPENING / SCALING",
       "How the picture is brought to the screen's size. FSR is a sharper upscale for 720p and "
       "1440p; CAS sharpens at any resolution. Applies after restarting the game.",
       {"bilinear", "cas", "fsr"},
       {"BILINEAR", "CAS", "FSR"},
       0, true},
      {"button_prompts", "BUTTON ICONS",
       "The symbols shown in menus and tutorials. Changes apply immediately.",
       {"playstation", "xbox"},
       {"PLAYSTATION", "XBOX"},
       0, false},
      {"intro_skip", "SKIP INTRO WITH ANY BUTTON",
       "A controller button during the startup movies goes straight to the main menu.",
       {"true", "false"},
       {"ON", "OFF"},
       0, false},
      // The game steps 1/refresh s per frame (shShell::Init takes its frame
      // rate from XGetVideoMode), so this sets the refresh rate the runtime
      // reports, and the host pacer (game_hooks.cpp) releases frames at the
      // same rate. A frame that misses 1/120 s plays slower than real time,
      // as one that misses 1/60 s does at 60.
      {"framerate", "FRAME RATE",
       "120 runs the game at 120 frames per second, at normal speed. It needs a display that "
       "accepts 120 Hz and 120 Hz output on in the PS5's screen settings; without one the game "
       "stays at 60. Holding 120 needs a lower 3D resolution than 3840 X 2160. Applies after "
       "restarting the game.",
       {"60", "120"},
       {"60 (ORIGINAL)", "120"},
       0, true},
  };
}

std::filesystem::path settings_path;
std::mutex mutex;  // open_callback, pads
std::function<void()> open_callback;
std::atomic<bool> open{false};
std::atomic<uint16_t> pressed{0}, held{0};
struct PadState {
  uint16_t last = 0, ignore = 0;
  bool drain = false;
};
std::array<PadState, 4> pads{};

constexpr uint16_t kUp = 1, kDown = 2, kLeft = 4, kRight = 8, kA = 0x1000, kB = 0x2000;

uint16_t Buttons(const PadSample& p) {
  uint16_t b = p.buttons;
  if (p.thumb_ly > 16000) b |= kUp;
  if (p.thumb_ly < -16000) b |= kDown;
  if (p.thumb_lx < -16000) b |= kLeft;
  if (p.thumb_lx > 16000) b |= kRight;
  return b;
}

std::string ReadFile() {
  std::ifstream file(settings_path, std::ios::binary);
  if (!file) return {};
  return {std::istreambuf_iterator<char>(file), {}};
}

// A flag from the file, unless rex_args.txt (the command line) set it.
void SetFlag(const char* name, const std::string& value) {
  if (rex::cvar::GetFlagSource(name) >= rex::cvar::Source::kCommandLine) return;
  if (!rex::cvar::SetFlagByName(name, value)) {
    // Not expected on the console, where every flag exists from the start.
    // (A Linux test host loads the GPU code, and its flags, later.)
    REXLOG_WARN("Console settings: flag {}={} was not accepted", name, value);
  }
}

void Apply(const std::string& key, const std::string& value) {
  if (key == "resolution") {
    const char* scale = value == "4k" ? "3" : value == "1440p" ? "2" : "1";
    SetFlag("resolution_scale", scale);
    SetFlag("draw_resolution_scale_x", scale);
    SetFlag("draw_resolution_scale_y", scale);
  } else if (key == "aa") {
    SetFlag("swap_post_effect", value);
  } else if (key == "post") {
    SetFlag("present_effect", value);
  } else if (key == "button_prompts" || key == "intro_skip") {
    SetFlag(key.c_str(), value);
  } else if (key == "framerate") {
    SetFlag("video_mode_refresh_rate", value == "120" ? "120" : "60");
  }
}

void RequestOpen() {
  std::function<void()> callback;
  {
    std::lock_guard lock(mutex);
    if (!open_callback || open.exchange(true)) return;
    callback = open_callback;
    pressed.store(0);
    held.store(0);
    // Whatever is held now chose the menu entry; it must not act on the page.
    for (auto& p : pads) {
      p.ignore = p.last;
      p.drain = true;
    }
  }
  REXLOG_INFO("Tabletennis: PS5 OPTIONS opened");
  callback();
}

// The flag the patched menus set; the name is not among the retail image's
// strings, so it lives in guest memory of our own. Guest menu thread only.
uint32_t FlagName(uint8_t* base) {
  static uint32_t name = 0;
  if (!name) {
    constexpr char flag[] = "GLOBAL_PC_SETTINGS";
    name = rex::system::kernel_memory()->SystemHeapAlloc(sizeof(flag));
    if (name) std::memcpy(base + name, flag, sizeof(flag));
  }
  return name;
}

}  // namespace

void Load(const std::filesystem::path& user_data_root) {
  settings_path = user_data_root / "settings.ini";
  const auto values = settings_store::Parse(ReadFile());
  for (const auto& [key, value] : values) Apply(key, value);
  if (!values.empty()) {
    REXLOG_INFO("Console settings: {} entries from {}", values.size(), settings_path.string());
  }
}

bool IsOpen() { return open.load(); }

void SetOpenCallback(std::function<void()> callback) {
  std::lock_guard lock(mutex);
  open_callback = std::move(callback);
}

void PollFrontend(PPCContext& ctx, uint8_t* base, uint32_t movie) {
  if (!movie) return;
  const auto name = FlagName(base);
  if (!name) return;
  auto call = ctx;
  call.r3.u64 = movie;
  call.r4.u64 = name;
  sub_823F9280(call, base);
  if (!call.r3.u32) return;
  const auto slot = call.r3.u32;
  call = ctx;
  call.r3.u64 = slot;
  sub_823FA5C8(call, base);
  if (call.r3.s32 <= 0) return;
  // Clear the flag so one choice opens the page once.
  call = ctx;
  call.r3.u64 = movie;
  call.r4.u64 = name;
  sub_823F9318(call, base);
  if (call.r3.u32) {
    REX_STORE_U32(call.r3.u32, 0);
    REX_STORE_U32(call.r3.u32 + 4, 3);
  }
  RequestOpen();
}

void PollPause(PPCContext& ctx, uint8_t* base, uint32_t pause) {
  if (!pause) return;
  const auto name = FlagName(base);
  if (!name) return;
  auto call = ctx;
  call.r3.u64 = pause;
  call.r4.u64 = name;
  sub_823246E8(call, base);
  if (call.r3.u32 & 255) RequestOpen();
}

bool FilterInput(uint32_t user, PadSample& pad) {
  if (user >= pads.size()) return false;
  std::lock_guard lock(mutex);
  auto& p = pads[user];
  const auto b = Buttons(pad);
  if (open.load()) {
    p.ignore &= b;
    const auto usable = uint16_t(b & ~p.ignore);
    pressed.fetch_or(usable & ~p.last);
    p.last = usable;
    uint16_t h = 0;
    for (const auto& other : pads) h |= other.last;
    held.store(h);
    pad = {};
    return true;
  }
  p.last = b;
  if (p.drain) {
    // After closing: nothing reaches the game until everything is released,
    // or the button that closed the page would also go back a menu.
    if (!b && pad.left_trigger < 30 && pad.right_trigger < 30) p.drain = false;
    pad = {};
    return true;
  }
  return false;
}

struct SettingsPage::State {
  std::vector<Row> rows = DefaultRows();
  int row = 0;
  uint16_t repeat_direction = 0;
  double repeat_at = 0;
  std::string error;
};

SettingsPage::SettingsPage(rex::ui::ImGuiDrawer* drawer)
    : ImGuiDialog(drawer), state_(std::make_unique<State>()) {
  auto values = settings_store::Parse(ReadFile());
  for (auto& row : state_->rows) {
    std::string saved = values[row.key];
    for (size_t i = 0; i < row.values.size(); ++i) {
      if (saved == row.values[i]) row.selected = int(i);
    }
  }
  // Settings that may have been given in rex_args.txt show what is in effect.
  // Looked up by key: fixed indexes went stale when a row was added above them.
  auto row = [this](const char* key) -> Row& {
    for (auto& r : state_->rows) {
      if (std::strcmp(r.key, key) == 0) return r;
    }
    return state_->rows.front();  // not reached: every key below is in DefaultRows
  };
  row("button_prompts").selected = prompts::PlayStation() ? 0 : 1;
  row("intro_skip").selected = rex::cvar::GetFlagByName("intro_skip") == "false" ? 1 : 0;
}

SettingsPage::~SettingsPage() {
  open.store(false);
  REXLOG_INFO("Tabletennis: PS5 OPTIONS closed");
}

void SettingsPage::Change(int delta) {
  auto& row = state_->rows[state_->row];
  const int count = int(row.values.size());
  row.selected = (row.selected + delta + count) % count;
  const std::string value = row.values[row.selected];
  if (std::strcmp(row.key, "button_prompts") == 0) {
    prompts::SetSetting(value);
  } else if (std::strcmp(row.key, "intro_skip") == 0) {
    rex::cvar::SetFlagByName("intro_skip", value);
  }
}

bool SettingsPage::Save() {
  settings_store::Values updates;
  for (const auto& row : state_->rows) updates[row.key] = row.values[row.selected];
  const std::string text = settings_store::Merge(ReadFile(), updates);
  auto temporary = settings_path;
  temporary += ".tmp";
  std::error_code ec;
  std::filesystem::create_directories(settings_path.parent_path(), ec);
  {
    std::ofstream file(temporary, std::ios::binary | std::ios::trunc);
    file.write(text.data(), std::streamsize(text.size()));
    file.close();
    if (!file) {
      state_->error = "Could not write " + temporary.string();
      REXLOG_ERROR("Console settings: {}", state_->error);
      return false;
    }
  }
  std::filesystem::rename(temporary, settings_path, ec);
  if (ec) {
    state_->error = "Could not replace " + settings_path.string() + ": " + ec.message();
    REXLOG_ERROR("Console settings: {}", state_->error);
    return false;
  }
  REXLOG_INFO("Console settings: saved to {}", settings_path.string());
  return true;
}

void SettingsPage::OnDraw(ImGuiIO& io) {
  uint16_t b = pressed.exchange(0);
  const auto h = uint16_t(held.load() & 15);
  if (!h) {
    state_->repeat_direction = 0;
  } else if (h != state_->repeat_direction) {
    state_->repeat_direction = h;
    state_->repeat_at = ImGui::GetTime() + .4;
  } else if (ImGui::GetTime() > state_->repeat_at) {
    b |= h;
    state_->repeat_at = ImGui::GetTime() + .13;
  }
  const int rows = int(state_->rows.size());
  if (b & kUp) state_->row = (state_->row + rows - 1) % rows;
  if (b & kDown) state_->row = (state_->row + 1) % rows;
  if (b & kLeft) Change(-1);
  if (b & (kRight | kA)) Change(1);
  if ((b & kB) && Save()) {
    Close();
    return;
  }

  // Laid out for 1280x720 and scaled; the page is 920 wide, centred.
  const float s = io.DisplaySize.y / 720.f, w = io.DisplaySize.x;
  const float x = (w - 920 * s) / 2, y = 75 * s, r = x + 920 * s;
  auto* dl = ImGui::GetForegroundDrawList();
  ImFont* font = ImGui::GetFont();
  auto text = [&](float px, float xx, float yy, ImU32 color, const char* value) {
    dl->AddText(font, px, {xx, yy}, color, value);
  };
  dl->AddRectFilled({0, 0}, io.DisplaySize, IM_COL32(0, 0, 0, 100));
  dl->AddRectFilled({x, y}, {r, y + 65 * s}, IM_COL32(30, 56, 75, 255));
  dl->AddRectFilled({x, y + 70 * s}, {r, y + 530 * s}, IM_COL32(12, 13, 16, 215));
  text(36 * s, x + 28 * s, y + 14 * s, IM_COL32(255, 209, 0, 255), "PS5 OPTIONS");
  for (int i = 0; i < rows; ++i) {
    const auto& row = state_->rows[i];
    const float yy = y + 90 * s + float(i) * 46 * s;
    const bool selected = i == state_->row;
    if (selected) {
      dl->AddRectFilled({x + 20 * s, yy - 7 * s}, {r - 20 * s, yy + 33 * s}, IM_COL32(75, 78, 82, 155));
    }
    const auto color = selected ? IM_COL32(255, 209, 0, 255) : IM_COL32(205, 207, 211, 255);
    text(24 * s, x + 28 * s, yy, color, row.label);
    const std::string label = std::string(selected ? "<  " : "") + row.labels[row.selected] +
                              (row.restart ? " *" : "") + (selected ? "  >" : "");
    const auto size = font->CalcTextSizeA(24 * s, FLT_MAX, 0, label.c_str());
    text(24 * s, r - 28 * s - size.x, yy, color, label.c_str());
  }
  dl->AddText(font, 20 * s, {x + 28 * s, y + 400 * s}, IM_COL32(220, 220, 220, 255),
              state_->rows[state_->row].help, nullptr, 864 * s);
  text(18 * s, x + 28 * s, y + 500 * s, IM_COL32(190, 190, 190, 255),
       "* AFTER RESTARTING THE GAME");

  dl->AddRectFilled({x, y + 535 * s}, {r, y + 583 * s}, IM_COL32(205, 208, 210, 255));
  const auto ink = IM_COL32(20, 22, 25, 255);
  prompts::DrawButtonLabel(dl, {x + 24 * s, y + 559 * s}, 21 * s, ink, "D-PAD: SELECT / CHANGE", font);
  auto action = [&](float xx, const char* letter, const char* label, ImU32 color) {
    const ImVec2 center{xx, y + 559 * s};
    prompts::DrawButton(dl, center, 13 * s, color, letter, font, 1.f);
    prompts::DrawButtonLabel(dl, {xx + 21 * s, center.y}, 21 * s, ink, label, font);
  };
  action(x + 415 * s, "A", "CHANGE", IM_COL32(90, 186, 40, 255));
  action(x + 640 * s, "B", "SAVE & BACK", IM_COL32(210, 44, 44, 255));
  if (!state_->error.empty()) {
    text(18 * s, x + 12 * s, y + 592 * s, IM_COL32(255, 130, 110, 255), state_->error.c_str());
  }
}

}  // namespace tabletennis::console_settings

// The pause menu's update function: look for the settings entry first, then
// run the original. (Generated functions are weak; this definition wins.)
extern "C" void __imp__sub_823132F0(PPCContext& ctx, uint8_t* base);
extern "C" void sub_823132F0(PPCContext& ctx, uint8_t* base) {
  tabletennis::console_settings::PollPause(ctx, base, ctx.r3.u32);
  __imp__sub_823132F0(ctx, base);
}
