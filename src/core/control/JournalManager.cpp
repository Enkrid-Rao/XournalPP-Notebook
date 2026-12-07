#include "control/JournalManager.h"

#include <algorithm>  // for min
#include <cstring>    // for memcpy
#include <iterator>   // for istreambuf_iterator
#include <sstream>    // for ostringstream
#include <utility>    // for move
#include <vector>     // for vector

#include <glib.h>  // for g_compute_checksum_for_data, G_CHECKSUM_SHA256
#include <zlib.h>  // for crc32

#include "control/Control.h"                     // for Control
#include "control/jobs/PersistenceService.h"     // for PersistenceService
#include "control/xojfile/SaveHandler.h"         // for SaveHandler
#include "model/Document.h"                      // for Document
#include "model/PageRef.h"                       // for PageRef
#include "model/XojPage.h"                        // for XojPage
#include "util/GzUtil.h"                         // for GzUtil
#include "util/OutputStream.h"                   // for GzOutputStream
#include "util/PathUtil.h"                       // for getStateSubfolder
#include "util/XojMsgBox.h"                      // for XojMsgBox
#include "util/i18n.h"                           // for FS, _F

#include "config.h"  // for PROJECT_NAME

namespace {

constexpr const char* kJournalMagic = "XOPPJNL";
constexpr uint32_t kJournalVersion = 1;
constexpr size_t kHeaderHashLength = 64;  // SHA-256 hex

auto sha256(const void* data, size_t len) -> std::string {
    gchar* hash = g_compute_checksum_for_data(G_CHECKSUM_SHA256, static_cast<const guchar*>(data), len);
    std::string result = hash ? hash : "";
    g_free(hash);
    return result;
}

auto readWholeFile(const fs::path& path) -> std::string {
    std::ifstream in(path, std::ios::binary);
    if (!in) {
        return {};
    }
    return std::string(std::istreambuf_iterator<char>(in), std::istreambuf_iterator<char>());
}

auto sha256File(const fs::path& path) -> std::string {
    const std::string data = readWholeFile(path);
    if (data.empty()) {
        return {};
    }
    return sha256(data.data(), data.size());
}

auto journalPathFor(const fs::path& docPath) -> fs::path {
    // Use a canonical path for the key: a document opened via a relative CLI path and the same
    // document opened from the file dialog must share one journal.
    std::error_code ec;
    fs::path canonical = fs::weakly_canonical(docPath, ec);
    if (ec || canonical.empty()) {
        canonical = fs::absolute(docPath, ec);
    }
    const std::u8string utf8 = canonical.u8string();
    const std::string key(reinterpret_cast<const char*>(utf8.data()), utf8.size());
    const std::string hash = sha256(key.data(), key.size());
    fs::path dir = Util::getStateSubfolder("journals");
    return dir / (hash + ".journal");
}

void appendU32(std::string& out, uint32_t value) {
    out.append(reinterpret_cast<const char*>(&value), sizeof(value));
}

void appendU64(std::string& out, uint64_t value) {
    out.append(reinterpret_cast<const char*>(&value), sizeof(value));
}

auto readU32(const std::string& data, size_t& pos) -> uint32_t {
    uint32_t value = 0;
    if (pos + sizeof(value) <= data.size()) {
        std::memcpy(&value, data.data() + pos, sizeof(value));
        pos += sizeof(value);
    }
    return value;
}

auto readU64(const std::string& data, size_t& pos) -> uint64_t {
    uint64_t value = 0;
    if (pos + sizeof(value) <= data.size()) {
        std::memcpy(&value, data.data() + pos, sizeof(value));
        pos += sizeof(value);
    }
    return value;
}

struct PageSpan {
    size_t begin = 0;
    size_t end = 0;
};

auto findPages(const std::string& xml) -> std::vector<PageSpan> {
    std::vector<PageSpan> spans;
    size_t pos = 0;
    while (true) {
        const size_t begin = xml.find("<page", pos);
        if (begin == std::string::npos) {
            break;
        }
        const size_t endTag = xml.find("</page>", begin);
        if (endTag == std::string::npos) {
            break;
        }
        const size_t end = endTag + std::strlen("</page>");
        spans.push_back({begin, end});
        pos = end;
    }
    return spans;
}

auto readDocumentXml(const fs::path& path) -> std::string {
    std::string raw = readWholeFile(path);
    if (raw.size() < 2) {
        return {};
    }
    const bool isGzip = static_cast<unsigned char>(raw[0]) == 0x1f && static_cast<unsigned char>(raw[1]) == 0x8b;
    if (!isGzip) {
        return raw;
    }

    gzFile gz = GzUtil::openPath(path, "rb");
    if (!gz) {
        return {};
    }
    std::string xml;
    char buffer[64 * 1024];
    int read = 0;
    while ((read = gzread(gz, buffer, sizeof(buffer))) > 0) {
        xml.append(buffer, static_cast<size_t>(read));
    }
    gzclose(gz);
    return xml;
}

/// Parse the journal header and all complete records. Returns false when the journal is missing
/// or does not match the base file.
auto readJournal(const fs::path& docPath, const fs::path& journalPath, std::map<size_t, std::string>& snapshots,
                 uint64_t* maxSeq = nullptr) -> bool {
    const std::string data = readWholeFile(journalPath);
    if (data.empty()) {
        return false;
    }

    const size_t newline = data.find('\n');
    if (newline == std::string::npos) {
        return false;
    }
    const std::string header = data.substr(0, newline);
    const std::string expectedPrefix = std::string(kJournalMagic) + " " + std::to_string(kJournalVersion) + " ";
    if (header.rfind(expectedPrefix, 0) != 0 || header.size() != expectedPrefix.size() + kHeaderHashLength) {
        return false;
    }
    const std::string storedHash = header.substr(expectedPrefix.size());
    if (sha256File(docPath) != storedHash) {
        return false;
    }

    size_t pos = newline + 1;
    uint64_t seq = 0;
    while (pos + 4 + 4 + 8 + 4 <= data.size()) {
        const uint32_t payloadLen = readU32(data, pos);
        const uint32_t crc = readU32(data, pos);
        const uint64_t recordSeq = readU64(data, pos);
        const uint32_t index = readU32(data, pos);
        if (payloadLen > data.size() - pos) {
            break;
        }
        const char* payload = data.data() + pos;
        const uint32_t actualCrc =
                static_cast<uint32_t>(crc32(0, reinterpret_cast<const Bytef*>(payload), payloadLen));
        if (actualCrc != crc) {
            break;  // torn/corrupted tail: keep the records before it
        }
        snapshots[index] = std::string(payload, payloadLen);
        seq = std::max(seq, recordSeq);
        pos += payloadLen;
    }
    if (maxSeq) {
        *maxSeq = seq;
    }
    return true;
}

/// The recovery file lives next to the base document; LoadHandler resolves attachment files as
/// "<document-path>.<attachment-name>". Copy the base's attachments to the same scheme for the
/// temporary file, otherwise attached PDFs/images would be missing after a recovery.
void copyRecoveryAssets(const fs::path& docPath, const fs::path& temp) {
    std::error_code ec;
    const fs::path dir = docPath.parent_path();
    const std::string baseName = docPath.filename().string();
    if (!fs::is_directory(dir, ec)) {
        return;
    }
    for (const auto& entry: fs::directory_iterator(dir, ec)) {
        if (ec) {
            break;
        }
        const std::string name = entry.path().filename().string();
        if (name.rfind(baseName + ".bg", 0) != 0) {
            continue;
        }
        const fs::path target = temp.string() + name.substr(baseName.size());
        std::error_code copyError;
        fs::copy_file(entry.path(), target, fs::copy_options::overwrite_existing, copyError);
        if (copyError) {
            g_warning("XOPP-PERSIST: could not copy attachment \"%s\" for recovery: %s", entry.path().string().c_str(),
                      copyError.message().c_str());
        }
    }
}

}  // namespace

JournalManager::JournalManager(Control* control): control(control) {}

JournalManager::~JournalManager() { this->stop(); }

auto JournalManager::isActive() const -> bool {
    std::lock_guard lock(this->mutex);
    return this->active;
}

void JournalManager::start(const fs::path& path) {
    std::lock_guard lock(this->mutex);
    if (this->active && this->docPath == path) {
        return;
    }

    this->closeFileLocked();
    this->active = false;
    this->dirty.clear();
    this->seq = 0;
    this->docPath = path;
    this->journalPath.clear();

    if (this->docPath.empty() || !fs::exists(this->docPath)) {
        return;
    }

    this->baseHash = sha256File(this->docPath);
    if (this->baseHash.empty()) {
        g_warning("XOPP-PERSIST: cannot hash base file \"%s\"", this->docPath.string().c_str());
        return;
    }
    this->journalBytes = 0;
    this->checkpointRequested = false;

    this->journalPath = journalPathFor(this->docPath);

    // Adopt a matching journal: after a recovery the base file is still the old .xopp and the
    // snapshots must stay until the next checkpoint. Rewriting the valid snapshots repairs a
    // torn tail and keeps the file appendable.
    std::map<size_t, std::string> snapshots;
    uint64_t maxSeq = 0;
    const bool adopt = readJournal(this->docPath, this->journalPath, snapshots, &maxSeq);
    this->seq = adopt ? maxSeq + 1 : 0;

    this->out.clear();
    this->out.open(this->journalPath, std::ios::binary | std::ios::out | std::ios::trunc);
    if (!this->out) {
        g_warning("XOPP-PERSIST: cannot open journal \"%s\"", this->journalPath.string().c_str());
        return;
    }
    this->out << kJournalMagic << " " << kJournalVersion << " " << this->baseHash << "\n";
    if (adopt) {
        for (const auto& [index, snapshot]: snapshots) {
            this->appendRecordLocked(index, snapshot);
        }
    }
    this->out.flush();
    g_message("XOPP-PERSIST: journal start \"%s\" doc=\"%s\" adopt=%d hash=%.12s size=%lld",
              this->journalPath.string().c_str(), this->docPath.string().c_str(), adopt ? 1 : 0,
              this->baseHash.c_str(), static_cast<long long>(fs::file_size(this->journalPath)));

    // Page count of the base file (structure changes invalidate the journal).
    if (Document* doc = this->control ? this->control->getDocument() : nullptr) {
        doc->lock_shared();
        this->basePageCount = doc->getPageCount();
        doc->unlock_shared();
    }

    this->active = true;
}

void JournalManager::closeFileLocked() {
    if (this->out.is_open()) {
        this->out.flush();
        this->out.close();
    }
}

void JournalManager::stop() {
    std::lock_guard lock(this->mutex);
    this->active = false;
    this->flushQueued = false;
    this->closeFileLocked();
}

void JournalManager::discard() {
    std::lock_guard lock(this->mutex);
    this->active = false;
    this->flushQueued = false;
    this->closeFileLocked();
    this->dirty.clear();
    if (!this->journalPath.empty()) {
        std::error_code ec;
        fs::remove(this->journalPath, ec);
    }
}

void JournalManager::scheduleFlushLocked(bool& schedule) {
    if (this->active && !this->flushQueued) {
        this->flushQueued = true;
        schedule = true;
    }
}

void JournalManager::markPage(size_t index) {
    bool schedule = false;
    {
        std::lock_guard lock(this->mutex);
        if (!this->active) {
            return;
        }
        this->dirty[index] = ++this->generation;
        this->scheduleFlushLocked(schedule);
    }
    if (schedule && this->control) {
        this->control->getPersistence()->submitTask([this]() { this->flush(); });
    }
}

void JournalManager::markStructureChanged() {
    {
        std::lock_guard lock(this->mutex);
        if (!this->active) {
            return;
        }
        this->active = false;
        this->flushQueued = false;
        this->dirty.clear();
        this->closeFileLocked();
        if (!this->journalPath.empty()) {
            std::error_code ec;
            fs::remove(this->journalPath, ec);
        }
    }
    if (this->control) {
        g_message("XOPP-PERSIST: structural change, journal dropped; scheduling checkpoint");
        this->control->requestPersistenceCheckpoint();
    }
}

auto JournalManager::appendRecordLocked(size_t index, const std::string& payload) -> bool {
    if (!this->out.is_open()) {
        return false;
    }
    const uint32_t length = static_cast<uint32_t>(payload.size());
    const uint32_t crc = static_cast<uint32_t>(crc32(0, reinterpret_cast<const Bytef*>(payload.data()), length));

    std::string record;
    record.reserve(sizeof(uint32_t) * 3 + sizeof(uint64_t) + payload.size());
    appendU32(record, length);
    appendU32(record, crc);
    appendU64(record, ++this->seq);
    appendU32(record, static_cast<uint32_t>(index));
    record.append(payload);

    this->out.write(record.data(), static_cast<std::streamsize>(record.size()));
    this->out.flush();
    const bool ok = static_cast<bool>(this->out);
    if (ok) {
        this->journalBytes += record.size();
    }
    return ok;
}

void JournalManager::flush() {
    const gint64 flushStart = g_get_monotonic_time();
    std::map<size_t, uint64_t> batch;
    size_t expectedPageCount = 0;
    {
        std::lock_guard lock(this->mutex);
        if (!this->active) {
            this->flushQueued = false;
            return;
        }
        batch.swap(this->dirty);
        expectedPageCount = this->basePageCount;
        this->flushQueued = false;
    }

    if (batch.empty()) {
        return;
    }

    Document* doc = this->control ? this->control->getDocument() : nullptr;
    if (!doc) {
        return;
    }

    bool wroteAnything = false;
    bool structureChanged = false;
    std::map<size_t, uint64_t> unsaved;
    for (const auto& [index, gen]: batch) {
        std::string snapshot;
        size_t pageCount = 0;
        doc->lock_shared();
        pageCount = doc->getPageCount();
        if (pageCount != expectedPageCount) {
            structureChanged = true;
        } else if (index < pageCount) {
            PageRef page = doc->getPage(index);
            if (page) {
                // Attachment files are numbered globally in a full save (bg_1, bg_2, ...).
                // The per-page snapshot must keep that numbering, otherwise a recovered page
                // could point at another page's attached image.
                int attachId = 1;
                for (size_t i = 0; i < index; ++i) {
                    PageRef previous = doc->getPage(i);
                    if (previous && previous->getBackgroundType().isImagePage() &&
                        previous->getBackgroundImage().isAttached()) {
                        ++attachId;
                    }
                }
                SaveHandler handler;
                snapshot = handler.savePageSnapshot(page, doc, this->docPath, static_cast<int>(index), attachId);
            }
        }
        doc->unlock_shared();

        if (structureChanged || snapshot.empty()) {
            continue;
        }

        std::lock_guard lock(this->mutex);
        if (!this->active) {
            return;
        }
        if (this->appendRecordLocked(index, snapshot)) {
            wroteAnything = true;
            auto it = this->dirty.find(index);
            if (it != this->dirty.end() && it->second == gen) {
                this->dirty.erase(it);
            }
        } else {
            unsaved.emplace(index, gen);
        }
    }

    bool sizeLimitReached = false;
    {
        std::lock_guard lock(this->mutex);
        if (this->active && !this->checkpointRequested && this->journalBytes > (8U * 1024U * 1024U)) {
            this->checkpointRequested = true;
            sizeLimitReached = true;
        }
    }
    if (sizeLimitReached && this->control) {
        g_message("XOPP-PERSIST: journal exceeded 8 MiB, requesting checkpoint");
        this->control->requestPersistenceCheckpoint();
    }

    if (structureChanged) {
        this->markStructureChanged();
        return;
    }

    if (wroteAnything) {
        g_message("XOPP-PERSIST: journal wrote %zu page snapshot(s) in %.1fms", batch.size(),
                  (g_get_monotonic_time() - flushStart) / 1000.0);
    }

    bool schedule = false;
    {
        std::lock_guard lock(this->mutex);
        if (this->active) {
            // Do not lose the snapshots that could not be appended (disk full, etc.).
            for (const auto& [index, gen]: unsaved) {
                this->dirty.emplace(index, gen);
            }
            if (!this->dirty.empty()) {
                this->scheduleFlushLocked(schedule);
            }
        }
    }
    if (schedule && this->control) {
        this->control->getPersistence()->submitTask([this]() { this->flush(); });
    }
}

void JournalManager::checkpointStarting() {
    std::lock_guard lock(this->mutex);
    this->checkpointStartGeneration = this->generation;
}

void JournalManager::checkpointCompleted() {
    if (this->docPath.empty() || !this->control) {
        return;
    }
    const std::string newHash = sha256File(this->docPath);
    if (newHash.empty()) {
        return;
    }

    size_t pageCount = 0;
    if (Document* doc = this->control->getDocument()) {
        doc->lock_shared();
        pageCount = doc->getPageCount();
        doc->unlock_shared();
    }

    bool schedule = false;
    {
        std::lock_guard lock(this->mutex);
        this->closeFileLocked();
        this->baseHash = newHash;
        this->basePageCount = pageCount;
        this->seq = 0;
        this->journalBytes = 0;
        this->checkpointRequested = false;

        // Keep changes made after the checkpoint started; everything older is now in the base.
        for (auto it = this->dirty.begin(); it != this->dirty.end();) {
            if (it->second <= this->checkpointStartGeneration) {
                it = this->dirty.erase(it);
            } else {
                ++it;
            }
        }

        this->out.clear();
        this->out.open(this->journalPath, std::ios::binary | std::ios::out | std::ios::trunc);
        if (!this->out) {
            g_warning("XOPP-PERSIST: checkpoint cannot reopen journal \"%s\"", this->journalPath.string().c_str());
            this->active = false;
            return;
        }
        this->out << kJournalMagic << " " << kJournalVersion << " " << this->baseHash << "\n";
        this->out.flush();
        g_message("XOPP-PERSIST: checkpoint journal reset \"%s\" size=%lld", this->journalPath.string().c_str(),
                  static_cast<long long>(fs::file_size(this->journalPath)));
        this->active = true;
        this->scheduleFlushLocked(schedule);
    }
    if (schedule) {
        this->control->getPersistence()->submitTask([this]() { this->flush(); });
    }
}

auto JournalManager::tryRecoverToTemp(const fs::path& docPath) -> fs::path {
    if (docPath.empty() || !fs::exists(docPath)) {
        return {};
    }
    const fs::path journalPath = journalPathFor(docPath);
    if (!fs::exists(journalPath)) {
        return {};
    }

    std::map<size_t, std::string> snapshots;
    if (!readJournal(docPath, journalPath, snapshots) || snapshots.empty()) {
        // Stale/corrupt journal for this base: remove it so it cannot confuse the next start.
        std::error_code ec;
        fs::remove(journalPath, ec);
        return {};
    }

    const std::string baseXml = readDocumentXml(docPath);
    if (baseXml.empty()) {
        return {};
    }
    const std::vector<PageSpan> pages = findPages(baseXml);
    if (pages.empty()) {
        g_warning("XOPP-PERSIST: journal has data but the base document has no pages; dropping journal");
        std::error_code ec;
        fs::remove(journalPath, ec);
        return {};
    }
    for (const auto& [index, snapshot]: snapshots) {
        if (index >= pages.size()) {
            // A structural change was not journaled; refuse to splice an inconsistent document.
            g_warning("XOPP-PERSIST: journal page %zu exceeds base page count %zu; dropping journal", index,
                      pages.size());
            std::error_code ec;
            fs::remove(journalPath, ec);
            return {};
        }
    }

    std::string recovered;
    recovered.reserve(baseXml.size());
    recovered.append(baseXml, 0, pages.front().begin);
    for (size_t i = 0; i < pages.size(); ++i) {
        auto it = snapshots.find(i);
        if (it != snapshots.end()) {
            recovered.append(it->second);
        } else {
            recovered.append(baseXml, pages[i].begin, pages[i].end - pages[i].begin);
        }
        recovered.append("\n");
    }
    recovered.append(baseXml, pages.back().end, std::string::npos);

    fs::path temp = docPath;
    temp += ".journal-recovered-" + std::to_string(static_cast<long long>(g_get_real_time())) + ".xopp";

    GzOutputStream out(temp, 1);
    out.write(recovered.data(), recovered.size());
    out.close();
    if (!out.getLastError().empty()) {
        std::error_code ec;
        fs::remove(temp, ec);
        g_warning("XOPP-PERSIST: could not write recovered document: %s", out.getLastError().c_str());
        return {};
    }

    g_message("XOPP-PERSIST: recovered %zu page(s) from journal \"%s\"", snapshots.size(),
              journalPath.string().c_str());

    copyRecoveryAssets(docPath, temp);
    return temp;
}

void JournalManager::cleanupRecoveryFiles(const fs::path& recoveredPath) {
    if (recoveredPath.empty()) {
        return;
    }
    std::error_code ec;
    fs::remove(recoveredPath, ec);

    const fs::path dir = recoveredPath.parent_path();
    const std::string prefix = recoveredPath.filename().string() + ".bg";
    for (const auto& entry: fs::directory_iterator(dir, ec)) {
        if (ec) {
            break;
        }
        if (entry.path().filename().string().rfind(prefix, 0) == 0) {
            std::error_code removeError;
            fs::remove(entry.path(), removeError);
        }
    }
}
