// Link-time glue for the PlayStation 5 title.
//
// The console link recipe binds a few libc names nothing on the system
// exports to ps5_* definitions; these two are expected from the title itself.
// catchReturnFromMain is the startup code's hook for main() returning.

#include <cerrno>
#include <cstdlib>
#include <ctime>

#include <unistd.h>

#include <ps5platform/libc.h>

extern "C" int sceSystemServiceLoadExec(const char* path, char* const argv[]);

extern "C" int ps5_ffs(int value) {
  return __builtin_ffs(value);
}

extern "C" time_t ps5_timegm(struct tm* time) {
  // The console runs titles in UTC, so local time is the same conversion.
  return mktime(time);
}

extern "C" void catchReturnFromMain(int status) {
  (void)status;
  sceSystemServiceLoadExec("exit", nullptr);
  for (;;) {
    usleep(100000);
  }
}

// libc functions the SDK's import stubs offer only from libraries a game
// process does not load (libkernel_sys, libScePosixForWebKit). Importing them
// links, and then calls a null pointer on the console: the first run died in
// the log sink's isatty(). They are defined here instead, so the title never
// imports them; ps5/tools/link-package.sh refuses a link that still needs
// either library.

extern "C" int isatty(int) {
  errno = ENOTTY;
  return 0;
}

extern "C" int mkstemp(char* path_template) {
  return ps5_mkstemps(path_template, 0);
}

extern "C" pid_t fork(void) {
  errno = ENOSYS;
  return -1;
}

extern "C" int link(const char*, const char*) {
  errno = ENOSYS;
  return -1;
}

extern "C" int symlink(const char*, const char*) {
  errno = ENOSYS;
  return -1;
}

extern "C" ssize_t readlink(const char*, char*, size_t) {
  // Nothing a title can reach is a symbolic link.
  errno = EINVAL;
  return -1;
}

extern "C" long pathconf(const char*, int name) {
  switch (name) {
    case _PC_NAME_MAX:
      return 255;
    case _PC_PATH_MAX:
      return 1024;
    default:
      errno = EINVAL;
      return -1;
  }
}

// Everything the runtime writes for itself goes under the title's own data
// folder: logs in logs/, diagnostics in diagnostics/ (rex/platform/ps5_paths.h).
extern "C" const char* rex_ps5_data_directory(void) {
  return "/data/tabletennis";
}
