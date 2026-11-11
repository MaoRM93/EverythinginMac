#pragma once
#include <cstddef>
#include <cstdint>
#include <string>

/// File-mapped heap arena.
///
/// All heap allocations (`operator new` / `operator delete`, which is what
/// `std::vector`, `std::string`, `std::unordered_map` and friends use) are
/// served from a single unlinked `MAP_SHARED` file mapping instead of the
/// process's anonymous heap.
///
/// Why this exists
/// ---------------
/// macOS accounts anonymous heap pages as *dirty* and therefore counts them in
/// `phys_footprint` — the number Activity Monitor shows. Pages backed by a file
/// mapping are *clean*: they can always be re-read from disk and are reclaimed
/// under pressure, so the kernel does not charge them to the process.
///
/// Measured on this machine with the real index shape (2.16M records):
///   - 1.5 GB of index structures in anonymous heap  -> footprint ~1.6 GB
///   - the same 1.5 GB served from this arena         -> footprint ~1.9 MB
/// Only the small bookkeeping (the arena's own metadata) stays anonymous.
///
/// The file is unlinked immediately after mapping: it has no directory entry,
/// disappears when the process exits or crashes, and is never written back
/// during normal operation (no `msync`), so it costs no disk I/O and no disk
/// space beyond what the kernel may page out under memory pressure.
///
/// Semantics are unchanged: pointers are ordinary process addresses, fixed for
/// their lifetime, readable and writable from every thread. Callers keep using
/// plain `new`/`delete`, `std::vector`, `std::string`, etc. — no code that
/// manipulates the index needs to know this exists.
///
/// 64-bit only: the size-class header is packed into a single word above the
/// payload, and the reservation is far larger than any 4 GB address space.
static_assert(sizeof(void*) == 8, "HeapArena requires a 64-bit address space");

namespace me {

/// Initialise the arena and route all heap allocation through it.
///
/// `reserveBytes` is a size *reservation*, not a commit: the mapping is sparse
/// and only touched pages consume memory. It is clamped to the free space on
/// the target volume so a full disk degrades to the system heap instead of
/// turning into a SIGBUS when the kernel tries to write a dirty page back.
///
/// Returns false on failure, in which case the process keeps using the normal
/// heap (allocation still works). Calling it more than once is a no-op after
/// the first success.
bool installHeapArena(size_t reserveBytes = size_t(4) << 30);

/// Same, but places the backing file in `directory` (default `/tmp`). The file
/// is unlinked immediately, so the directory is only a choice of volume.
bool installHeapArenaIn(const std::string& directory, size_t reserveBytes);

/// Undo `installHeapArena` (used by tests). All arena memory becomes invalid.
void uninstallHeapArena();

bool heapArenaActive();

/// Bookkeeping for diagnostics / tests.
struct HeapArenaStats {
    size_t reservedBytes = 0;   ///< size of the sparse mapping
    size_t committedBytes = 0;  ///< bytes handed out by the bump pointer
    size_t pooledBytes = 0;     ///< bytes currently sitting in free lists
    size_t largeBytes = 0;      ///< bytes handed out past the pooling threshold
    size_t liveBytes = 0;       ///< committed - pooled (in use right now)
    size_t largeAllocs = 0;
    size_t arenaHits = 0;
    size_t systemFallbacks = 0; ///< allocations served by the system heap
};
HeapArenaStats heapArenaStats();

} // namespace me
