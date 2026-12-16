// Counts heap allocations made by one chosen thread (the audio thread under test).
//
// Built as a dylib and loaded with DYLD_INSERT_LIBRARIES (jazzster_stress does this itself). It
// interposes the C allocation functions, which C++ new, JUCE's HeapBlock and everything else end up in.
// No thread-local storage is used, since setting that up can itself allocate.

#include <execinfo.h>
#include <malloc/malloc.h>
#include <pthread.h>
#include <stdatomic.h>
#include <stdlib.h>
#include <string.h>

static pthread_t guarded;
static atomic_int active;
static atomic_long count;
static void* firstStack[48];
static atomic_int firstDepth;

static void note(void) {
    if (!atomic_load_explicit(&active, memory_order_relaxed) || !pthread_equal(pthread_self(), guarded)) return;
    if (atomic_fetch_add(&count, 1) == 0) {
        atomic_store(&active, 0);  // backtrace() may allocate: don't count that
        atomic_store(&firstDepth, backtrace(firstStack, 48));
        atomic_store(&active, 1);
    }
}

void jazz_alloc_guard_begin(void) {
    guarded = pthread_self();
    atomic_store(&active, 1);
}
void jazz_alloc_guard_end(void) { atomic_store(&active, 0); }
long jazz_alloc_count(void) { return atomic_load(&count); }
/** The call stack of the first counted allocation. */
int jazz_alloc_first_stack(void** frames, int max) {
    int n = atomic_load(&firstDepth);
    if (n > max) n = max;
    memcpy(frames, firstStack, (size_t)n * sizeof(void*));
    return n;
}

static void* hook_malloc(size_t n) { note(); return malloc(n); }
static void* hook_calloc(size_t a, size_t b) { note(); return calloc(a, b); }
static void* hook_realloc(void* p, size_t n) { note(); return realloc(p, n); }
static void* hook_valloc(size_t n) { note(); return valloc(n); }
static void* hook_aligned_alloc(size_t a, size_t n) { note(); return aligned_alloc(a, n); }
static int hook_posix_memalign(void** p, size_t a, size_t n) { note(); return posix_memalign(p, a, n); }
static void* hook_malloc_zone_malloc(malloc_zone_t* z, size_t n) { note(); return malloc_zone_malloc(z, n); }
static void* hook_malloc_zone_calloc(malloc_zone_t* z, size_t a, size_t b) { note(); return malloc_zone_calloc(z, a, b); }
static void* hook_malloc_zone_realloc(malloc_zone_t* z, void* p, size_t n) { note(); return malloc_zone_realloc(z, p, n); }

#define INTERPOSE(replacement, original)                                                       \
    __attribute__((used)) static const struct {                                               \
        const void* r;                                                                         \
        const void* o;                                                                         \
    } interpose_##original __attribute__((section("__DATA,__interpose"))) = {(const void*)&replacement, \
                                                                             (const void*)&original}

INTERPOSE(hook_malloc, malloc);
INTERPOSE(hook_calloc, calloc);
INTERPOSE(hook_realloc, realloc);
INTERPOSE(hook_valloc, valloc);
INTERPOSE(hook_aligned_alloc, aligned_alloc);
INTERPOSE(hook_posix_memalign, posix_memalign);
INTERPOSE(hook_malloc_zone_malloc, malloc_zone_malloc);
INTERPOSE(hook_malloc_zone_calloc, malloc_zone_calloc);
INTERPOSE(hook_malloc_zone_realloc, malloc_zone_realloc);
