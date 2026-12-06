#include "apx_repair.hpp"
#include "apx_io.hpp"
#include "apx_catalog_cache.hpp"
#include <algorithm>
#include <array>
#include <chrono>
#include <climits>
#include <unordered_map>
#include <unordered_set>

bool backupAPXFile(std::filesystem::path const& path, std::filesystem::path& backup, std::string& error) {
    std::error_code ec;
    backup.clear();
    if (path.empty() || !std::filesystem::is_regular_file(path, ec) || ec) {
        error = ec ? ec.message() : "Recording is not a regular file.";
        return false;
    }
    const auto stamp = std::chrono::system_clock::now().time_since_epoch().count();
    for (int i = 0; i < 100; ++i) {
        auto candidate = path;
        candidate += ".corrupt-" + std::to_string(stamp) + "-" + std::to_string(i) + ".bak";
        ec.clear();
        if (std::filesystem::copy_file(path, candidate, std::filesystem::copy_options::none, ec)) {
            backup = std::move(candidate);
            return true;
        }
        if (ec != std::errc::file_exists) {
            error = ec ? ec.message() : "Could not copy recording.";
            return false;
        }
    }
    error = "Could not find an unused backup name.";
    return false;
}

bool repairAPXFile(std::filesystem::path const& path, std::string& detail) {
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
    std::unordered_set<int> references, discarded;
    std::unordered_map<int, size_t> practiceOccurrences;
    uint32_t maxSerial = 0;
    size_t kept = 0, removed = 0, renumbered = 0;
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
        if (discarded.count(serial) || practiceOccurrences[serial] != 1)
            return fail("Missing or ambiguous practice attempt reference " + std::to_string(serial) + ".");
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
    if (!removed && !zeroBytes && !renumbered) return fail("No recognized corruption to repair.");

    // Stream surviving chunks, change only duplicate serial IDs
    auto temp = path;
    temp += ".repair.tmp";
    apxio::Writer out(temp, apxio::Mode::CreateNew);
    if (!out) return fail("Could not create repair temporary file: " + out.error());
    struct Cleanup {
        std::filesystem::path path;
        apxio::Writer& writer;
        ~Cleanup() { writer.close(); std::error_code ec; std::filesystem::remove(path, ec); }
    } cleanup{temp, out};
    auto writeFailed = [&] { out.close(); return fail("Could not write repair temporary file."); };
    out.write(reinterpret_cast<char const*>(&header), sizeof(header));
    uint64_t expectedBytes = sizeof(header);
    for (auto const& record : records) {
        if (record.discard) continue;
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
    APXCatalogFileIdentity current{};
    if (!getAPXCatalogFileIdentity(path, current) || current != original) return fail("Original recording changed during repair.");
    std::filesystem::path backup;
    std::string error;
    if (!backupAPXFile(path, backup, error)) return fail("Could not back up original: " + error);
    if (!getAPXCatalogFileIdentity(path, current) || current != original) return fail("Original recording changed during backup.");
    if (!replaceAPXFileSafely_(temp, path)) return fail("Could not install repaired recording. Backup preserved.");
    detail = "Recovered " + std::to_string(kept) + " attempts; removed " + std::to_string(removed) +
        " invalid origin attempts and " + std::to_string(zeroBytes) + " zero bytes; reassigned " +
        std::to_string(renumbered) + " duplicate IDs. Original backup: " +
        attemptplayback::pathcompat::toUtf8(backup.filename());
    return true;
}
