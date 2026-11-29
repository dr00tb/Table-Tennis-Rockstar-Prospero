/*
 * Diagnostic heap layer for the PlayStation 5 title (TT_PS5_HEAP_DEBUG).
 *
 * Replaces the platform's malloc wrappers with ones that
 *  - keep small freed blocks in a quarantine, filled with a pattern, instead
 *    of returning them to the heap: a block whose pattern changes was written
 *    to after it was freed, and is reported with the stack that freed it;
 *  - put a patterned red zone after every block: one that changes means the
 *    block was overrun, and is reported with the stack that allocated it.
 * Reports are appended to /data/tabletennis/diagnostics/heap_debug.log (addresses minus the
 * executable's load base, 0x400000, are addresses in
 * build/ps5/package/llvm-pie.elf). Red zones are checked when a block is
 * freed, every few thousand operations, and when the process aborts.
 *
 * Not for normal builds: every small free unwinds the stack.
 */

#include <sys/stat.h>
#include <errno.h>
#include <fcntl.h>
#include <pthread.h>
#include <signal.h>
#include <stdatomic.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include <ps5platform/heap.h>
#include <ps5platform/libc.h>

/* libc's own allocator: blocks libc hands out itself (strdup, getcwd, ...)
 * never came from the title heap and must go back to libc. */
void *__real_realloc(void *pointer, size_t bytes);
void __real_free(void *pointer);
__attribute__((weak)) size_t __real_malloc_usable_size(const void *pointer);

#ifndef HEAP_DEBUG_LOG
#define HEAP_DEBUG_LOG "/data/tabletennis/diagnostics/heap_debug.log"
#endif

/* The folders may not exist yet: allocations start before main does. */
static int heap_debug_open_log(void) {
   mkdir("/data/tabletennis", 0777);
   mkdir("/data/tabletennis/diagnostics", 0777);
   return open(HEAP_DEBUG_LOG, O_WRONLY | O_CREAT | O_APPEND, 0666);
}

#define QUARANTINE_SLOTS 16384
#define QUARANTINE_MAX_BYTES 96
#define SCAN_INTERVAL 128
#define FRAMES 14
#define PATTERN 0xDD
#define MAX_REPORTS 40

struct slot {
   unsigned char *block;
   uint32_t bytes;
   int frame_count;
   void *frames[FRAMES];
};

static struct slot ring[QUARANTINE_SLOTS];
static unsigned ring_head;
static atomic_flag ring_lock = ATOMIC_FLAG_INIT;
static atomic_uint operations;
static atomic_int reports;
/* The thread currently unwinding: its nested frees must not unwind again. */
static _Atomic(pthread_t) unwinding;

static void
lock(void)
{
   while (atomic_flag_test_and_set_explicit(&ring_lock, memory_order_acquire))
      sched_yield();
}

static void
unlock(void)
{
   atomic_flag_clear_explicit(&ring_lock, memory_order_release);
}

static void
report(const struct slot *slot, size_t offset)
{
   if (atomic_fetch_add(&reports, 1) >= MAX_REPORTS)
      return;
   char text[1024];
   int length = snprintf(text, sizeof(text),
                         "write after free: block %p, %u bytes, first changed offset %zu\n  bytes:",
                         (void *)slot->block, slot->bytes, offset);
   for (uint32_t i = 0; i < slot->bytes && i < 48 && length < (int)sizeof(text) - 8; i++)
      length += snprintf(text + length, sizeof(text) - length, " %02x", slot->block[i]);
   length += snprintf(text + length, sizeof(text) - length, "\n  freed by:");
   for (int i = 0; i < slot->frame_count && length < (int)sizeof(text) - 24; i++)
      length += snprintf(text + length, sizeof(text) - length, " %p", slot->frames[i]);
   length += snprintf(text + length, sizeof(text) - length, "\n");
   const int fd = heap_debug_open_log();
   if (fd >= 0) {
      (void)write(fd, text, (size_t)length);
      close(fd);
   }
}

/* Ring lock held. */
static void
check(struct slot *slot)
{
   for (uint32_t i = 0; i < slot->bytes; i++) {
      if (slot->block[i] != PATTERN) {
         report(slot, i);
         memset(slot->block, PATTERN, slot->bytes); /* each damage once */
         return;
      }
   }
}

static void
scan(void)
{
   lock();
   for (unsigned i = 0; i < QUARANTINE_SLOTS; i++)
      if (ring[i].block)
         check(&ring[i]);
   unlock();
}

/* --- live blocks and their red zones ---------------------------------- */

#define RED_ZONE 32
#define RED_PATTERN 0xA5
#define LIVE_SLOTS (1u << 20)
#define LIVE_FRAMES 8
#define LIVE_SCAN_INTERVAL 4096
#define TOMBSTONE ((unsigned char *)1)

struct live {
   unsigned char *block; /* NULL empty, TOMBSTONE removed */
   size_t bytes;
   int frame_count;
   void *frames[LIVE_FRAMES];
};

/* In the title heap, not the executable image: it is tens of megabytes. */
static struct live *live_table;
static atomic_flag live_lock = ATOMIC_FLAG_INIT;

static void
live_acquire(void)
{
   while (atomic_flag_test_and_set_explicit(&live_lock, memory_order_acquire))
      sched_yield();
}

static void
live_release(void)
{
   atomic_flag_clear_explicit(&live_lock, memory_order_release);
}

static unsigned
live_hash(const void *block)
{
   return (unsigned)(((uintptr_t)block >> 4) * 0x9E3779B97F4A7C15ull >> 44) & (LIVE_SLOTS - 1);
}

static void
report_overrun(const struct live *entry, size_t offset)
{
   if (atomic_fetch_add(&reports, 1) >= MAX_REPORTS)
      return;
   char text[1024];
   int length = snprintf(text, sizeof(text),
                         "overrun: block %p, %zu bytes, first changed byte %zu past its end\n  red zone:",
                         (void *)entry->block, entry->bytes, offset);
   for (unsigned i = 0; i < RED_ZONE; i++)
      length += snprintf(text + length, sizeof(text) - length, " %02x", entry->block[entry->bytes + i]);
   length += snprintf(text + length, sizeof(text) - length, "\n  allocated by:");
   for (int i = 0; i < entry->frame_count && length < (int)sizeof(text) - 24; i++)
      length += snprintf(text + length, sizeof(text) - length, " %p", entry->frames[i]);
   length += snprintf(text + length, sizeof(text) - length, "\n");
   const int fd = heap_debug_open_log();
   if (fd >= 0) {
      (void)write(fd, text, (size_t)length);
      close(fd);
   }
}

/* Live lock held. */
static void
live_check(struct live *entry)
{
   const unsigned char *zone = entry->block + entry->bytes;
   for (unsigned i = 0; i < RED_ZONE; i++) {
      if (zone[i] != RED_PATTERN) {
         report_overrun(entry, i);
         memset(entry->block + entry->bytes, RED_PATTERN, RED_ZONE); /* each damage once */
         return;
      }
   }
}

static void
live_scan(void)
{
   if (!live_table)
      return;
   live_acquire();
   for (unsigned i = 0; i < LIVE_SLOTS; i++)
      if (live_table[i].block > TOMBSTONE)
         live_check(&live_table[i]);
   live_release();
}

/* Arms the red zone of a block of `bytes` requested bytes (allocated with
 * RED_ZONE more) and records it. */
static void *
live_add(void *block, size_t bytes)
{
   if (!block)
      return NULL;
   memset((unsigned char *)block + bytes, RED_PATTERN, RED_ZONE);
   if (!live_table)
      return block;
   struct live entry = {.block = block, .bytes = bytes};
   const pthread_t self = pthread_self();
   pthread_t nobody = (pthread_t)0;
   if (atomic_load(&unwinding) != self && atomic_compare_exchange_strong(&unwinding, &nobody, self)) {
      entry.frame_count = ps5_backtrace(entry.frames, LIVE_FRAMES);
      atomic_store(&unwinding, (pthread_t)0);
   }
   live_acquire();
   unsigned slot = live_hash(block);
   for (unsigned probes = 0; probes < 4096; probes++, slot = (slot + 1) & (LIVE_SLOTS - 1)) {
      if (live_table[slot].block <= TOMBSTONE) {
         live_table[slot] = entry;
         break;
      }
   }
   live_release();
   return block;
}

/* Checks and forgets a block. Returns whether it was known, and its size. */
static int
live_remove(void *block, size_t *bytes)
{
   int found = 0;
   if (!live_table)
      return 0;
   live_acquire();
   unsigned slot = live_hash(block);
   for (unsigned probes = 0; probes < 4096; probes++, slot = (slot + 1) & (LIVE_SLOTS - 1)) {
      if (!live_table[slot].block)
         break;
      if (live_table[slot].block == block) {
         live_check(&live_table[slot]);
         if (bytes)
            *bytes = live_table[slot].bytes;
         live_table[slot].block = TOMBSTONE;
         found = 1;
         break;
      }
   }
   live_release();
   return found;
}

static size_t
live_size(const void *block)
{
   size_t bytes = 0;
   if (!live_table)
      return 0;
   live_acquire();
   unsigned slot = live_hash(block);
   for (unsigned probes = 0; probes < 4096; probes++, slot = (slot + 1) & (LIVE_SLOTS - 1)) {
      if (!live_table[slot].block)
         break;
      if (live_table[slot].block == block) {
         bytes = live_table[slot].bytes;
         break;
      }
   }
   live_release();
   return bytes;
}

/* The allocator aborts when it meets damaged bookkeeping: say what was
 * overrun before the process goes. */
static void
on_abort(int signal_number)
{
   live_scan();
   scan();
   const int fd = heap_debug_open_log();
   if (fd >= 0) {
      static const char text[] = "abort: red zones and quarantine checked\n";
      (void)write(fd, text, sizeof(text) - 1);
      close(fd);
   }
   signal(signal_number, SIG_DFL);
}

__attribute__((constructor)) static void
heap_debug_start(void)
{
   live_table = ps5_heap_calloc(LIVE_SLOTS, sizeof(*live_table));
   signal(SIGABRT, on_abort);
}

static void
tick(void)
{
   const unsigned count = atomic_fetch_add_explicit(&operations, 1, memory_order_relaxed);
   if (count % SCAN_INTERVAL == 0)
      scan();
   if (count % LIVE_SCAN_INTERVAL == 0)
      live_scan();
}

void *
__wrap_malloc(size_t bytes)
{
   tick();
   return live_add(ps5_heap_malloc(bytes + RED_ZONE), bytes);
}

void *
__wrap_calloc(size_t count, size_t bytes)
{
   tick();
   if (bytes && count > (SIZE_MAX - RED_ZONE) / bytes) {
      errno = ENOMEM;
      return NULL;
   }
   void *const block = ps5_heap_malloc(count * bytes + RED_ZONE);
   if (block)
      memset(block, 0, count * bytes);
   return live_add(block, count * bytes);
}

void
__wrap_free(void *pointer)
{
   if (!pointer)
      return;
   if (!ps5_heap_owns(pointer)) {
      __real_free(pointer);
      return;
   }
   live_remove(pointer, NULL);
   const size_t bytes = ps5_heap_usable_size(pointer);
   const pthread_t self = pthread_self();
   if (bytes == 0 || bytes > QUARANTINE_MAX_BYTES || atomic_load(&unwinding) == self) {
      ps5_heap_free(pointer);
      return;
   }
   struct slot entry = {.block = pointer, .bytes = (uint32_t)bytes};
   pthread_t nobody = (pthread_t)0;
   if (atomic_compare_exchange_strong(&unwinding, &nobody, self)) {
      entry.frame_count = ps5_backtrace(entry.frames, FRAMES);
      atomic_store(&unwinding, (pthread_t)0);
   }
   memset(pointer, PATTERN, bytes);
   lock();
   struct slot evicted = ring[ring_head];
   ring[ring_head] = entry;
   ring_head = (ring_head + 1) % QUARANTINE_SLOTS;
   if (evicted.block)
      check(&evicted);
   unlock();
   if (evicted.block)
      ps5_heap_free(evicted.block);
   tick();
}

void *
__wrap_realloc(void *pointer, size_t bytes)
{
   if (!pointer)
      return __wrap_malloc(bytes);
   if (bytes == 0) {
      __wrap_free(pointer);
      return NULL;
   }
   if (!ps5_heap_owns(pointer))
      return __real_realloc(pointer, bytes);
   size_t old_bytes = live_size(pointer);
   if (!old_bytes)
      old_bytes = ps5_heap_usable_size(pointer);
   void *const block = __wrap_malloc(bytes);
   if (!block)
      return NULL;
   memcpy(block, pointer, old_bytes < bytes ? old_bytes : bytes);
   __wrap_free(pointer);
   return block;
}

void *
__wrap_reallocf(void *pointer, size_t bytes)
{
   void *const result = __wrap_realloc(pointer, bytes);
   if (!result && bytes)
      __wrap_free(pointer);
   return result;
}

void *
__wrap_reallocarray(void *pointer, size_t count, size_t bytes)
{
   if (bytes && count > SIZE_MAX / bytes) {
      errno = ENOMEM;
      return NULL;
   }
   return __wrap_realloc(pointer, count * bytes);
}

void *
__wrap_memalign(size_t alignment, size_t bytes)
{
   return live_add(ps5_heap_memalign(alignment, bytes + RED_ZONE), bytes);
}

void *
__wrap_aligned_alloc(size_t alignment, size_t bytes)
{
   return live_add(ps5_heap_memalign(alignment, bytes + RED_ZONE), bytes);
}

int
__wrap_posix_memalign(void **out, size_t alignment, size_t bytes)
{
   if (alignment < sizeof(void *) || (alignment & (alignment - 1)))
      return EINVAL;
   void *const block = live_add(ps5_heap_memalign(alignment, bytes + RED_ZONE), bytes);
   if (!block)
      return ENOMEM;
   *out = block;
   return 0;
}

size_t
__wrap_malloc_usable_size(const void *pointer)
{
   if (!pointer)
      return 0;
   if (!ps5_heap_owns(pointer))
      return __real_malloc_usable_size ? __real_malloc_usable_size(pointer) : 0;
   /* The requested size: the rest is the red zone. */
   const size_t known = live_size(pointer);
   return known ? known : ps5_heap_usable_size(pointer);
}

ssize_t
__wrap_getdelim(char **line, size_t *capacity, int delimiter, FILE *stream)
{
   if (!line || !capacity || !stream) {
      errno = EINVAL;
      return -1;
   }
   size_t length = 0;
   for (;;) {
      const int c = fgetc(stream);
      if (c == EOF)
         break;
      if (length + 2 > *capacity || !*line) {
         const size_t wanted = *capacity < 64 ? 128 : *capacity * 2;
         char *const grown = __wrap_realloc(*line, wanted);
         if (!grown)
            return -1;
         *line = grown;
         *capacity = wanted;
      }
      (*line)[length++] = (char)c;
      if (c == delimiter)
         break;
   }
   if (length == 0)
      return -1;
   (*line)[length] = '\0';
   return (ssize_t)length;
}

ssize_t
__wrap_getline(char **line, size_t *capacity, FILE *stream)
{
   return __wrap_getdelim(line, capacity, '\n', stream);
}
