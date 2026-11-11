#pragma once
#include <string>
#include <cstdlib>
#include <cerrno>
#include <cstdio>
#include <sys/stat.h>
#include <sys/utsname.h>
#include <sys/types.h>
#include <sys/sysctl.h>
#include <unistd.h>

/// Pure C++ path/OS utilities — no ObjC/Foundation dependency.
namespace PathUtils {

/// Get "~/Library/Application Support/com.maceverything.app" expanded.
///
/// This used to be ~/Library/Caches. That directory is treated by cleaner
/// utilities (Tencent Lemon, CleanMyMac, OnyX, ...) and by "erase caches"
/// maintenance scripts as disposable, so the whole index was deleted behind
/// the app's back on a regular basis. The next launch then found no base index
/// and rescanned the entire disk, which is where the multi-GB startup cost
/// came from. Application Support is the correct location for data an app
/// rebuilds expensively and expects to find again.
inline std::string getDefaultCachePath() {
    const char* home = std::getenv("HOME");
    if (!home) home = "/tmp";
    return std::string(home) + "/Library/Application Support/com.maceverything.app";
}

/// The pre-1.2 location, kept only so an existing index can be migrated in
/// place instead of being rebuilt from scratch once after the upgrade.
inline std::string getLegacyCachePath() {
    const char* home = std::getenv("HOME");
    if (!home) home = "/tmp";
    return std::string(home) + "/Library/Caches/com.maceverything.app";
}

/// Create `path` and every missing parent. Returns true if the directory
/// exists afterwards. Used to heal a wiped cache directory instead of failing
/// every write from then on.
inline bool ensureDirectory(const std::string& path) {
    if (path.empty()) return false;
    struct stat st;
    if (stat(path.c_str(), &st) == 0) return S_ISDIR(st.st_mode);
    // Walk up to the first existing ancestor and mkdir the rest top-down.
    size_t slash = path.find_last_of('/');
    if (slash != std::string::npos && slash > 0) {
        ensureDirectory(path.substr(0, slash));
    }
    if (mkdir(path.c_str(), 0700) == 0) return true;
    if (errno == EEXIST && stat(path.c_str(), &st) == 0) return S_ISDIR(st.st_mode);
    return false;
}

/// Whether `path` currently resolves to a directory.
inline bool directoryExists(const std::string& path) {
    if (path.empty()) return false;
    struct stat st;
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

/// Move one index file from the legacy location into the new one.
/// Returns true when `to` holds a usable copy afterwards.
inline bool migrateFile(const std::string& from, const std::string& to) {
    struct stat st;
    if (stat(to.c_str(), &st) == 0) return true;   // already migrated
    if (stat(from.c_str(), &st) != 0) return false; // nothing to migrate
    if (rename(from.c_str(), to.c_str()) == 0) return true;
    // rename() fails across filesystems; copy instead. A partly copied file is
    // harmless: the loader validates the header and CRC and falls back to a
    // full scan if it does not check out.
    FILE* in = fopen(from.c_str(), "rb");
    if (!in) return false;
    FILE* out = fopen(to.c_str(), "wb");
    if (!out) { fclose(in); return false; }
    char buf[1 << 16];
    size_t n;
    bool ok = true;
    while ((n = fread(buf, 1, sizeof(buf), in)) > 0) {
        if (fwrite(buf, 1, n, out) != n) { ok = false; break; }
    }
    if (ok && ferror(in)) ok = false;
    fclose(in);
    if (fclose(out) != 0) ok = false;
    if (ok) unlink(from.c_str());
    else    unlink(to.c_str());
    return ok;
}

/// One-time upgrade path: bring an index that lives in the legacy Caches
/// directory over to the new location so the first launch after the change
/// does not rescan the disk. Cheap when there is nothing to do (two stats).
inline void migrateLegacyCache(const std::string& newDir) {
    const std::string oldDir = getLegacyCachePath();
    if (newDir == oldDir || !directoryExists(oldDir)) return;
    ensureDirectory(newDir);
    static const char* kFiles[] = {
        "index.v6", "index.wal", "index.bin", "index.pages", "index.ptable",
        "content_index.bin", "content_index.wal",
    };
    for (const char* name : kFiles) {
        migrateFile(oldDir + "/" + name, newDir + "/" + name);
    }
    // Only removes the directory when it is empty; leftover files are left
    // alone rather than being deleted behind the user's back.
    rmdir(oldDir.c_str());
}

/// Get "~/Library/Logs/MacEverything" expanded.
inline std::string getDefaultLogPath() {
    const char* home = std::getenv("HOME");
    if (!home) home = "/tmp";
    return std::string(home) + "/Library/Logs/MacEverything";
}

/// Get macOS version string via sysctl (e.g. "15.3.0").
/// Uses ProductVersion from kern.osproductversion (macOS 10.13.4+).
inline std::string getOSVersionString() {
    // Try kern.osproductversion first (available macOS 10.13.4+)
    char buf[64] = {};
    size_t len = sizeof(buf);
    if (sysctlbyname("kern.osproductversion", buf, &len, nullptr, 0) == 0) {
        return std::string(buf);
    }
    // Fallback to uname
    struct utsname info;
    if (uname(&info) == 0) {
        return std::string(info.release);
    }
    return "unknown";
}

} // namespace PathUtils
