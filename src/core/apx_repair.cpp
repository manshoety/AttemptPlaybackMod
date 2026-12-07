#include "apx_repair.hpp"
#include "apx_io.hpp"
#include "apx_catalog_cache.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <climits>
#include <string_view>
#include <unordered_map>
#include <unordered_set>

namespace {
struct TempFile {
    std::filesystem::path path;
    bool owned = false;
    ~TempFile() { if (owned) { std::error_code ec; std::filesystem::remove(path, ec); } }
};
bool regularFile_(std::filesystem::path const& path, bool& exists) {
    std::error_code ec;
    auto st = std::filesystem::symlink_status(path, ec);
    if (ec && ec != std::errc::no_such_file_or_directory) return false;
    exists = std::filesystem::exists(st);
    return !exists || std::filesystem::is_regular_file(st); // no symlinks or special files
}
// Crashed merge could leave staging file, don't delete or reuse
bool chooseMergeTemp_(TempFile& temp, const char* suffix) {
    auto base = temp.path; base += suffix;
    for (int i = 0; i < 100; ++i) {
        auto candidate = base;
        if (i) candidate += "." + std::to_string(i);
        bool exists = false;
        if (!regularFile_(candidate, exists)) continue;
        if (!exists) { temp.path = std::move(candidate); return true; }
    }
    return false;
}
bool sameBytes_(apxio::Reader& a, uint64_t ao, apxio::Reader& b, uint64_t bo, uint64_t count) {
    std::array<char, 16384> x{}, y{};
    a.seekg(static_cast<int64_t>(ao)); b.seekg(static_cast<int64_t>(bo));
    if (!a || !b) return false;
    while (count) {
        auto n = static_cast<size_t>(std::min<uint64_t>(count, x.size()));
        a.read(x.data(), n); b.read(y.data(), n);
        if (!a || !b || std::memcmp(x.data(), y.data(), n)) return false;
        count -= n;
    }
    return true;
}

bool exactFileCopy_(std::filesystem::path const& a, std::filesystem::path const& b) {
    apxio::Reader x(a), y(b);
    return x && y && x.remaining() == y.remaining() && sameBytes_(x, 0, y, 0, x.remaining());
}
bool copyRange_(apxio::Reader& in, apxio::Writer& out, uint64_t offset, uint64_t count) {
    std::array<char, 32768> buffer{};
    in.seekg(static_cast<int64_t>(offset));
    while (count && in && out) {
        auto n = static_cast<size_t>(std::min<uint64_t>(count, buffer.size()));
        in.read(buffer.data(), n);
        if (!in) return false;
        out.write(buffer.data(), n);
        count -= n;
    }
    return in && out && count == 0;
}
bool identityMatches_(std::filesystem::path const& p, APXCatalogFileIdentity const& expected) {
    APXCatalogFileIdentity now{};
    return getAPXCatalogFileIdentity(p, now) && now == expected;
}
}


static bool backupFile_(std::filesystem::path const& path, std::filesystem::path& backup, std::string& error, const char* suffix) {
    backup.clear();
    bool exists = false;
    if (path.empty() || !regularFile_(path, exists) || !exists) {
        error = "Recording is not a regular file.";
        return false;
    }
    const auto stamp = std::chrono::system_clock::now().time_since_epoch().count();
    for (int i = 0; i < 100; ++i) {
        auto candidate = path;
        candidate += std::string(suffix) + std::to_string(stamp) + "-" + std::to_string(i) + ".bak";
        bool occupied = false;
        if (!regularFile_(candidate, occupied)) { error = "Unsafe backup destination."; return false; }
        if (occupied) continue;
        TempFile staged{candidate}; staged.path += ".copying";
        if (!regularFile_(staged.path, occupied)) { error = "Unsafe backup temporary file."; return false; }
        if (occupied) continue;
        apxio::Reader in(path);
        apxio::Writer out(staged.path, apxio::Mode::CreateNew);
        if (!out) { error = "Could not create backup temporary file: " + out.error(); return false; }
        staged.owned = true;
        if (!in || !copyRange_(in, out, 0, in.remaining())) { error = "Could not copy original recording."; return false; }
        in.close(); out.close();
        if (!exactFileCopy_(path, staged.path)) { error = "Backup verification failed."; return false; }
        if (!regularFile_(candidate, occupied) || occupied) { error = "Backup destination is occupied."; return false; }
        std::error_code ec;
        std::filesystem::rename(staged.path, candidate, ec);
        if (ec) { error = ec.message(); return false; }
        staged.owned = false;
        backup = std::move(candidate);
        return true;
    }
    error = "Could not find an unused backup name.";
    return false;
}

bool backupAPXFile(std::filesystem::path const& path, std::filesystem::path& backup, std::string& error) {
    return backupFile_(path, backup, error, ".corrupt-");
}


static bool buildRepairedCopy_(std::filesystem::path const& path,
    std::filesystem::path const& temp, std::string& detail, bool allowClean) {
    auto fail = [&](std::string message) { detail = std::move(message); return false; };
    APXCatalogFileIdentity original{};
    if (!getAPXCatalogFileIdentity(path, original)) return fail("Could not read recording identity.");
    apxio::Reader in(path);
    APXHeader header{};
    in.read(reinterpret_cast<char*>(&header), sizeof(header));
    if (!in || std::memcmp(header.magic, "APX2", 4) || header.version != kAPXVersion)
        return fail("Unsupported or unreadable APX header.");

    struct Record {
        uint64_t offset;
        uint32_t size;
        int serial; // -1 for PATH
        bool practice;
        bool discard;
        int newSerial;
    };
    std::vector<Record> records;
    std::unordered_set<int> references, discarded, missingReferences;
    std::unordered_map<int, size_t> practiceOccurrences;
    uint32_t maxSerial = 0;
    size_t kept = 0, removed = 0, renumbered = 0;
    size_t repairedSnapshots = 0, removedSessions = 0, disabledRoutes = 0;
    size_t removedReferences = 0, removedSegments = 0;
    uint64_t zeroBytes = 0;
    std::array<char, 32 * 1024> buffer{};

    // First pass: only accept fully validated chunks or the exact known corruptions
    while (in.remaining()) {
        const auto offset = static_cast<uint64_t>(in.tellg());
        uint32_t type = 0, size = 0;
        in.read(reinterpret_cast<char*>(&type), sizeof(type));
        in.read(reinterpret_cast<char*>(&size), sizeof(size));
        if (!in) return fail("Incomplete chunk header.");
        if (type == 0 && size == 0) {
            // Skip only a contiguous zero region at a chunk boundary
            bool found = false;
            while (in.remaining()) {
                const auto pos = in.tellg();
                const auto n = static_cast<size_t>(std::min<uint64_t>(buffer.size(), in.remaining()));
                in.read(buffer.data(), n);
                if (!in) return fail("Could not read zero gap.");
                auto first = std::find_if(buffer.begin(), buffer.begin() + n, [](char c) { return c != 0; });
                if (first != buffer.begin() + n) {
                    in.seekg(pos + (first - buffer.begin()));
                    if (!in) return fail("Could not seek past zero gap.");
                    found = true;
                    break;
                }
            }
            if (!found) return fail("Zero gap does not end at a complete chunk.");
            zeroBytes += static_cast<uint64_t>(in.tellg()) - offset;
            continue;
        }
        if (size > apxio::kMaxChunkBytes || size > in.remaining() || records.size() >= apxio::kMaxCatalogEntries)
            return fail("Invalid chunk size or too many chunks.");
        if (type == kChunk_ATT3) {
            APXAttemptDiskInfo entry{};
            bool drop = false;
            if (!readAPXRepairAttempt(in, size, entry, drop))
                return fail("Unrecognized damaged ATT3 at offset " + std::to_string(offset) + ".");
            maxSerial = std::max(maxSerial, static_cast<uint32_t>(entry.serial));
            records.push_back({offset, size, entry.serial, entry.practiceAttempt, drop, entry.serial});
            if (drop) { discarded.insert(entry.serial); ++removed; }
            else {
                if (entry.practiceAttempt) ++practiceOccurrences[entry.serial];
                ++kept;
            }
        } else if (type == kChunk_PATH) {
            PracticePath snapshot;
            bool legacy = false;
            if (!readAPXPracticePath(in, size, snapshot, &legacy) || legacy)
                return fail("Invalid or unsupported practice snapshot.");
            for (auto const& session : snapshot.sessions) {
                for (int serial : session.allAttemptSerials) references.insert(serial);
                for (auto const& segment : session.segments) references.insert(segment.ownerSerial);
            }
            records.push_back({offset, size, -1, false, false, -1});
        } else return fail("Unknown chunk at offset " + std::to_string(offset) + ".");
        if (!in || static_cast<uint64_t>(in.tellg()) != offset + 8 + size)
            return fail("Chunk did not end at its declared boundary.");
    }
    for (int serial : references) {
        const auto count = practiceOccurrences[serial];
        if (count > 1 || (count == 1 && discarded.count(serial)))
            return fail("Ambiguous practice attempt reference " + std::to_string(serial) + ".");
        if (count == 0) {
            if (serial <= 0) return fail("Invalid practice attempt reference " + std::to_string(serial) + ".");
            missingReferences.insert(serial);
        }
    }
    for (auto const& record : records) {
        if (!record.discard && missingReferences.count(record.serial))
            return fail("Practice reference points to a non-practice attempt " + std::to_string(record.serial) + ".");
    }
    // Reserve IDs referenced by PATH for their unique practice owner
    std::unordered_set<int> seen = references;
    for (auto& record : records) {
        if (record.serial < 0 || record.discard) continue;
        if (record.practice && references.count(record.serial)) continue;
        if (seen.insert(record.serial).second) continue;
        if (maxSerial >= static_cast<uint32_t>(INT_MAX - 1)) return fail("Attempt ID space exhausted.");
        record.newSerial = static_cast<int>(++maxSerial);
        ++renumbered;
    }
    if (!allowClean && !removed && !zeroBytes && !renumbered && missingReferences.empty()) return fail("No recognized corruption to repair.");

    // Stream surviving chunks
    apxio::Writer out(temp, apxio::Mode::CreateNew);
    if (!out) return fail("Could not create repair temporary file: " + out.error());
    struct Cleanup {
        std::filesystem::path path;
        apxio::Writer& writer;
        bool keep = false;
        ~Cleanup() { writer.close(); if (!keep) { std::error_code ec; std::filesystem::remove(path, ec); } }
    } cleanup{temp, out};
    auto writeFailed = [&] { out.close(); return fail("Could not write repair temporary file."); };
    out.write(reinterpret_cast<char const*>(&header), sizeof(header));
    uint64_t expectedBytes = sizeof(header);
    for (auto const& record : records) {
        if (record.discard) continue;
        if (record.serial < 0 && !missingReferences.empty()) {
            // Process one PATH at a time
            in.seekg(static_cast<int64_t>(record.offset + 8));
            PracticePath snapshot;
            bool legacy = false;
            if (!readAPXPracticePath(in, record.size, snapshot, &legacy) || legacy ||
                static_cast<uint64_t>(in.tellg()) != record.offset + 8 + record.size)
                return fail("Could not reread practice snapshot during repair.");

            bool changed = false;
            auto pruneSession = [&](PracticeSession& session) {
                auto& ids = session.allAttemptSerials;
                auto& segments = session.segments;
                const auto oldIds = ids.size();
                const auto oldSegments = segments.size();
                std::erase_if(ids, [&](int id) { return missingReferences.count(id) != 0; });
                std::erase_if(segments, [&](PracticeSegment const& seg) {
                    return missingReferences.count(seg.ownerSerial) != 0;
                });
                const bool lostSegment = segments.size() != oldSegments;
                if (ids.size() == oldIds && !lostSegment) return false;
                changed = true;
                removedReferences += oldIds - ids.size();
                removedSegments += oldSegments - segments.size();
                if (ids.empty() && segments.empty()) {
                    ++removedSessions;
                    return true;
                }
                if (lostSegment) {
                    // Don't use composite with holes as a playable route
                    std::unordered_set<int> members(ids.begin(), ids.end());
                    for (auto const& seg : segments) {
                        if (members.insert(seg.ownerSerial).second) ids.push_back(seg.ownerSerial);
                    }
                    segments.clear();
                    session.completed = false;
                    session.frozen = true;
                    session.startY = 0.f;
                    session.updateSpan();
                    ++disabledRoutes;
                }
                return false;
            };
            // Compact
            auto dest = snapshot.sessions.begin();
            for (auto it = snapshot.sessions.begin(); it != snapshot.sessions.end(); ++it) {
                if (pruneSession(*it)) continue;
                if (dest != it) *dest = std::move(*it);
                ++dest;
            }
            snapshot.sessions.erase(dest, snapshot.sessions.end());
            if (changed) {
                auto hasSession = [&](int id) {
                    return std::any_of(snapshot.sessions.begin(), snapshot.sessions.end(),
                        [&](PracticeSession const& s) { return s.sessionId == id; });
                };
                if (snapshot.sessions.empty()) snapshot.clear();
                else {
                    if (!hasSession(snapshot.activeSessionId))
                        snapshot.activeSessionId = snapshot.sessions.front().sessionId;
                    if (!hasSession(snapshot.selectedSessionId))
                        snapshot.selectedSessionId = snapshot.activeSessionId;
                    if (auto* active = snapshot.activeSession(); active && active->frozen)
                        snapshot.frozen = true;
                }
                uint64_t payloadBytes = sizeof(APXPathHeaderV2);
                for (auto const& s : snapshot.sessions) {
                    payloadBytes += sizeof(APXSessionHeaderV5_) +
                        uint64_t(s.allAttemptSerials.size()) * sizeof(int32_t) +
                        uint64_t(s.segments.size()) * sizeof(APXSegmentV5_);
                }
                if (!writeAPXPracticePath(out, snapshot)) return writeFailed();
                expectedBytes += 8 + payloadBytes;
                ++repairedSnapshots;
                continue;
            }
        }
        in.seekg(static_cast<int64_t>(record.offset));
        uint64_t left = uint64_t(record.size) + 8;
        if (record.serial >= 0 && record.newSerial != record.serial) {
            in.read(buffer.data(), 8);
            out.write(buffer.data(), 8);
            const uint32_t serial = static_cast<uint32_t>(record.newSerial);
            out.write(reinterpret_cast<char const*>(&serial), sizeof(serial));
            in.seekg(sizeof(serial), apxio::Origin::Current);
            left -= 12;
        }
        while (left && in && out) {
            const auto n = static_cast<size_t>(std::min<uint64_t>(left, buffer.size()));
            in.read(buffer.data(), n);
            if (!in) break;
            out.write(buffer.data(), n);
            left -= n;
        }
        if (!in || !out || left) return writeFailed();
        expectedBytes += uint64_t(record.size) + 8;
    }
    if (!out || out.position() != expectedBytes) return writeFailed();
    out.close();
    in.close();
    std::error_code ec;
    if (std::filesystem::file_size(temp, ec) != expectedBytes || ec) return fail("Repair output size mismatch.");
    APXCatalogScanResult verified{};
    if (!scanAPXFileCatalog(temp, verified, false) || verified.loadedLegacy || verified.sawLegacyAttemptChunks ||
        verified.attempts.size() != kept) return fail("Repaired recording failed native validation.");
    // Check final snapshot against native catalog
    std::unordered_set<int> verifiedIds, verifiedPracticeIds;
    for (auto const& entry : verified.attempts) {
        if (!verifiedIds.insert(entry.serial).second) return fail("Duplicate ID after repair.");
        if (entry.practiceAttempt) verifiedPracticeIds.insert(entry.serial);
    }
    for (auto const& session : verified.practicePath.sessions) {
        for (int serial : session.allAttemptSerials)
            if (!verifiedPracticeIds.count(serial)) return fail("Missing practice reference after repair.");
        for (auto const& seg : session.segments)
            if (!verifiedPracticeIds.count(seg.ownerSerial)) return fail("Missing practice segment owner after repair.");
    }
    APXCatalogFileIdentity current{};
    if (!getAPXCatalogFileIdentity(path, current) || current != original) return fail("Original recording changed during repair.");
    detail = "Recovered " + std::to_string(kept) + " attempts; removed " + std::to_string(removed) +
        " invalid origin attempts and " + std::to_string(zeroBytes) + " zero bytes; reassigned " +
        std::to_string(renumbered) + " duplicate IDs; pruned " +
        std::to_string(missingReferences.size()) + " missing practice IDs across " +
        std::to_string(repairedSnapshots) + " snapshots (" +
        std::to_string(removedReferences) + " membership entries, " +
        std::to_string(removedSegments) + " missing segments, " +
        std::to_string(removedSessions) + " empty sessions, " +
        std::to_string(disabledRoutes) + " incomplete routes disabled).";
    cleanup.keep = true;
    return true;
}


bool repairAPXFile(std::filesystem::path const& path, std::string& detail) {
    bool exists = false;
    APXCatalogFileIdentity original{};
    if (!regularFile_(path, exists) || !exists || !getAPXCatalogFileIdentity(path, original)) {
        detail = "Could not read original recording identity."; return false;
    }
    TempFile temp{path}; temp.path += ".repair.tmp";
    if (!buildRepairedCopy_(path, temp.path, detail, false)) return false;
    temp.owned = true;
    std::filesystem::path backup;
    std::string error;
    // Don't import repaired histories after deletion
    if (!identityMatches_(path, original) || !backupFile_(path, backup, error, ".repaired-") ||
        !identityMatches_(path, original)) {
        detail = "Could not verify original backup: " + error; return false;
    }
    if (!replaceAPXFileSafely_(temp.path, path)) {
        detail = "Could not install repaired recording. Backup preserved."; return false;
    }
    temp.owned = false;
    detail += " Original backup: " + attemptplayback::pathcompat::toUtf8(backup.filename());
    return true;
}

namespace {
// Catalog scans validate frame encoding without full RAM decode
bool validCatalog_(APXCatalogScanResult const& scan) {
    if (scan.loadedLegacy || scan.sawLegacyAttemptChunks) return false;
    std::unordered_map<int, bool> ids;
    for (auto const& a : scan.attempts)
        if (!ids.emplace(a.serial, a.practiceAttempt).second) return false;
    std::unordered_set<int> sessions;
    auto isPractice = [&](int id) { auto it = ids.find(id); return it != ids.end() && it->second; };
    for (auto const& s : scan.practicePath.sessions) {
        if (!sessions.insert(s.sessionId).second) return false;
        for (int id : s.allAttemptSerials) if (!isPractice(id)) return false;
        for (auto const& seg : s.segments) if (!isPractice(seg.ownerSerial)) return false;
    }
    return true;
}
// Ignore only serial field (match flags, seed, metadata, encoded frames)
bool attemptHash_(apxio::Reader& in, APXAttemptDiskInfo const& a, uint64_t& hash) {
    if (a.chunkSize < 4) return false;
    hash = 14695981039346656037ull;
    in.seekg(static_cast<int64_t>(a.chunkFileOffset + 12));
    uint64_t left = a.chunkSize - 4;
    std::array<char, 16384> buf{};
    while (left && in) {
        auto n = static_cast<size_t>(std::min<uint64_t>(left, buf.size()));
        in.read(buf.data(), n);
        if (!in) return false;
        for (size_t i = 0; i < n; ++i) hash = (hash ^ static_cast<uint8_t>(buf[i])) * 1099511628211ull;
        left -= n;
    }
    return in && !left;
}
bool sameAttempt_(apxio::Reader& a, APXAttemptDiskInfo const& x,
                  apxio::Reader& b, APXAttemptDiskInfo const& y) {
    return x.chunkSize == y.chunkSize && x.chunkSize >= 4 &&
        sameBytes_(a, x.chunkFileOffset + 12, b, y.chunkFileOffset + 12, x.chunkSize - 4);
}
bool sameSegment_(PracticeSegment const& a, PracticeSegment const& b) {
    return a.startX == b.startX && a.endX == b.endX && a.ownerSerial == b.ownerSerial &&
        a.p1Frames == b.p1Frames && a.p2Frames == b.p2Frames && a.maxXReached == b.maxXReached &&
        a.baseTimeOffset == b.baseTimeOffset && a.localStartTime == b.localStartTime && a.localEndTime == b.localEndTime;
}
bool sameSession_(PracticeSession const& a, PracticeSession const& b) {
    return a.allAttemptSerials == b.allAttemptSerials && a.startX == b.startX &&
        a.startY == b.startY && a.endX == b.endX && a.completed == b.completed && a.frozen == b.frozen &&
        std::equal(a.segments.begin(), a.segments.end(), b.segments.begin(), b.segments.end(), sameSegment_);
}
bool samePath_(PracticePath const& a, PracticePath const& b) {
    return a.activeSessionId == b.activeSessionId && a.selectedSessionId == b.selectedSessionId && a.frozen == b.frozen &&
        std::equal(a.sessions.begin(), a.sessions.end(), b.sessions.begin(), b.sessions.end(),
            [](auto const& x, auto const& y) { return x.sessionId == y.sessionId && sameSession_(x, y); });
}

bool mergeBackup_(std::filesystem::path const& path, std::filesystem::path const& backup,
                  size_t& imported, std::string& detail) {
    auto fail = [&](std::string message) { detail = std::move(message); return false; };
    imported = 0;
    bool exists = false, backupExists = false;
    APXCatalogFileIdentity original{}, backupIdentity{};
    if (!regularFile_(path, exists) || !regularFile_(backup, backupExists) || !backupExists ||
        !getAPXCatalogFileIdentity(backup, backupIdentity) || (exists && !getAPXCatalogFileIdentity(path, original)))
        return fail("Could not establish safe input identities.");
    auto recoveredName = backup; recoveredName += ".recovered";
    bool marked = false;
    if (!regularFile_(recoveredName, marked) || marked) return fail("Recovery destination already exists.");

    TempFile repaired{backup};
    if (!chooseMergeTemp_(repaired, ".repair.tmp")) return fail("No unused repair temporary file.");
    std::string repairDetail;
    if (!buildRepairedCopy_(backup, repaired.path, repairDetail, true)) return fail(repairDetail);
    repaired.owned = true;
    APXCatalogScanResult current{}, old{};
    if ((exists && (!scanAPXFileCatalog(path, current, false) || !validCatalog_(current))) ||
        !scanAPXFileCatalog(repaired.path, old, false) || !validCatalog_(old))
        return fail("Input catalog is not safely mergeable.");

    apxio::Reader live, recovered(repaired.path);
    if (exists) live.open(path);
    if ((exists && !live) || !recovered) return fail("Could not reopen inputs.");
    std::unordered_map<int, size_t> currentById;
    std::unordered_map<uint64_t, std::vector<size_t>> byHash;
    std::unordered_set<int> reserved;
    int nextId = 0;
    for (size_t i = 0; i < current.attempts.size(); ++i) {
        auto const& a = current.attempts[i];
        uint64_t hash;
        if (!attemptHash_(live, a, hash)) return fail("Could not read current attempt bytes.");
        byHash[hash].push_back(i);
        currentById.emplace(a.serial, i);
        reserved.insert(a.serial);
        nextId = std::max(nextId, a.serial);
    }
    for (auto const& a : old.attempts) nextId = std::max(nextId, a.serial);
    std::vector<bool> used(current.attempts.size(), false);
    std::vector<int> mapped(old.attempts.size(), -1);
    std::vector<size_t> additions;
    std::unordered_map<int, int> remap;
    // Prefer exact same-ID matches, then exact payload matches under another ID (like a retry after replacement but before marking the backup)
    for (size_t i = 0; i < old.attempts.size(); ++i) {
        auto const& a = old.attempts[i];
        auto it = currentById.find(a.serial);
        if (it != currentById.end() && sameAttempt_(live, current.attempts[it->second], recovered, a)) {
            used[it->second] = true; mapped[i] = a.serial;
        }
        if ((exists && !live) || !recovered) return fail("Attempt comparison read failed.");
    }
    for (size_t i = 0; i < old.attempts.size(); ++i) {
        auto const& a = old.attempts[i];
        if (mapped[i] < 0) {
            uint64_t hash;
            if (!attemptHash_(recovered, a, hash)) return fail("Could not read recovered attempt bytes.");
            auto it = byHash.find(hash);
            if (it != byHash.end()) {
                auto& candidates = it->second;
                for (size_t j = 0; j < candidates.size();) {
                    const auto k = candidates[j];
                    if (!used[k] && !sameAttempt_(live, current.attempts[k], recovered, a)) { ++j; continue; }
                    candidates[j] = candidates.back(); candidates.pop_back();
                    if (used[k]) continue;
                    used[k] = true; mapped[i] = current.attempts[k].serial; break;
                }
            }
            if ((exists && !live) || !recovered) return fail("Attempt comparison read failed.");
        }
        if (mapped[i] < 0) {
            int id = a.serial;
            if (reserved.count(id)) {
                if (nextId >= INT_MAX - 1) return fail("Attempt ID space exhausted.");
                id = ++nextId;
            }
            reserved.insert(id); mapped[i] = id; additions.push_back(i);
        }
        remap.emplace(a.serial, mapped[i]);
    }
    if (current.attempts.size() + additions.size() > apxio::kMaxCatalogEntries)
        return fail("Merged attempt count exceeds storage limit.");

    PracticePath merged = current.practicePath;
    std::unordered_set<int> sessionIds;
    std::unordered_map<int, int> sessionRemap;
    int nextSession = 0;
    for (auto const& s : merged.sessions) { sessionIds.insert(s.sessionId); nextSession = std::max(nextSession, s.sessionId); }
    for (auto const& s : old.practicePath.sessions) nextSession = std::max(nextSession, s.sessionId);
    const size_t currentSessions = merged.sessions.size();
    std::vector<bool> usedSessions(currentSessions, false);
    for (auto s : old.practicePath.sessions) {
        const int originalId = s.sessionId;
        // validCatalog_ has checked every owner before remapping
        for (int& id : s.allAttemptSerials) id = remap.find(id)->second;
        for (auto& seg : s.segments) seg.ownerSerial = remap.find(seg.ownerSerial)->second;
        size_t match = currentSessions;
        for (size_t i = 0; i < currentSessions; ++i) {
            if (!usedSessions[i] && sameSession_(merged.sessions[i], s)) {
                match = i;
                if (merged.sessions[i].sessionId == originalId) break;
            }
        }
        if (match != currentSessions) {
            usedSessions[match] = true;
            sessionRemap.emplace(originalId, merged.sessions[match].sessionId);
            continue;
        }
        if (sessionIds.count(s.sessionId)) {
            if (nextSession >= INT_MAX - 1) return fail("Practice session ID space exhausted.");
            s.sessionId = ++nextSession;
        }
        sessionIds.insert(s.sessionId);
        sessionRemap.emplace(originalId, s.sessionId);
        merged.sessions.push_back(std::move(s));
    }
    if (!currentSessions && !merged.sessions.empty()) {
        auto active = sessionRemap.find(old.practicePath.activeSessionId);
        auto selected = sessionRemap.find(old.practicePath.selectedSessionId);
        merged.activeSessionId = active != sessionRemap.end() ? active->second : merged.sessions.front().sessionId;
        merged.selectedSessionId = selected != sessionRemap.end() ? selected->second : merged.activeSessionId;
        merged.frozen = old.practicePath.frozen;
    }

    // A previously completed merge (or complete overlap) needs no APX rewrite
    if (!exists || !additions.empty() || !samePath_(current.practicePath, merged)) {
        TempFile temp{path};
        if (!chooseMergeTemp_(temp, ".merge.tmp")) return fail("No unused merge temporary file.");
        apxio::Writer out(temp.path, apxio::Mode::CreateNew);
        if (!out) return fail("Could not create merge temporary file: " + out.error());
        temp.owned = true;
        if (exists) {
            if (!copyRange_(live, out, 0, original.size)) return fail("Could not copy current recording.");
        } else {
            APXHeader h{}; h.version = kAPXVersion;
            out.write(reinterpret_cast<char const*>(&h), sizeof(h));
        }
        for (auto i : additions) {
            auto const& a = old.attempts[i];
            if (!copyRange_(recovered, out, a.chunkFileOffset, 8)) return fail("Could not copy chunk header.");
            uint32_t id = static_cast<uint32_t>(mapped[i]);
            out.write(reinterpret_cast<char const*>(&id), sizeof(id));
            if (!copyRange_(recovered, out, a.chunkFileOffset + 12, a.chunkSize - 4)) return fail("Could not copy recovered chunk.");
        }
        if (!writeAPXPracticePath(out, merged) || !out) return fail("Could not write merged practice path.");
        auto expectedSize = out.position();
        if (expectedSize == UINT64_MAX) return fail("Could not measure merged file.");
        out.close();

        APXCatalogScanResult verified{};
        std::error_code ec;
        if (std::filesystem::file_size(temp.path, ec) != expectedSize || ec ||
            !scanAPXFileCatalog(temp.path, verified, false) || !validCatalog_(verified) ||
            verified.attempts.size() != current.attempts.size() + additions.size() ||
            !samePath_(verified.practicePath, merged)) return fail("Merged catalog validation failed.");
        apxio::Reader check(temp.path);
        if (!check || (exists && !sameBytes_(live, 0, check, 0, original.size)))
            return fail("Current recording prefix changed in merge.");
        std::unordered_map<int, size_t> verifiedIds;
        for (size_t i = 0; i < verified.attempts.size(); ++i) verifiedIds.emplace(verified.attempts[i].serial, i);
        // Verify every recovered attempt, including matches that were not reinserted
        for (size_t i = 0; i < old.attempts.size(); ++i) {
            auto it = verifiedIds.find(mapped[i]);
            if (it == verifiedIds.end() || !sameAttempt_(recovered, old.attempts[i], check, verified.attempts[it->second]))
                return fail("Recovered attempt verification failed.");
        }
        check.close(); live.close(); recovered.close();
        if (!identityMatches_(backup, backupIdentity)) return fail("Corrupt backup changed during merge.");
        bool stillExists = false;
        if (!regularFile_(path, stillExists) || stillExists != exists || (exists && !identityMatches_(path, original)))
            return fail("Current recording changed during merge.");
        if (exists) {
            std::filesystem::path rollback;
            std::string error;
            if (!backupFile_(path, rollback, error, ".premerge-") || !identityMatches_(path, original))
                return fail("Could not verify pre-merge rollback copy: " + error);
            apxio::Reader before(rollback), proposed(temp.path);
            if (!before || !proposed || before.remaining() != original.size ||
                !sameBytes_(before, 0, proposed, 0, original.size))
                return fail("Rollback copy differs from the proposed current-history prefix.");
        }
        if (!replaceAPXFileSafely_(temp.path, path)) return fail("Could not install merged recording; originals preserved.");
        temp.owned = false;
        imported = additions.size();
    } else {
        live.close(); recovered.close();
        if (!identityMatches_(path, original) || !identityMatches_(backup, backupIdentity)) return fail("Input changed before marking recovery.");
    }
    // Only mark after verified merge installed
    // Failed rename leaves original for retry
    std::error_code ec;
    if (regularFile_(recoveredName, marked) && !marked && identityMatches_(backup, backupIdentity))
        std::filesystem::rename(backup, recoveredName, ec);
    else ec = std::make_error_code(std::errc::file_exists);
    detail = repairDetail + " Merged " + std::to_string(imported) + " new attempts; " +
        std::to_string(old.attempts.size() - imported) + " exact matches; " +
        std::to_string(merged.sessions.size() - currentSessions) + " added sessions.";
    if (ec) detail += " Backup marking failed (will retry): " + ec.message();
    return true;
}
}

size_t recoverAPXBackups(std::filesystem::path const& path) {
    if (path.empty() || path.parent_path().empty()) return 0;
    // Exact filename prefix and decimal timestamp/counter
    const auto prefix = attemptplayback::pathcompat::toUtf8(path.filename()) + ".corrupt-";
    std::vector<std::filesystem::path> backups;
    std::error_code ec;
    for (std::filesystem::directory_iterator it(path.parent_path(), ec), end; !ec && it != end; it.increment(ec)) {
        const auto name = attemptplayback::pathcompat::toUtf8(it->path().filename());
        if (!name.starts_with(prefix) || !name.ends_with(".bak")) continue;
        const auto suffix = name.substr(prefix.size(), name.size() - prefix.size() - 4);
        const auto dash = suffix.find('-');
        auto digits = [](std::string_view s) { return !s.empty() && std::all_of(s.begin(), s.end(), [](char c) { return c >= '0' && c <= '9'; }); };
        if (dash == std::string::npos || !digits(std::string_view(suffix).substr(0, dash)) ||
            !digits(std::string_view(suffix).substr(dash + 1))) continue;
        bool exists = false;
        if (regularFile_(it->path(), exists) && exists) backups.push_back(it->path());
    }
    if (ec) { geode::log::warn("[APX recovery] Backup discovery failed: {}", ec.message()); return 0; }
    std::sort(backups.begin(), backups.end());
    size_t completed = 0;
    for (auto const& backup : backups) {
        size_t imported = 0;
        std::string detail;
        if (mergeBackup_(path, backup, imported, detail)) {
            ++completed;
            geode::log::info("[APX recovery] {}: {}", attemptplayback::pathcompat::toUtf8(backup.filename()), detail);
        } else geode::log::warn("[APX recovery] Backup retained: {}: {}", attemptplayback::pathcompat::toUtf8(backup.filename()), detail);
    }
    return completed;
}
