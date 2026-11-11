#pragma once
#include <cstdint>
#include <cstring>
#include <memory>
#include <string>
#include <string_view>
#include <vector>
#include <unordered_map>
#include <algorithm>

/// Contiguous memory pool for strings.
/// All strings are stored end-to-end in a single char buffer.
/// Each string is referenced by an Entry {offset, length}.
/// Supports append, tombstone (length=0), and compaction.
///
/// Copying is O(1)
/// --------------
/// A copy shares the underlying storage; the first write on either side clones
/// it. The index copies these pools in several places — the Phase 2 snapshot,
/// the compaction copy-on-write pass, the v6 snapshot — and each of those used
/// to duplicate the full text (the two name pools alone are ~106 MB for a
/// 2.16M-record index). Those copies are read-only views of data that is not
/// being modified, so duplicating it bought nothing.
///
/// The clone happens inside append()/tombstone()/loadRaw()/clear()/reserve(),
/// i.e. on exactly the calls that can change bytes. Readers — data(), length(),
/// view(), str(), rawBuffer(), entries() — never detach, so a shared pool stays
/// shared for as long as anyone only reads from it.
class StringPool {
public:
    struct Entry {
        uint32_t offset;
        uint16_t length;
    };

    StringPool() = default;
    StringPool(StringPool&&) = default;
    StringPool& operator=(StringPool&&) = default;
    StringPool(const StringPool&) = default;
    StringPool& operator=(const StringPool&) = default;

    /// Append a string to the pool. Returns the entry index.
    uint32_t append(const char* data, uint16_t len) {
        Storage& s = writable();
        uint32_t idx = static_cast<uint32_t>(s.entries.size());
        uint32_t off = static_cast<uint32_t>(s.buffer.size());
        s.buffer.insert(s.buffer.end(), data, data + len);
        s.entries.push_back({off, len});
        return idx;
    }

    /// Append from C string literal.
    uint32_t append(const char* s) {
        size_t len = std::strlen(s);
        return append(s, static_cast<uint16_t>(std::min<size_t>(len, UINT16_MAX)));
    }

    /// Append from std::string.
    uint32_t append(const std::string& s) {
        return append(s.data(), static_cast<uint16_t>(std::min<size_t>(s.size(), UINT16_MAX)));
    }

    /// Append from string_view.
    uint32_t append(std::string_view sv) {
        return append(sv.data(), static_cast<uint16_t>(std::min<size_t>(sv.size(), UINT16_MAX)));
    }

    /// Mark entry as tombstoned. Buffer space is not reclaimed.
    void tombstone(uint32_t idx) {
        if (idx < storage().entries.size()) {
            writable().entries[idx].length = 0;
        }
    }

    /// Pointer to the string data for entry idx.
    const char* data(uint32_t idx) const {
        const Storage& s = storage();
        return s.buffer.data() + s.entries[idx].offset;
    }

    /// Length of entry idx (0 if tombstoned).
    uint16_t length(uint32_t idx) const { return storage().entries[idx].length; }

    /// Whether entry idx is live (not tombstoned).
    bool isLive(uint32_t idx) const {
        const Storage& s = storage();
        return idx < s.entries.size() && s.entries[idx].length > 0;
    }

    /// Get a string_view for entry idx.
    std::string_view view(uint32_t idx) const {
        const Storage& s = storage();
        return {s.buffer.data() + s.entries[idx].offset, s.entries[idx].length};
    }

    /// Get a std::string copy for entry idx.
    std::string str(uint32_t idx) const {
        const Storage& s = storage();
        return std::string(s.buffer.data() + s.entries[idx].offset, s.entries[idx].length);
    }

    /// Raw contiguous buffer pointer. All strings are packed here.
    const char* rawBuffer() const { return storage().buffer.data(); }

    /// Total size of the raw buffer in bytes.
    size_t rawSize() const { return storage().buffer.size(); }

    /// Pointer to entries array.
    const Entry* entries() const { return storage().entries.data(); }

    /// Number of entries (including tombstoned).
    uint32_t entryCount() const { return static_cast<uint32_t>(storage().entries.size()); }

    /// Pre-allocate buffer and entry storage.
    void reserve(size_t totalBytes, size_t entryCount) {
        Storage& s = writable();
        s.buffer.reserve(totalBytes);
        s.entries.reserve(entryCount);
    }

    /// Bulk-load from a vector of strings. Clears existing content.
    void loadBulk(const std::vector<std::string>& strings) {
        clear();
        size_t totalLen = 0;
        for (const auto& str : strings) totalLen += str.size();
        // clear() left us owning a fresh, empty storage — write straight into it.
        Storage& s = writable();
        s.buffer.reserve(totalLen);
        s.entries.reserve(strings.size());
        for (const auto& str : strings) {
            uint16_t len = static_cast<uint16_t>(std::min<size_t>(str.size(), UINT16_MAX));
            s.buffer.insert(s.buffer.end(), str.data(), str.data() + len);
            s.entries.push_back({static_cast<uint32_t>(s.buffer.size() - len), len});
        }
    }

    /// Construct pool directly from raw binary data (copy-based bulk load).
    /// Used by v5 persistence to restore a StringPool from on-disk buffer+entries.
    void loadRaw(const char* buffer, size_t bufferSize,
                 const Entry* entries, uint32_t entryCount) {
        auto st = std::make_shared<Storage>();
        if (buffer && bufferSize) st->buffer.assign(buffer, buffer + bufferSize);
        if (entries && entryCount) st->entries.assign(entries, entries + entryCount);
        st_ = std::move(st);
    }

    /// Move-based bulk load (zero-copy from pre-read vectors).
    /// Used by v6 persistence for direct I/O without intermediate copies.
    void loadRaw(std::vector<char>&& buffer, std::vector<Entry>&& entries) {
        auto st = std::make_shared<Storage>();
        st->buffer = std::move(buffer);
        st->entries = std::move(entries);
        st_ = std::move(st);
    }

    /// Clear all entries and buffer.
    void clear() { st_ = std::make_shared<Storage>(); }

    /// True when this pool shares its storage with another pool (diagnostics).
    bool isShared() const { return st_ && st_.use_count() > 1; }

    /// Create a compacted copy containing only live entries matching liveMask.
    /// Defined after class body (CompactResult uses StringPool by value).
    struct CompactResult;
    CompactResult compact(const std::vector<bool>& liveMask) const;

private:
    struct Storage {
        std::vector<char> buffer;
        std::vector<Entry> entries;
    };

    /// Never null: an empty pool and a default-constructed pool both read from
    /// a shared empty storage, so no accessor needs a null check.
    std::shared_ptr<Storage> st_;

    static const Storage& emptyStorage() {
        static const Storage kEmpty;
        return kEmpty;
    }

    const Storage& storage() const { return st_ ? *st_ : emptyStorage(); }

    /// Storage that is safe to write to, cloning first if it is shared.
    Storage& writable() {
        if (!st_) st_ = std::make_shared<Storage>();
        else if (st_.use_count() > 1) st_ = std::make_shared<Storage>(*st_);
        return *st_;
    }
};

/// Result of compaction — defined outside class so StringPool is complete.
struct StringPool::CompactResult {
    StringPool compacted;
    std::unordered_map<uint32_t, uint32_t> remap; // old index -> new index
};

inline StringPool::CompactResult StringPool::compact(const std::vector<bool>& liveMask) const {
    CompactResult result;
    const Storage& s = storage();
    size_t liveBytes = 0;
    size_t liveCount = 0;
    for (uint32_t i = 0; i < s.entries.size(); i++) {
        if (i < liveMask.size() && liveMask[i] && s.entries[i].length > 0) {
            liveBytes += s.entries[i].length;
            liveCount++;
        }
    }
    result.compacted.reserve(liveBytes, liveCount);
    for (uint32_t i = 0; i < s.entries.size(); i++) {
        if (i < liveMask.size() && liveMask[i] && s.entries[i].length > 0) {
            uint32_t newIdx = result.compacted.append(
                s.buffer.data() + s.entries[i].offset, s.entries[i].length);
            result.remap[i] = newIdx;
        }
    }
    return result;
}
