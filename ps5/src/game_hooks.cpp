// Rockstar Games presents Table Tennis - PlayStation 5 game hooks.
//
// The implementations behind the edits project/tools/native_edits.json makes
// to the generated game code. The intro skip follows the Windows host's
// (project/src/intro_skip.cpp) without its PC-only overlays; the offline
// sign-in answers follow project/src/main.cpp.

#include "generated/default/tabletennis_init.h"

#include <algorithm>
#include <array>
#include <atomic>
#include <chrono>
#include <cstring>
#include <functional>
#include <mutex>
#include <thread>

#include <rex/cvar.h>
#include <rex/logging.h>
#include <rex/graphics/shared_memory.h>
#include <rex/memory/utils.h>
#include <rex/platform.h>
#include <rex/ui/flags.h>  // video_mode_refresh_rate

#include "../../project/src/game_language.h"
#include "console_settings.h"
#include "frame_pacer.h"
#include "intro_skip.h"
#include "pc_features.h"
#include "system_link.h"

REXCVAR_DEFINE_STRING(game_language, "en", "UI",
                      "Original game language: en, fr, de, es, it (restart required)")
    .allowed({"en", "fr", "de", "es", "it"});
REXCVAR_DEFINE_BOOL(watch_experiment, false, "Video",
                    "With frame_stats: try a different write-watch setting in each report window");
REXCVAR_DEFINE_BOOL(frame_stats, false, "Video",
                    "Log the game's frame rate and what limits it every five seconds");
REXCVAR_DEFINE_BOOL(intro_skip, true, "UI",
                    "A controller button during the startup movies continues to the main menu");

// --- Kernel import replacements -------------------------------------------

// The native edit to tabletennis_pch.h points these imports at the hooks.
#undef __imp__VdSwap
#undef __imp__XamUserGetXUID
extern "C" REX_FUNC(__imp__VdSwap);
extern "C" REX_FUNC(__imp__XamUserGetXUID);

#if REX_PLATFORM_PS5
extern "C" int sceSystemServiceHideSplashScreen(void);
#endif

extern "C" void Tabletennis_VdSwap_Hook(PPCContext& ctx, uint8_t* base) {
  // Pacing happens earlier, at the start of the swap (pacing::BeforeSwap).
  tabletennis::intro::PollStartupPad();
  __imp__VdSwap(ctx, base);
#if REX_PLATFORM_PS5
  // The console keeps the start-up splash (sce_sys/pic0.dds) over the title's
  // picture until the title says it is ready: do that once the game has
  // presented a few frames of its own.
  static int frames_until_splash_hidden = 4;
  if (frames_until_splash_hidden > 0 && --frames_until_splash_hidden == 0) {
    sceSystemServiceHideSplashScreen();
  }
#endif
}
extern "C" void __imp__Tabletennis_VdSwap_Hook(PPCContext& ctx, uint8_t* base) {
  Tabletennis_VdSwap_Hook(ctx, base);
}

extern "C" void Tabletennis_XamUserGetXUID_Hook(PPCContext& ctx, uint8_t* base) {
  __imp__XamUserGetXUID(ctx, base);
}

// The stock runtime's XGetLanguage always answers English.
extern "C" void Tabletennis_XGetLanguage_Hook(PPCContext& ctx, uint8_t*) {
  ctx.r3.u64 = tabletennis::language::XboxId(rex::cvar::GetFlagByName("game_language"));
}
extern "C" void __imp__Tabletennis_XGetLanguage_Hook(PPCContext& ctx, uint8_t* base) {
  Tabletennis_XGetLanguage_Hook(ctx, base);
}

// User 0 is signed in locally (profiles and tournaments), not to Xbox LIVE.
extern "C" void Tabletennis_XamUserGetSigninState_Hook(PPCContext& ctx, uint8_t*) {
  ctx.r3.u64 = ctx.r3.u32 == 0 ? 1 : 0;
}
extern "C" void __imp__Tabletennis_XamUserGetSigninState_Hook(PPCContext& ctx, uint8_t* base) {
  Tabletennis_XamUserGetSigninState_Hook(ctx, base);
}

// No Xbox LIVE privileges: the game disables its online menu entry itself.
extern "C" void Tabletennis_XamUserCheckPrivilege_Hook(PPCContext& ctx, uint8_t* base) {
  uint32_t result_ptr = ctx.r5.u32;
  if (result_ptr != 0) {
    REX_STORE_U32(result_ptr, 0);
  }
  ctx.r3.u64 = 0;
}
extern "C" void __imp__Tabletennis_XamUserCheckPrivilege_Hook(PPCContext& ctx, uint8_t* base) {
  Tabletennis_XamUserCheckPrivilege_Hook(ctx, base);
}

// The sign-in interface would never return.
extern "C" void Tabletennis_XamShowSigninUI_Hook(PPCContext& ctx, uint8_t*) {
  REXLOG_INFO("Tabletennis: blocked XamShowSigninUI (no Xbox LIVE in this port)");
  ctx.r3.u64 = 1223;  // ERROR_CANCELLED
}
extern "C" void __imp__Tabletennis_XamShowSigninUI_Hook(PPCContext& ctx, uint8_t* base) {
  Tabletennis_XamShowSigninUI_Hook(ctx, base);
}

// --- Frame pacing ----------------------------------------------------------

namespace tabletennis::pacing {

namespace {

// The game advances one fixed step per frame, and the step is
// 1 / round(XGetVideoMode().RefreshRate): shShell::Init (sub_82228F30) stores
// the rounded refresh rate as the game's frame rate, and the match world
// (sub_823D6650, sub_8227E660) puts the RAGE timer in fixed-step mode at that
// rate. The runtime answers XGetVideoMode from video_mode_refresh_rate, so
// releasing frames at that same rate is what keeps the game at real speed:
// 60 by default, 120 when PS5 OPTIONS chooses it. Read every frame, because
// the display code may lower the flag to 60 when the screen has no 120 Hz
// mode; the clamp and rounding are the kernel's and the game's
// (xboxkrnl_video.cpp GetConfiguredVideoModeRefreshRate, shShell::Init).
std::chrono::nanoseconds FrameInterval() {
  const double hz = std::clamp(REXCVAR_GET(video_mode_refresh_rate), 24.0, 240.0);
  const auto rate = static_cast<int64_t>(hz + 0.5);
  return std::chrono::nanoseconds(1'000'000'000LL / rate);
}

}  // namespace

void BeforeSwap() {
  using clock = std::chrono::steady_clock;
  const auto frame = FrameInterval();
  // Only the render thread calls this.
  static clock::time_point deadline = clock::now();
  static auto logged_frame = std::chrono::nanoseconds(0);
  const auto now = clock::now();
  if (frame != logged_frame) {
    logged_frame = frame;
    REXLOG_INFO("Frame pacing: {:.0f} frames per second",
                1e9 / static_cast<double>(frame.count()));
  }

  // Optional report: frames per second, how much of each frame the game used
  // before asking to swap (above 16.7 ms it cannot hold 60, above 8.3 ms it
  // cannot hold 120), and the memory protection work the GPU emulation caused.
  static clock::time_point window_start = now;
  static clock::time_point last_return = now;
  static uint32_t frames = 0;
  static uint32_t late_frames = 0;
  static std::chrono::nanoseconds work{0};
  static std::chrono::nanoseconds worst_work{0};
#if REX_PLATFORM_PS5  // the Linux test host turns it on with --gpu_slow_frames
  // The command processor's slow-frame report goes with these statistics.
  rex::graphics::gpu_slow_frame_report.store(REXCVAR_GET(frame_stats), std::memory_order_relaxed);
#endif
  if (REXCVAR_GET(frame_stats)) {
    const auto frame_work = now - last_return;
    work += frame_work;
    worst_work = std::max<std::chrono::nanoseconds>(worst_work, frame_work);
    if (frame_work > std::chrono::milliseconds(50)) {
      // Its own line, for the time of day: a stall that comes at a fixed
      // period points at a timer.
      REXLOG_INFO("Frame stall: {:.1f} ms",
                  std::chrono::duration<double, std::milli>(frame_work).count());
    }
    ++frames;
    if (now - window_start >= std::chrono::seconds(5)) {
      const double seconds = std::chrono::duration<double>(now - window_start).count();
      uint64_t protects = 0;
      uint64_t faults = 0;
      uint64_t protect_ns = 0;
#if REX_PLATFORM_PS5  // the same sources also build as a Linux test host
      rex::memory::Ps5ConsumeProtectionStats(protects, faults);
      protect_ns = rex::memory::Ps5ConsumeProtectionNanoseconds();
#endif
#if REX_PLATFORM_PS5
      // Starts from the first entry on the first switch; the window before
      // that ran with the host's own setting.
      static size_t setting = std::size_t(-1);
      struct WatchSetting {
        uint32_t block_log2;
        bool whole_block;
      };
      static constexpr WatchSetting kSettings[] = {{6, false}, {0, false}, {2, false}, {4, false},
                                                   {2, true},  {4, true},  {6, true}};
      REXLOG_INFO("Frame stats setting: unwatch block 2^{} pages, watch whole block {}",
                  rex::graphics::shared_memory_unwatch_block_log2.load(),
                  rex::graphics::shared_memory_watch_whole_block.load());
      if (REXCVAR_GET(watch_experiment)) {
        setting = (setting + 1) % std::size(kSettings);  // size_t(-1) + 1 == 0
        rex::graphics::shared_memory_unwatch_block_log2 = kSettings[setting].block_log2;
        rex::graphics::shared_memory_watch_whole_block = kSettings[setting].whole_block;
      }
#endif
      REXLOG_INFO(
          "Frame stats: {:.1f} fps, work avg {:.1f} ms / worst {:.1f} ms, {} of {} frames late, "
          "{:.0f} protection changes ({:.2f} ms) and {:.0f} access faults per frame",
          frames / seconds, std::chrono::duration<double, std::milli>(work).count() / frames,
          std::chrono::duration<double, std::milli>(worst_work).count(), late_frames, frames,
          double(protects) / frames,
          double(protect_ns) / 1e6 / frames,
          double(faults) / frames);
#if REX_PLATFORM_PS5
      // Write-watch hashing (write_watch_hash), only when it has done something:
      // pages compared instead of watched at frame starts and at requests, how
      // many were found changed (each one a write fault and protection changes
      // before), and the frame-start comparison time.
      {
        rex::graphics::SharedMemoryHashStats& hash = rex::graphics::shared_memory_hash_stats;
        const uint32_t hashed = hash.hashed_pages.load(std::memory_order_relaxed);
        const uint64_t checked = hash.checked.exchange(0, std::memory_order_relaxed);
        const uint64_t changed = hash.changed.exchange(0, std::memory_order_relaxed);
        const uint64_t check_ns = hash.check_ns.exchange(0, std::memory_order_relaxed);
        const uint64_t not_valid = hash.not_valid.exchange(0, std::memory_order_relaxed);
        const uint64_t uploaded = hash.uploaded.exchange(0, std::memory_order_relaxed);
        const uint64_t promoted = hash.promoted.exchange(0, std::memory_order_relaxed);
        const uint64_t demoted_unchanged = hash.demoted_unchanged.exchange(0, std::memory_order_relaxed);
        const uint64_t demoted_gpu_written =
            hash.demoted_gpu_written.exchange(0, std::memory_order_relaxed);
        const uint64_t hot_gpu_written = hash.hot_gpu_written.exchange(0, std::memory_order_relaxed);
        const uint64_t request_checks = hash.request_checks.exchange(0, std::memory_order_relaxed);
        const uint64_t request_changed = hash.request_changed.exchange(0, std::memory_order_relaxed);
        const uint64_t request_ns = hash.request_ns.exchange(0, std::memory_order_relaxed);
        const uint64_t request_skipped = hash.request_skipped.exchange(0, std::memory_order_relaxed);
        const uint64_t request_bytes = hash.request_bytes.exchange(0, std::memory_order_relaxed);
        const uint64_t assumed_changed = hash.assumed_changed.exchange(0, std::memory_order_relaxed);
        const uint64_t hot_no_room = hash.hot_no_room.exchange(0, std::memory_order_relaxed);
        if (hashed || checked || promoted || demoted_unchanged || demoted_gpu_written ||
            hot_gpu_written || hot_no_room) {
          REXLOG_INFO(
              "Frame stats, write-watch hashing: {} pages hashed; per frame {:.1f} compared, "
              "{:.2f} changed, {:.1f} out of date, {:.1f} uploaded, {:.3f} ms; requests {:.1f} "
              "compared, {:.2f} changed, {:.1f} skipped, {:.0f} KB, {:.3f} ms; {:.1f} assumed changed; {} "
              "promoted, {} watched again (unchanged), {} watched "
              "again (GPU-written); hot pages not hashed: {} GPU-written, {} no room",
              hashed, double(checked) / frames, double(changed) / frames,
              double(not_valid) / frames, double(uploaded) / frames,
              double(check_ns) / 1e6 / frames, double(request_checks) / frames,
              double(request_changed) / frames, double(request_skipped) / frames,
              double(request_bytes) / 1024.0 / frames,
              double(request_ns) / 1e6 / frames, double(assumed_changed) / frames, promoted, demoted_unchanged, demoted_gpu_written,
              hot_gpu_written, hot_no_room);
        }
      }
#endif
      window_start = now;
      frames = 0;
      late_frames = 0;
      work = std::chrono::nanoseconds(0);
      worst_work = std::chrono::nanoseconds(0);
    }
  }

  deadline += frame;
  if (deadline > now) {
    std::this_thread::sleep_until(deadline);
  } else {
    ++late_frames;
    if (now - deadline > 4 * frame) {
      // Far behind (loading): start a new schedule instead of rushing frames.
      deadline = now;
    }
  }
  last_return = clock::now();
}

}  // namespace tabletennis::pacing

// --- 16:9 picture ----------------------------------------------------------

namespace tabletennis::pc {

void SetGameplay(bool) {}
double CameraAspect(double original) { return original; }
double VideoAspect(double original) { return original; }
void FixUi(PPCContext&, uint8_t*, uint32_t, double) {}
void EndUi(PPCContext&, uint8_t*) {}
void Scissor(PPCContext&) {}
namespace {
std::mutex quit_mutex;
std::function<void()> quit_callback;
std::atomic<bool> quit_requested{false};
}  // namespace

void SetQuitCallback(std::function<void()> callback) {
  std::lock_guard lock(quit_mutex);
  quit_callback = std::move(callback);
}

void RequestQuit() {
  if (quit_requested.exchange(true)) return;
  REXLOG_INFO("Tabletennis: QUIT GAME chosen in the main menu");
  std::function<void()> callback;
  {
    std::lock_guard lock(quit_mutex);
    callback = quit_callback;
  }
  if (callback) callback();
}

// As the Windows host's (project/src/pc_features.cpp): the patched menu's
// added last row leads to state 91, which the retail movie does not have.
void CheckQuit(PPCContext& ctx, uint8_t* base, uint32_t movie) {
  if (!movie || quit_requested.load()) return;
  tabletennis::console_settings::PollFrontend(ctx, base, movie);
  auto read = [&](uint32_t name) -> uint32_t {
    PPCContext query = ctx;
    query.r3.u64 = movie;
    query.r4.u64 = name;
    sub_823F9280(query, base);
    return query.r3.u32 ? REX_LOAD_U32(query.r3.u32) : ~0u;
  };
  const auto current = read(0x82060730);  // "STATE_CURRENT"
  if (current == 91) {
    RequestQuit();
    return;
  }
  if (current != 3 || read(0x8205DC90) == 4) return;  // "STATE_ACTION"
  // "target_STATE_NEW" is not among the retail image's strings: put it in
  // guest stack space of our own for the query.
  PPCContext query = ctx;
  query.r1.u32 -= 512;
  REX_STORE_U32(query.r1.u32, ctx.r1.u32);
  constexpr char name[] = "target_STATE_NEW";
  std::memcpy(base + query.r1.u32 + 128, name, sizeof(name));
  query.r3.u64 = movie;
  query.r4.u64 = query.r1.u32 + 128;
  sub_823F9280(query, base);
  if (query.r3.u32 && REX_LOAD_U32(query.r3.u32) == 91) RequestQuit();
}

}  // namespace tabletennis::pc

// --- Intro skip -------------------------------------------------------------

namespace tabletennis::intro {
namespace {

enum class Phase { Watching, Skipping, Prompt, Drain, Done };
std::atomic<Phase> phase{Phase::Watching};
std::atomic<bool> frontend_started{false};
std::atomic<uint32_t> frontend_movie{0};
std::atomic<uint32_t> active_user{4};
std::array<std::atomic<bool>, 4> released{};

// Strings in the retail image the game's Flash layer is queried with. These
// addresses belong to the exact executable validated before the build.
constexpr uint32_t kNameDone = 0x8205DFB8;          // "done"
constexpr uint32_t kNameStateCurrent = 0x82060730;  // "STATE_CURRENT"
constexpr uint32_t kNameStateAction = 0x8205DC90;   // "STATE_ACTION"
constexpr uint32_t kMessageDialogAdvance = 0x822EB0B4;

void Request() {
  if (!REXCVAR_GET(intro_skip)) {
    return;
  }
  auto expected = Phase::Watching;
  if (phase.compare_exchange_strong(expected, Phase::Skipping)) {
    REXLOG_INFO("Tabletennis: intro skip requested; continuing to the main menu");
  }
}

std::mutex pad_reader_mutex;
std::function<bool()> pad_reader;

}  // namespace

void SetStartupPadReader(std::function<bool()> reader) {
  std::lock_guard lock(pad_reader_mutex);
  pad_reader = std::move(reader);
}

void PollStartupPad() {
  if (phase.load() != Phase::Watching) return;
  std::function<bool()> reader;
  {
    std::lock_guard lock(pad_reader_mutex);
    reader = pad_reader;
  }
  if (reader && reader()) Request();
}

bool SkipMovies() {
  return phase.load() == Phase::Skipping && !frontend_started.load();
}

bool MainMenuReached() {
  return phase.load() == Phase::Done || phase.load() == Phase::Drain;
}

void AdvanceIntroMovie(PPCContext& ctx, uint8_t* base) {
  // These call sites step a single frame regardless of elapsed time. When
  // skipping, run the movie's frames to its own Stop action so its normal
  // completion handshake happens.
  const PPCContext entry = ctx;
  const int count = SkipMovies() ? 240 : 1;
  for (int i = 0; i < count; ++i) {
    ctx = entry;
    REX_CALL_INDIRECT_FUNC(ctx.ctr.u32);
    if (count == 1) break;
    PPCContext query = entry;
    query.r3 = entry.r3;
    query.r4.u64 = kNameDone;
    sub_823F9280(query, base);
    if (query.r3.u32 && REX_LOAD_U32(query.r3.u32) == 1) break;
  }
}

bool FrontendReady(PPCContext& ctx, uint8_t* base, uint32_t movie) {
  PPCContext query = ctx;
  query.r3.u64 = movie;
  query.r4.u64 = kNameStateCurrent;
  sub_823F9280(query, base);
  if (!query.r3.u32 || REX_LOAD_U32(query.r3.u32) != 3) return false;
  query = ctx;
  query.r3.u64 = movie;
  query.r4.u64 = kNameStateAction;
  sub_823F9280(query, base);
  return query.r3.u32 && REX_LOAD_U32(query.r3.u32) == 4;  // INPUT_READY_ON
}

bool AdvanceFrontendMovie(PPCContext& ctx, uint8_t* base) {
  static thread_local bool advancing = false;
  const auto movie = ctx.r3.u32;
  // A startup question (first-time save creation) advances its own movie from
  // this call site: it must stay visible and get real input.
  if (!advancing && movie && frontend_started.load() && frontend_movie.load() &&
      movie != frontend_movie.load() && static_cast<uint32_t>(ctx.lr) == kMessageDialogAdvance) {
    auto expected = Phase::Skipping;
    if (phase.compare_exchange_strong(expected, Phase::Prompt)) {
      for (auto& value : released) value.store(false);
      REXLOG_INFO("Tabletennis: startup dialog needs a choice; automatic Start paused");
    }
    return false;
  }
  if (advancing || phase.load() != Phase::Skipping || !movie || movie != frontend_movie.load()) {
    return false;
  }
  const auto rate = REX_LOAD_U16(REX_LOAD_U32(movie + 24) + 44);
  if (!rate) return false;
  const PPCContext entry = ctx;
  advancing = true;
  // Short batches, so controller and profile loading can progress in between.
  for (int i = 0; i < 8; ++i) {
    ctx = entry;
    ctx.f1.f64 = 256.0 / rate;  // The file stores the frame rate in 8.8 fixed point.
    ctx.r5.u64 = 1;
    sub_823F90C8(ctx, base);
    if (FrontendReady(ctx, base, movie)) break;
  }
  advancing = false;
  return true;
}

void FilterInput(PPCContext& ctx, uint8_t* base, uint32_t user, uint32_t state) {
  if (user >= 4 || !state || ctx.r3.u32 != 0) return;
  if (MainMenuReached()) {
    // PS5 OPTIONS takes the controller while it is open.
    console_settings::PadSample pad{REX_LOAD_U16(state + 4), REX_LOAD_U8(state + 6),
                                    REX_LOAD_U8(state + 7), int16_t(REX_LOAD_U16(state + 8)),
                                    int16_t(REX_LOAD_U16(state + 10))};
    if (console_settings::FilterInput(user, pad)) {
      REX_STORE_U32(state + 4, 0);
      REX_STORE_U32(state + 8, 0);
      REX_STORE_U32(state + 12, 0);
    }
  }
  const uint16_t buttons = REX_LOAD_U16(state + 4);
  const bool pressed = buttons || REX_LOAD_U8(state + 6) > 30 || REX_LOAD_U8(state + 7) > 30;
  if (phase.load() == Phase::Watching && pressed) {
    active_user.store(user);
    Request();
  }
  const auto current = phase.load();
  if (current == Phase::Skipping) {
    if (pressed || active_user.load() >= 4) active_user.store(user);
    // Start opens the title screen's normal controller/profile path; repeated
    // edges also cover a press made before the title movie was loaded.
    const auto ticks = std::chrono::steady_clock::now().time_since_epoch();
    const bool pulse =
        (std::chrono::duration_cast<std::chrono::milliseconds>(ticks).count() / 150) % 2 == 0;
    REX_STORE_U32(state + 4, user == active_user.load() && pulse ? 0x00100000 : 0);
    REX_STORE_U32(state + 8, 0);
    REX_STORE_U32(state + 12, 0);
  } else if (current == Phase::Prompt || current == Phase::Drain) {
    // Each controller resumes only once its startup button is released: a
    // held Cross must not select Tournament when the main menu appears.
    if (!released[user].load()) {
      REX_STORE_U32(state + 4, 0);
      REX_STORE_U32(state + 8, 0);
      REX_STORE_U32(state + 12, 0);
      if (!pressed) released[user].store(true);
    }
  }
}

void ObserveFrontend(PPCContext& ctx, uint8_t* base) {
  frontend_started.store(true);
  if (phase.load() == Phase::Done || phase.load() == Phase::Drain) return;
  const auto movie = REX_LOAD_U32(ctx.r4.u32 + 92);
  if (!movie) return;
  frontend_movie.store(movie);
  PPCContext lookup = ctx;
  lookup.r3.u64 = movie;
  lookup.r4.u64 = kNameStateCurrent;
  sub_823F9280(lookup, base);
  if (!lookup.r3.u32) return;
  const auto value = REX_LOAD_U32(lookup.r3.u32);
  static uint32_t last_state = ~0u;
  if (value != last_state) {
    last_state = value;
    REXLOG_INFO("Tabletennis: startup Flash state {}", value);
  }
  if (value == 3 && FrontendReady(ctx, base, movie)) {
    for (auto& released_button : released) released_button.store(false);
    if (phase.exchange(Phase::Drain) == Phase::Watching) phase.store(Phase::Done);
    REXLOG_INFO("Tabletennis: main menu reached");
  }
}

}  // namespace tabletennis::intro
