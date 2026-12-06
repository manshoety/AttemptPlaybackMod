#pragma once
#include <vector>
#include "apx_binary_io.hpp"
#include <filesystem>
#include "geode6_path_compat.hpp"
#include "types.hpp"
#include "apx_format.hpp"
#include <Geode/binding/PlayerObject.hpp>

bool writeAPXPracticePath(apxio::Writer& os, const PracticePath& path);
bool readAPXPracticePath(apxio::Reader& in, uint32_t chunkSize, PracticePath& path, bool* outUsedLegacy = nullptr);
bool writeAPXAttemptCompact(apxio::Writer& out, Attempt const& attempt);
bool readAPXAttemptCompact(apxio::Reader& in, uint32_t chunkSize, Attempt& attempt, bool* outUsedLegacy = nullptr);

bool loadAPXFileWithMigration(std::filesystem::path const& path, std::vector<Attempt>& attemptsOut, PracticePath& practicePathOut, bool rewriteLegacy = true);
bool saveAPXFileCurrent(std::filesystem::path const& path, std::vector<Attempt> const& attempts, PracticePath const& practicePath);
bool replaceAPXFileSafely_(std::filesystem::path const& tmpPath, std::filesystem::path const& finalPath);

bool scanAPXFileCatalog(std::filesystem::path const& path, APXCatalogScanResult& out, bool useCache = true);
bool readAPXRepairAttempt(apxio::Reader& in, uint32_t size, APXAttemptDiskInfo& entry, bool& discard);
bool loadAPXAttemptByCatalogEntry(
    apxio::Reader& in,
    APXAttemptDiskInfo const& entry,
    Attempt& attemptOut,
    bool* outUsedLegacy = nullptr
);
bool loadAPXAttemptByCatalogEntry(
    std::filesystem::path const& path,
    APXAttemptDiskInfo const& entry,
    Attempt& attemptOut,
    bool* outUsedLegacy = nullptr
);

void clearAPXWavePointThisFrameBits(Attempt& attempt);
void clearAPXWavePointThisFrameBits(std::vector<Attempt>& attempts);

// Core flag encoding - works with any uint8_t flags field
static inline uint8_t flagsFromFrame_(Frame const& f) {
    uint8_t b = 0;
    b |= (f.upsideDown         ? 1<<0 : 0);
    b |= (f.hold               ? 1<<1 : 0);
    b |= (f.holdL              ? 1<<2 : 0);
    b |= (f.holdR              ? 1<<3 : 0);
    b |= (f.isDashing          ? 1<<4 : 0);
    b |= (f.wavePointThisFrame ? 1<<5 : 0);
    b |= (f.isVisible          ? 1<<6 : 0);
    return b;
}

inline void flagsFromFrame_(Frame const& f, APXFrame& s) {
    s.flags = flagsFromFrame_(f);
}

inline void frameFromFlags_(uint8_t flags, Frame& d) {
    d.upsideDown         = (flags & (1 << 0)) != 0;
    d.hold               = (flags & (1 << 1)) != 0;
    d.holdL              = (flags & (1 << 2)) != 0;
    d.holdR              = (flags & (1 << 3)) != 0;
    d.isDashing          = (flags & (1 << 4)) != 0;
    d.wavePointThisFrame = (flags & (1 << 5)) != 0;
    d.isVisible          = (flags & (1 << 6)) != 0;
}

inline void frameFromFlags_(APXFrame const& s, Frame& d) {
    frameFromFlags_(s.flags, d);
}

