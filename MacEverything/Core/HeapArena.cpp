#include "HeapArena.h"
#include "Logger.h"

#include <atomic>
#include <cerrno>
#include <cstdlib>
#include <cstring>
#include <new>
#include <string>

#include <fcntl.h>
#include <sys/mman.h>
#include <sys/statvfs.h>
#include <unistd.h>

namespace me {
namespace detail {

// ───────────────────────────────────────────────────────────────────────────
//  Block layout
//
//      +--------------------+  <- block base, 16-byte aligned
//      | info  (8 bytes)    |   size class in the low byte, large payload
//      | magic (8 bytes)    |   size in the high 32 bits
//      +--------------------+  <- pointer handed to the caller
//      | payload ...        |
//
//  The header sits *below* the payload, so the free-list link is written into
//  the payload area and never clobbers the metadata the way an intrusive
//  header link would.
// ───────────────────────────────────────────────────────────────────────────

constexpr uint64_t kMagic = 0x4D454152454E4131ULL; // "MEARENA1"

constexpr uint8_t kClsLarge  = 0xFE; // high 32 bits hold the payload size
constexpr uint8_t kClsOpaque = 0xFF; // over-aligned; never pooled

constexpr size_t kMinAlign     = 16;
constexpr size_t kSmallClasses = 13;                        // 16 B .. 64 KiB
constexpr size_t kSmallMax     = size_t(16) << (kSmallClasses - 1);
constexpr size_t kMaxPoolPerClass = 1u << 20;
constexpr size_t kLargeSlots      = 4096;
constexpr size_t kLargeMin        = kSmallMax + 1;

struct Hdr {
    uint64_t info;
    uint64_t magic;
};
static_assert(sizeof(Hdr) == 16, "header must preserve 16-byte alignment");

struct FreeNode { FreeNode* next; };

// ── arena state ────────────────────────────────────────────────────────────
char*  g_base = nullptr;
size_t g_cap  = 0;

std::atomic<size_t> g_committed{0};
std::atomic<bool>   g_active{false};
std::atomic<size_t> g_systemFallbacks{0};

std::atomic<size_t> g_pooledBytes{0};
std::atomic<size_t> g_largeBytes{0};
std::atomic<size_t> g_largeAllocs{0};
std::atomic<size_t> g_arenaHits{0};

/// One spinlock per size class. Contention is negligible — allocation shows up
/// at well under 1% of index build time — and a lock removes the ABA hazard an
/// unsynchronised LIFO free list has when two threads pop and push the same
/// node. A corrupted free list here means a wrong pointer handed to the caller,
/// which is a crash far from the cause.
struct Bin {
    std::atomic_flag lock = ATOMIC_FLAG_INIT;
    FreeNode* head = nullptr;
    size_t count = 0;

    void acquire() { while (lock.test_and_set(std::memory_order_acquire)) {} }
    void release() { lock.clear(std::memory_order_release); }
};
Bin g_small[kSmallClasses];

struct LargeSlot { size_t size; void* ptr; };
LargeSlot g_large[kLargeSlots];
size_t    g_largeCount = 0;
Bin       g_largeBin;

class Guard {
public:
    explicit Guard(Bin& b) : b_(b) { b_.acquire(); }
    ~Guard() { b_.release(); }
private:
    Bin& b_;
};

inline size_t classOf(size_t n) {
    size_t c = 0, sz = kMinAlign;
    while (sz < n) { sz <<= 1; ++c; }
    return c; // == kSmallClasses means "too big to pool by class"
}
inline size_t classSize(size_t c) { return size_t(kMinAlign) << c; }

inline bool inArena(const void* p) {
    const char* q = static_cast<const char*>(p);
    char* base = g_base;
    return base != nullptr && q > base && q < base + g_cap;
}
inline Hdr* headerOf(void* p) {
    return reinterpret_cast<Hdr*>(static_cast<char*>(p) - sizeof(Hdr));
}
inline uint8_t classOfHdr(const Hdr* h) { return static_cast<uint8_t>(h->info & 0xFF); }
inline size_t sizeOfHdr(const Hdr* h) { return static_cast<size_t>(h->info >> 32); }

// ── small bins ─────────────────────────────────────────────────────────────
void* popSmall(size_t c) {
    Guard g(g_small[c]);
    FreeNode* n = g_small[c].head;
    if (!n) return nullptr;
    g_small[c].head = n->next;
    g_small[c].count--;
    g_pooledBytes.fetch_sub(classSize(c), std::memory_order_relaxed);
    return n;
}

void pushSmall(size_t c, void* p) {
    Guard g(g_small[c]);
    if (g_small[c].count >= kMaxPoolPerClass / (c + 1)) return;
    FreeNode* n = static_cast<FreeNode*>(p);
    n->next = g_small[c].head;
    g_small[c].head = n;
    g_small[c].count++;
    g_pooledBytes.fetch_add(classSize(c), std::memory_order_relaxed);
}

// ── large table (best fit) ─────────────────────────────────────────────────
void* popLarge(size_t need) {
    void* result = nullptr;
    size_t got = 0;
    {
        Guard g(g_largeBin);
        size_t best = kLargeSlots;
        for (size_t i = 0; i < g_largeCount; i++) {
            if (g_large[i].size >= need &&
                (best == kLargeSlots || g_large[i].size < g_large[best].size)) {
                best = i;
            }
        }
        if (best != kLargeSlots) {
            result = g_large[best].ptr;
            got = g_large[best].size;
            g_large[best] = g_large[--g_largeCount];
        }
    }
    if (result) g_pooledBytes.fetch_sub(got, std::memory_order_relaxed);
    return result;
}

void pushLarge(size_t size, void* p) {
    Guard g(g_largeBin);
    if (g_largeCount < kLargeSlots) {
        g_large[g_largeCount++] = {size, p};
        g_pooledBytes.fetch_add(size, std::memory_order_relaxed);
    }
    // Table full: the block stays carved out of the arena but is not reused.
    // Bounded — the table describes far more than the index ever needs.
}

// ── bump allocator ─────────────────────────────────────────────────────────
void* arenaBump(size_t payload, size_t align, size_t& outCarved) {
    if (align < kMinAlign) align = kMinAlign;
    size_t need = payload + sizeof(Hdr) + align;
    need = (need + kMinAlign - 1) & ~(kMinAlign - 1);

    size_t off = g_committed.fetch_add(need, std::memory_order_acq_rel);
    if (off + need > g_cap) {
        g_committed.fetch_sub(need, std::memory_order_acq_rel);
        return nullptr;
    }

    char* raw  = g_base + off;
    char* user = raw + sizeof(Hdr);
    if (align > kMinAlign) {
        uintptr_t u = reinterpret_cast<uintptr_t>(user);
        u = (u + align - 1) & ~static_cast<uintptr_t>(align - 1);
        user = reinterpret_cast<char*>(u);
    }
    Hdr* h = reinterpret_cast<Hdr*>(user - sizeof(Hdr));
    h->magic = kMagic;
    h->info = 0; // caller stamps the class

    outCarved = need;
    return user;
}

// ── allocation ─────────────────────────────────────────────────────────────
void* arenaAllocate(size_t n, size_t align) noexcept {
    if (n == 0) n = 1;
    g_arenaHits.fetch_add(1, std::memory_order_relaxed);

    const size_t c = classOf(n);

    if (align <= kMinAlign && c < kSmallClasses) {
        if (void* p = popSmall(c)) {
            headerOf(p)->info = static_cast<uint64_t>(c);
            return p;
        }
        size_t carved = 0;
        void* p = arenaBump(classSize(c), kMinAlign, carved);
        if (!p) return nullptr;
        headerOf(p)->info = static_cast<uint64_t>(c);
        return p;
    }

    if (align <= kMinAlign) {
        const size_t rounded = (n + kMinAlign - 1) & ~(kMinAlign - 1);
        if (void* p = popLarge(rounded)) {
            headerOf(p)->info = (static_cast<uint64_t>(rounded) << 32) | kClsLarge;
            return p;
        }
        size_t carved = 0;
        void* p = arenaBump(rounded, kMinAlign, carved);
        if (!p) return nullptr;
        headerOf(p)->info = (static_cast<uint64_t>(rounded) << 32) | kClsLarge;
        g_largeBytes.fetch_add(rounded, std::memory_order_relaxed);
        g_largeAllocs.fetch_add(1, std::memory_order_relaxed);
        return p;
    }

    // Over-aligned request (SIMD temporaries). Padding precedes the payload, so
    // the block is never pooled: reuse would hand back less usable space than
    // the recorded size advertises.
    size_t carved = 0;
    void* p = arenaBump(n, align, carved);
    if (!p) return nullptr;
    headerOf(p)->info = (static_cast<uint64_t>(carved) << 32) | kClsOpaque;
    g_largeBytes.fetch_add(carved, std::memory_order_relaxed);
    g_largeAllocs.fetch_add(1, std::memory_order_relaxed);
    return p;
}

// ── release ────────────────────────────────────────────────────────────────
void arenaRelease(void* p) noexcept {
    if (!p) return;
    if (!inArena(p)) { ::free(p); return; } // system heap — not ours

    Hdr* h = headerOf(p);
    if (h->magic != kMagic) { ::free(p); return; }

    const uint8_t cls = classOfHdr(h);
    if (cls < kSmallClasses) {
        pushSmall(cls, p);
        return;
    }
    if (cls == kClsLarge) {
        pushLarge(sizeOfHdr(h), p);
        return;
    }
    // kClsOpaque: deliberately dropped; over-aligned blocks are rare.
}

/// Bytes available on the volume that would hold the backing file.
size_t freeBytesIn(const std::string& directory) {
    struct statvfs vfs;
    if (statvfs(directory.c_str(), &vfs) != 0) return 0;
    return static_cast<size_t>(vfs.f_bavail) * static_cast<size_t>(vfs.f_frsize);
}

} // namespace detail

// ═══════════════════════════════════════════════════════════════════════════

bool installHeapArenaIn(const std::string& directory, size_t reserveBytes) {
    using namespace detail;
    if (g_active.load(std::memory_order_acquire)) return true;

    std::string dir = directory.empty() ? std::string("/tmp") : directory;
    if (!dir.empty() && dir.back() == '/') dir.pop_back();

    constexpr size_t kFloor = size_t(512) << 20;
    if (reserveBytes < kFloor) reserveBytes = kFloor;
    if (reserveBytes > (size_t(64) << 30)) reserveBytes = size_t(64) << 30;

    // Never reserve more than half the free space on the volume: the mapping is
    // backed by a real (if unlinked) file, and when the kernel needs to write a
    // dirty page back it must be able to. Without this headroom a full disk
    // turns into SIGBUS inside an unrelated allocation.
    size_t freeBytes = freeBytesIn(dir);
    if (freeBytes > 0) {
        size_t cap = freeBytes / 2;
        if (cap < (size_t(256) << 20)) {
            LOG_WARN("HeapArena", "Only " << (freeBytes >> 20)
                     << " MB free in " << dir << " — not installing the arena");
            return false;
        }
        if (reserveBytes > cap) {
            LOG_INFO("HeapArena", "Reservation reduced to " << (cap >> 20)
                     << " MB (free space in " << dir << ": " << (freeBytes >> 20) << " MB)");
            reserveBytes = cap;
        }
    }

    long ps = sysconf(_SC_PAGESIZE);
    size_t page = ps > 0 ? static_cast<size_t>(ps) : 16384;
    reserveBytes = (reserveBytes + page - 1) / page * page;

    std::string tmpl = dir + "/.maceverything-arena-XXXXXX";
    std::string path = tmpl;
    int fd = ::mkstemp(path.data());
    if (fd < 0) {
        LOG_WARN("HeapArena", "mkstemp in " << dir << " failed (errno=" << errno
                 << ") — using the system heap");
        return false;
    }
    // Unlink immediately: no directory entry to leak, and the mapping goes away
    // with the process even if it crashes.
    ::unlink(path.c_str());

    if (::ftruncate(fd, static_cast<off_t>(reserveBytes)) != 0) {
        LOG_WARN("HeapArena", "ftruncate(" << reserveBytes << ") failed (errno=" << errno
                 << ") — using the system heap");
        ::close(fd);
        return false;
    }

    // F_NOCACHE keeps the arena's own pages out of the unified buffer cache: the
    // index never re-reads them through the filesystem, so caching them would
    // only evict the files the user actually works with.
    ::fcntl(fd, F_NOCACHE, 1);

    void* m = ::mmap(nullptr, reserveBytes, PROT_READ | PROT_WRITE, MAP_SHARED, fd, 0);
    ::close(fd);
    if (m == MAP_FAILED) {
        LOG_WARN("HeapArena", "mmap(" << (reserveBytes >> 20) << " MB) failed (errno="
                 << errno << ") — using the system heap");
        return false;
    }

    g_base = static_cast<char*>(m);
    g_cap = reserveBytes;
    g_committed.store(0, std::memory_order_relaxed);
    for (size_t i = 0; i < kSmallClasses; i++) {
        g_small[i].head = nullptr;
        g_small[i].count = 0;
        g_small[i].lock.clear();
    }
    g_largeCount = 0;
    g_largeBin.lock.clear();
    g_pooledBytes.store(0);
    g_largeBytes.store(0);
    g_largeAllocs.store(0);
    g_arenaHits.store(0);
    g_systemFallbacks.store(0);

    g_active.store(true, std::memory_order_release);
    LOG_INFO("HeapArena", "Installed a " << (reserveBytes >> 20)
             << " MB sparse file-mapped arena in " << dir
             << "; heap pages no longer count toward phys_footprint");
    return true;
}

bool installHeapArena(size_t reserveBytes) {
    return installHeapArenaIn(std::string("/tmp"), reserveBytes);
}

void uninstallHeapArena() {
    using namespace detail;
    if (!g_active.exchange(false, std::memory_order_acq_rel)) return;
    if (g_base) ::munmap(g_base, g_cap);
    g_base = nullptr;
    g_cap = 0;
    g_committed.store(0);
}

bool heapArenaActive() { return detail::g_active.load(std::memory_order_acquire); }

HeapArenaStats heapArenaStats() {
    using namespace detail;
    HeapArenaStats s;
    s.reservedBytes     = g_cap;
    s.committedBytes    = g_committed.load(std::memory_order_relaxed);
    s.pooledBytes       = g_pooledBytes.load(std::memory_order_relaxed);
    s.largeBytes        = g_largeBytes.load(std::memory_order_relaxed);
    s.liveBytes         = s.committedBytes > s.pooledBytes
                            ? s.committedBytes - s.pooledBytes : 0;
    s.largeAllocs       = g_largeAllocs.load(std::memory_order_relaxed);
    s.arenaHits         = g_arenaHits.load(std::memory_order_relaxed);
    s.systemFallbacks   = g_systemFallbacks.load(std::memory_order_relaxed);
    return s;
}

} // namespace me

// ═══════════════════════════════════════════════════════════════════════════
//  Global replacement of the C++ allocation functions.
//
//  `malloc` / `free` are deliberately not replaced: the arena only owns the
//  pointers it handed out itself and passes everything else straight back to
//  libc, so mixing the two families stays safe. If the reservation runs out the
//  allocation silently falls back to the system heap.
// ═══════════════════════════════════════════════════════════════════════════

namespace {

inline void* arenaTry(size_t n, size_t align) {
    if (!me::heapArenaActive()) return nullptr;
    void* p = me::detail::arenaAllocate(n, align);
    if (!p) me::detail::g_systemFallbacks.fetch_add(1, std::memory_order_relaxed);
    return p;
}

inline void* systemAligned(size_t n, size_t align) {
    void* p = nullptr;
    if (::posix_memalign(&p, align, n ? n : 1) != 0) return nullptr;
    return p;
}

} // namespace

void* operator new(std::size_t n) {
    if (void* p = arenaTry(n, me::detail::kMinAlign)) return p;
    if (void* p = std::malloc(n ? n : 1)) return p;
    throw std::bad_alloc();
}

void* operator new[](std::size_t n) { return ::operator new(n); }

void* operator new(std::size_t n, const std::nothrow_t&) noexcept {
    if (void* p = arenaTry(n, me::detail::kMinAlign)) return p;
    return std::malloc(n ? n : 1);
}

void* operator new[](std::size_t n, const std::nothrow_t& t) noexcept {
    return ::operator new(n, t);
}

void* operator new(std::size_t n, std::align_val_t al) {
    size_t a = static_cast<size_t>(al);
    if (a < me::detail::kMinAlign) a = me::detail::kMinAlign;
    if (void* p = arenaTry(n, a)) return p;
    if (void* p = systemAligned(n, a)) return p;
    throw std::bad_alloc();
}

void* operator new[](std::size_t n, std::align_val_t al) { return ::operator new(n, al); }

void* operator new(std::size_t n, std::align_val_t al, const std::nothrow_t&) noexcept {
    size_t a = static_cast<size_t>(al);
    if (a < me::detail::kMinAlign) a = me::detail::kMinAlign;
    if (void* p = arenaTry(n, a)) return p;
    return systemAligned(n, a);
}

void* operator new[](std::size_t n, std::align_val_t al, const std::nothrow_t& t) noexcept {
    return ::operator new(n, al, t);
}

void operator delete(void* p) noexcept { me::detail::arenaRelease(p); }
void operator delete[](void* p) noexcept { me::detail::arenaRelease(p); }
void operator delete(void* p, std::size_t) noexcept { me::detail::arenaRelease(p); }
void operator delete[](void* p, std::size_t) noexcept { me::detail::arenaRelease(p); }
void operator delete(void* p, const std::nothrow_t&) noexcept { me::detail::arenaRelease(p); }
void operator delete[](void* p, const std::nothrow_t&) noexcept { me::detail::arenaRelease(p); }
void operator delete(void* p, std::align_val_t) noexcept { me::detail::arenaRelease(p); }
void operator delete[](void* p, std::align_val_t) noexcept { me::detail::arenaRelease(p); }
void operator delete(void* p, std::size_t, std::align_val_t) noexcept { me::detail::arenaRelease(p); }
void operator delete[](void* p, std::size_t, std::align_val_t) noexcept { me::detail::arenaRelease(p); }
