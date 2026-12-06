// File mods (docs/MODS.md): <user>/mods/<mod>/files/... replaces or adds the disc file of the same
// path, the layout Dolphin's "Extract Entire Disc" writes (sys/ is ignored: the port's code is
// native). A mod without a files/ folder is read from its root. Mods load in name order; a later mod
// wins a path two mods both hold. A folder whose name starts with '.' or '_' is skipped (off).
// Served through Aurora's overlay files (aurora_dvd_overlay_files), so the game's DVDOpen, JKR
// archives and pc_assets.cpp all read the mod's copy. loadMods runs right after aurora_dvd_open.

#include "pc_internal.h"

#include <aurora/dvd.h>

#include <algorithm>
#include <cctype>
#include <cstdio>
#include <cstring>
#include <dirent.h>
#include <map>
#include <string>
#include <sys/stat.h>
#include <vector>

namespace pc {
namespace {

struct ModFile {
    std::string disc; // "/res/Msg/bmgres.arc"
    std::string host; // "<user>/mods/<mod>/files/res/Msg/bmgres.arc"
    size_t size;
};

std::vector<ModFile> sFiles;
int sModCount = 0;
std::string sRoot;
std::vector<ModInfo> sMods;

bool isDir(const std::string& path) {
    struct stat st{};
    return stat(path.c_str(), &st) == 0 && S_ISDIR(st.st_mode);
}

std::vector<std::string> listDir(const std::string& path) {
    std::vector<std::string> names;
    if (DIR* d = opendir(path.c_str())) {
        while (dirent* e = readdir(d)) {
            if (strcmp(e->d_name, ".") != 0 && strcmp(e->d_name, "..") != 0) names.emplace_back(e->d_name);
        }
        closedir(d);
    }
    std::sort(names.begin(), names.end());
    return names;
}

std::string lower(std::string s) {
    for (char& c : s) c = (char)tolower((unsigned char)c);
    return s;
}

// every regular file under host, keyed by its lower-case disc path (Aurora compares paths ignoring case);
// skipSys: a root-layout mod's sys/ (Dolphin's main.dol, boot.bin) is not a disc file
void walk(const std::string& host, const std::string& disc, std::map<std::string, ModFile>& out, bool skipSys = false) {
    for (const std::string& name : listDir(host)) {
        if (skipSys && lower(name) == "sys") continue;
        const std::string h = host + "/" + name;
        const std::string p = disc + "/" + name;
        struct stat st{};
        if (stat(h.c_str(), &st) != 0) continue;
        if (S_ISDIR(st.st_mode)) {
            walk(h, p, out);
        } else if (S_ISREG(st.st_mode)) {
            out[lower(p)] = ModFile{p, h, (size_t)st.st_size};
        }
    }
}

void* modOpen(void* userData) {
    const std::string& host = static_cast<const ModFile*>(userData)->host;
    if (FILE* f = fopen(host.c_str(), "rb")) return f;
    // The menu switched the mod off (<mod> -> _<mod>): this run keeps the files it started with.
    std::string off = host;
    off.insert(sRoot.size() + 1, 1, '_');
    return fopen(off.c_str(), "rb");
}

void modClose(void* handle) {
    fclose(static_cast<FILE*>(handle));
}

int64_t modRead(void* handle, uint8_t* buf, size_t len) {
    FILE* f = static_cast<FILE*>(handle);
    const size_t n = fread(buf, 1, len, f);
    return n == 0 && ferror(f) ? -1 : (int64_t)n;
}

int64_t modSeek(void* handle, int64_t offset, int32_t whence) {
    FILE* f = static_cast<FILE*>(handle);
    if (fseeko(f, (off_t)offset, whence) != 0) return -1;
    return (int64_t)ftello(f);
}

} // namespace

void loadMods(const char* userPath) {
    const std::string root = std::string(userPath) + "/mods";
    sRoot = root;
    std::map<std::string, ModFile> files;
    for (const std::string& mod : listDir(root)) {
        if (mod[0] == '.' || !isDir(root + "/" + mod)) continue;
        if (mod[0] == '_') {
            if (mod.size() > 1) sMods.push_back({mod.substr(1), false, false, 0});
            continue;
        }
        const std::string dir = root + "/" + mod;
        const std::string src = isDir(dir + "/files") ? dir + "/files" : dir;
        const size_t before = files.size();
        walk(src, "", files, src == dir);
        sModCount++;
        sMods.push_back({mod, true, true, files.size() - before});
        writef(STDERR_FILENO, "[cos] mods: %s (%zu files so far, +%zu)\n", mod.c_str(), files.size(),
               files.size() - before);
    }
    if (files.empty()) return;

    sFiles.reserve(files.size());
    for (auto& [key, file] : files) sFiles.push_back(std::move(file));
    std::vector<AuroraOverlayFile> overlay;
    overlay.reserve(sFiles.size());
    for (ModFile& f : sFiles) overlay.push_back({f.disc.c_str(), &f, f.size});

    static const AuroraOverlayCallbacks callbacks{modOpen, modClose, modRead, modSeek};
    aurora_dvd_overlay_callbacks(&callbacks);
    std::vector<s32> entry(overlay.size());
    aurora_dvd_overlay_files(overlay.data(), overlay.size(), entry.data());
    size_t added = 0;
    for (size_t i = 0; i < entry.size(); i++) {
        if (entry[i] < 0) {
            writef(STDERR_FILENO, "[cos] mods: %s refused by the DVD layer\n", sFiles[i].disc.c_str());
        } else if (entry[i] >= aurora_dvd_base_entry_count()) {
            added++;
        }
    }
    writef(STDERR_FILENO, "[cos] mods: %d mod(s), %zu file(s) (%zu new to the disc)\n", sModCount, sFiles.size(),
           added);
}

int modCount() {
    return sFiles.empty() ? 0 : sModCount;
}

const std::vector<ModInfo>& mods() {
    return sMods;
}

const std::string& modsPath() {
    return sRoot;
}

bool setModEnabled(size_t index, bool on) {
    if (index >= sMods.size() || sMods[index].enabled == on) return false;
    ModInfo& mod = sMods[index];
    const std::string active = sRoot + "/" + mod.name, off = sRoot + "/_" + mod.name;
    const bool ok = on ? rename(off.c_str(), active.c_str()) == 0 : rename(active.c_str(), off.c_str()) == 0;
    writef(STDERR_FILENO, "[cos] mods: %s %s%s\n", mod.name.c_str(), on ? "on" : "off", ok ? "" : " (rename failed)");
    if (ok) mod.enabled = on;
    return ok;
}

} // namespace pc
