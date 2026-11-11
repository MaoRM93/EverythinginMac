import AppKit
import UniformTypeIdentifiers

// MARK: - Built-in icon table

/// Extension → artwork mapping for the result list.
///
/// The artwork lives in `Assets.xcassets/FileIcons` under the names
/// `fi_<iconname>` (plus `fi_generic` for the fallback). Everything here is
/// resolved offline — no LaunchServices lookup — so a third-party app that
/// hijacks a type's default handler cannot change what the result list shows.
///
/// Many extensions intentionally share one icon: the language is "what kind of
/// thing is this", not "which exact tool produced it". The table is generated
/// from `docs/research/fluent-preview/mapping.json`; regenerate both together
/// when adding a format.
enum FileIconTable {
    static let assetPrefix = "fi_"

    /// Icon name → the extensions it covers (32 icons over 299 extensions).
    private static let iconToExtensions: [String: [String]] = [
        "accdb": [
            "accdb", "mdb"
        ],
        "archive": [
            "7z", "bz2", "deb", "dmg", "gz", "img", "iso", "lz4",
            "lzma", "pkg", "rar", "rpm", "tar", "toast", "xz", "zst"
        ],
        "audio": [
            "aac", "aiff", "alac", "amr", "caf", "flac", "m4a", "m4b",
            "m4p", "mid", "midi", "mp3", "opus", "wav", "wma"
        ],
        "code": [
            "applescript", "asc", "asm", "astro", "bash", "bib", "bibtex", "c",
            "cc", "cfg", "cjs", "cls", "cmake", "conf", "cpp", "cs",
            "cxx", "dart", "editorconfig", "env", "fish", "geojson", "go", "gql",
            "gradle", "graphql", "gyp", "h", "hcl", "hh", "hpp", "ini",
            "java", "jl", "js", "json", "json5", "jsonc", "jsonl", "jsx",
            "kt", "kts", "latex", "log", "lua", "m", "mjs", "mk",
            "mm", "ndjson", "nfo", "patch", "php", "phtml", "pl", "pm",
            "proto", "py", "pyc", "pyi", "pyw", "r", "rake", "rb",
            "rs", "rst", "s", "scala", "scpt", "sh", "sol", "sql",
            "sty", "sv", "svelte", "swift", "tex", "tf", "toml", "ts",
            "tsx", "v", "vhd", "vue", "xsd", "yaml", "yml", "zsh"
        ],
        "contact": [
            "vcf"
        ],
        "csv": [
            "csv"
        ],
        "docx": [
            "doc", "docm", "docx"
        ],
        "dotx": [
            "dot", "dotx"
        ],
        "email": [
            "eml", "mbox", "msg"
        ],
        "exe": [
            "apk", "appimage", "com", "exe", "ipa", "mpkg", "msi"
        ],
        "font": [
            "eot", "otf", "ttc", "ttf", "woff", "woff2"
        ],
        "html": [
            "webarchive"
        ],
        "ipynb": [
            "ipynb"
        ],
        "link": [
            "magnet", "torrent", "url", "webloc"
        ],
        "md": [
            "markdown", "md", "mdx"
        ],
        "model": [
            "3mf", "blend", "blend1", "dwg", "dxf", "fbx", "glb", "gltf",
            "obj", "skp", "stl", "usdz"
        ],
        "pdf": [
            "pdf"
        ],
        "photo": [
            "arw", "bmp", "cr2", "cr3", "dng", "exr", "gif", "hdr",
            "heic", "heif", "icns", "ico", "jpeg", "jpg", "nef", "orf",
            "png", "psb", "psd", "raf", "rw2", "srw", "tga", "tif",
            "tiff", "webp"
        ],
        "potx": [
            "pot", "potm", "potx"
        ],
        "ppsx": [
            "pps", "ppsm", "ppsx"
        ],
        "pptx": [
            "ppt", "pptm", "pptx"
        ],
        "presentation": [
            "key", "keynote", "odp"
        ],
        "pub": [
            "pub"
        ],
        "rtf": [
            "azw", "azw3", "cb7", "cbr", "cbz", "djvu", "epub", "fb2",
            "ibooks", "lit", "mobi", "odt", "pages", "prc", "rtf"
        ],
        "spreadsheet": [
            "numbers", "ods", "tsv"
        ],
        "sysfile": [
            "a", "aab", "cer", "cert", "class", "crt", "db", "der",
            "dex", "dll", "dylib", "entitlements", "gpg", "jar", "lib", "lock",
            "mobileprovision", "p12", "pem", "pfx", "so", "sqlite", "sqlite3", "war",
            "wasm"
        ],
        "txt": [
            "ass", "changelog", "copying", "diff", "licence", "license", "plist", "properties",
            "readme", "srt", "ssa", "sub", "text", "textbundle", "todo", "txt",
            "vtt"
        ],
        "vector": [
            "afdesign", "afphoto", "ai", "cdr", "eps", "fig", "sketch", "svg",
            "xcf", "xd"
        ],
        "video": [
            "3gp", "aep", "avi", "flv", "m4v", "mkv", "mov", "mp4",
            "mpeg", "mpg", "ogg", "prproj", "rmvb", "vcd", "vob", "webm",
            "wmv"
        ],
        "xlsx": [
            "xls", "xlsb", "xlsm", "xlsx"
        ],
        "xml": [
            "xml", "xsl"
        ],
        "zip": [
            "zip"
        ]
    ]

    /// Flipped once at launch so a lookup is a single dictionary hit.
    static let iconNameForExtension: [String: String] = {
        var table: [String: String] = [:]
        table.reserveCapacity(320)
        for (icon, extensions) in iconToExtensions {
            for ext in extensions { table[ext] = icon }
        }
        return table
    }()

    /// Artwork name for an extension, or `nil` when it is outside the table.
    static func iconName(forExtension ext: String) -> String? {
        guard !ext.isEmpty else { return nil }
        return iconNameForExtension[ext]
    }

    static func assetName(forExtension ext: String) -> String? {
        guard let icon = iconName(forExtension: ext) else { return nil }
        return assetPrefix + icon
    }

    static let genericAssetName = assetPrefix + "generic"
}

// MARK: - Preferences

/// Display preference for the result list. Stored in UserDefaults so the
/// choice survives relaunch; defaults to `true`.
enum FileIconPreferences {
    static let defaultsKey = "FileIcons.useBuiltin"
    static let didChange = Notification.Name("MacEverythingFileIconStyleDidChange")

    static var usesBuiltinIcons: Bool {
        get {
            guard let stored = UserDefaults.standard.object(forKey: defaultsKey) as? Bool else {
                return true
            }
            return stored
        }
        set {
            UserDefaults.standard.set(newValue, forKey: defaultsKey)
            NotificationCenter.default.post(name: didChange, object: nil)
        }
    }
}

// MARK: - Alias detection

/// macOS has two kinds of "shortcut", and only one of them is a symlink:
///
/// * a symlink is a file whose *mode* is `S_IFLNK`; the indexer flags it as
///   type 3 and it can be recognised from the record alone;
/// * a Finder alias ("替身") is a **regular file** whose content is an alias
///   record. It reaches us as type 1/4, and its name carries the target name
///   plus a localised suffix (`三体.epub的替身`), so its `pathExtension` is
///   `epub的替身` — not `epub`. Copying or renaming one to `报告.pdf` makes it
///   look exactly like a PDF by name.
///
/// Aliases therefore need two questions answered: does the name end in an
/// alias suffix, and does the content type say `com.apple.alias-file`.
enum AliasFile {
    /// Suffixes Finder appends to an alias of a file / folder. Localised, so
    /// every installed language is listed; the English one is "alias".
    private static let nameSuffixes = ["的替身", " 替身", "的別名", " 別名", "alias", "Alias"]

    private static let aliasType = UTType("com.apple.alias-file")
    private static let symlinkType = UTType("public.symlink")

    /// Cheap name check — no disk access, so it can run for every row.
    static func isAliasByName(_ name: String) -> Bool {
        let stem = (name as NSString).deletingPathExtension
        for suffix in nameSuffixes where stem.hasSuffix(suffix) || name.hasSuffix(suffix) {
            return true
        }
        // `三体.epub的替身` → pathExtension is `epub的替身`, which never matches a
        // real extension. Treat an extension containing CJK as an alias marker
        // only when the file itself confirms it (see `isAliasFile`).
        return false
    }

    /// Authoritative check — one stat-less resource fetch per distinct path,
    /// memoised by the icon cache.
    static func isAliasFile(_ path: String) -> Bool {
        let url = URL(fileURLWithPath: path)
        guard let values = try? url.resourceValues(forKeys: [.contentTypeKey]) else {
            return false
        }
        return values.contentType == aliasType
    }

    static func isSymlink(_ path: String) -> Bool {
        let url = URL(fileURLWithPath: path)
        guard let values = try? url.resourceValues(forKeys: [.contentTypeKey]) else {
            return false
        }
        return values.contentType == symlinkType
    }
}

// MARK: - Cache

/// Icon provider for the result list.
///
/// Resolution order, first hit wins:
/// 1. symlinks and Finder aliases — one shared "shortcut" glyph each, because
///    a shortcut's shape matters more than the file it points at;
/// 2. app bundles, which carry their own artwork;
/// 3. built-in artwork keyed by extension — offline, immune to icon hijacking;
/// 4. the system `UTType` icon, for extensions outside the table (files only);
/// 5. the folder glyph for directories;
/// 6. `fi_generic` for everything else — never the folder glyph, which is what
///    made directory-shaped `.epub` packages look like folders.
final class FileIconCache {
    static let shared = FileIconCache()

    private let cache = NSCache<NSString, NSImage>()

    /// Memo for the content-type probe. It cannot live in `cache` because that
    /// one is keyed by extension, and the whole point of the probe is that the
    /// extension says nothing.
    private let aliasProbe = NSCache<NSString, NSNumber>()

    private init() {
        cache.countLimit = 1200
        NotificationCenter.default.addObserver(
            forName: FileIconPreferences.didChange,
            object: nil,
            queue: .main
        ) { [weak self] _ in
            self?.cache.removeAllObjects()
        }
    }

    /// Dedicated artwork for symlinks. macOS draws a generic document glyph
    /// with a small arrow badge, which reads as an unfinished icon in a list.
    private static let shortcutIcon: NSImage? = NSImage(named: "ShortcutIcon")

    /// Artwork for Finder aliases — the same sheet of paper with the classic
    /// curved alias arrow, so the two shortcut kinds read as siblings.
    private static let aliasIcon: NSImage? = NSImage(named: "AliasIcon") ?? shortcutIcon

    /// Size applied to system-drawn icons, matching the historical behaviour.
    private static let workspaceSize = NSSize(width: 32, height: 32)

    // MARK: Public API

    func icon(for item: FileItem) -> NSImage {
        // Symlinks are their own visual category; every one shares an icon.
        if item.type == 3, let shortcut = Self.shortcutIcon {
            return shortcut
        }

        let fullPath = item.path + "/" + item.name

        // Finder aliases arrive as ordinary regular files, so they can only be
        // told apart by name suffix or by content type. A folder alias keeps
        // its plain name and has no extension at all (`院会工作`), so the name
        // filter cannot see it — the content-type probe is what settles those.
        if item.type == 1 || item.type == 4,
           Self.looksLikeAlias(name: item.name) || (item.name as NSString).pathExtension.isEmpty,
           isAlias(fullPath) {
            return aliasIconOrFallback(forPath: fullPath)
        }

        // App bundles carry their own artwork; a shared glyph would be wrong.
        if item.name.hasSuffix(".app") {
            return cached("app:" + fullPath) {
                let image = NSWorkspace.shared.icon(forFile: fullPath)
                image.size = Self.workspaceSize
                return image
            }
        }

        let ext = (item.name as NSString).pathExtension.lowercased()

        // Layer 1 — built-in artwork. Applies to directories too: an
        // uncompressed `.epub` package is a directory on disk but is still an
        // ebook to the person searching for it.
        if FileIconPreferences.usesBuiltinIcons, let builtin = builtinIcon(forExtension: ext) {
            return builtin
        }

        // Layer 2 — system type icon, for the long tail outside the table.
        if item.type == 1 || item.type == 4, let uti = Self.uti(forExtension: ext) {
            return cached("uti:" + uti.identifier) { self.typeIcon(uti) }
        }

        // Layer 3 — directories.
        if item.type == 2 || item.type == 5 {
            return folderIcon()
        }

        // Layer 4 — unknown file.
        return genericIcon()
    }

    func icon(forPath path: String) -> NSImage {
        // Content search only has a path, so both shortcut kinds are detected
        // from the file itself rather than from an index record.
        let lastComponent = (path as NSString).lastPathComponent
        if Self.looksLikeAlias(name: lastComponent)
            || (lastComponent as NSString).pathExtension.isEmpty,
           isAlias(path) {
            return aliasIconOrFallback(forPath: path)
        }
        if AliasFile.isSymlink(path), let shortcut = Self.shortcutIcon {
            return shortcut
        }

        let ext = (path as NSString).pathExtension.lowercased()

        if path.hasSuffix(".app") {
            return cached("app:" + path) {
                let image = NSWorkspace.shared.icon(forFile: path)
                image.size = Self.workspaceSize
                return image
            }
        }

        if FileIconPreferences.usesBuiltinIcons, let builtin = builtinIcon(forExtension: ext) {
            return builtin
        }

        if let uti = Self.uti(forExtension: ext) {
            return cached("uti:" + uti.identifier) { self.typeIcon(uti) }
        }

        var isDirectory: ObjCBool = false
        if FileManager.default.fileExists(atPath: path, isDirectory: &isDirectory), isDirectory.boolValue {
            return folderIcon()
        }
        return genericIcon()
    }

    // MARK: Shortcut helpers

    /// Name-only pre-filter: alias suffixes are recognisable without touching
    /// the disk, and an extension that cannot exist (it contains CJK) is only
    /// plausible on an alias. Anything else needs the content type.
    private static func looksLikeAlias(name: String) -> Bool {
        if AliasFile.isAliasByName(name) { return true }
        let ext = (name as NSString).pathExtension
        guard !ext.isEmpty else { return false }
        // `epub的替身`, `txt的替身` … no real format has non-ASCII letters here.
        return ext.unicodeScalars.contains { $0.value > 0x2E7F }
    }

    /// Content-type probe, memoised per path. Only runs for names the cheap
    /// filter flagged or that have no extension at all, so the cost is a
    /// handful of `resourceValues` calls per search, not one per row.
    private func isAlias(_ path: String) -> Bool {
        let key = path as NSString
        if let hit = aliasProbe.object(forKey: key) { return hit.boolValue }
        let value = AliasFile.isAliasFile(path)
        aliasProbe.setObject(NSNumber(value: value), forKey: key)
        return value
    }

    /// Confirm the guess before showing the alias glyph; a file that merely
    /// looks odd should still get its normal icon. Directories fall back to the
    /// folder glyph, not to the generic document one.
    private func aliasIconOrFallback(forPath path: String) -> NSImage {
        if let alias = Self.aliasIcon {
            return alias
        }
        let ext = (path as NSString).pathExtension.lowercased()
        if FileIconPreferences.usesBuiltinIcons, let builtin = builtinIcon(forExtension: ext) {
            return builtin
        }
        var isDirectory: ObjCBool = false
        if FileManager.default.fileExists(atPath: path, isDirectory: &isDirectory), isDirectory.boolValue {
            return folderIcon()
        }
        return genericIcon()
    }

    // MARK: Layers

    private func builtinIcon(forExtension ext: String) -> NSImage? {
        guard let name = FileIconTable.assetName(forExtension: ext) else { return nil }
        return cached("builtin:" + ext) {
            // Asset catalogue images keep their native point size; every call
            // site draws them with `.resizable()`, so no resize is needed here.
            NSImage(named: name) ?? self.genericIconUncached()
        }
    }

    private func folderIcon() -> NSImage {
        cached("dir:") {
            let image = NSWorkspace.shared.icon(for: .folder)
            image.size = Self.workspaceSize
            return image
        }
    }

    private func genericIcon() -> NSImage {
        cached("builtin:__generic__") { self.genericIconUncached() }
    }

    private func genericIconUncached() -> NSImage {
        NSImage(named: FileIconTable.genericAssetName)
            ?? NSWorkspace.shared.icon(for: .data)
    }

    /// System icon for a type, rejected when it is indistinguishable from the
    /// generic document glyph — that is exactly the shape a hijacker's icon
    /// takes when it registers itself for `public.data`.
    private func typeIcon(_ uti: UTType) -> NSImage {
        let image = NSWorkspace.shared.icon(for: uti)
        if let data = image.tiffRepresentation,
           data.hashValue == Self.genericDocumentSignature {
            return genericIconUncached()
        }
        image.size = Self.workspaceSize
        return image
    }

    private static let genericDocumentSignature: Int = {
        NSWorkspace.shared.icon(for: .data).tiffRepresentation?.hashValue ?? 0
    }()

    private static func uti(forExtension ext: String) -> UTType? {
        guard !ext.isEmpty, let uti = UTType(filenameExtension: ext), uti != .item else {
            return nil
        }
        return uti
    }

    // MARK: Cache plumbing

    private func cached(_ key: String, _ make: () -> NSImage) -> NSImage {
        let nsKey = key as NSString
        if let hit = cache.object(forKey: nsKey) { return hit }
        let image = make()
        cache.setObject(image, forKey: nsKey)
        return image
    }
}
