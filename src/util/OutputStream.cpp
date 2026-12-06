#include "util/OutputStream.h"

#include <algorithm>  // for clamp
#include <cassert>
#include <cerrno>
#include <cstring>  // for strlen
#include <utility>  // for move

#include "util/GzUtil.h"  // for GzUtil
#include "util/i18n.h"    // for FS, _F
#include "util/safe_casts.h"

OutputStream::OutputStream() = default;

OutputStream::~OutputStream() = default;

void OutputStream::write(const std::string& str) { write(str.c_str(), str.length()); }

void OutputStream::write(const char* str) { write(str, std::strlen(str)); }

////////////////////////////////////////////////////////
/// GzOutputStream /////////////////////////////////////
////////////////////////////////////////////////////////

GzOutputStream::GzOutputStream(fs::path file, int compressionLevel):
        file(std::move(file)), compressionLevel(std::clamp(compressionLevel, 1, 9)) {
    const std::string flags = "wb" + std::to_string(this->compressionLevel);
    this->fp = GzUtil::openPath(this->file, flags);
    if (this->fp == nullptr) {
        this->error = FS(_F("Error opening file: \"{1}\"") % this->file.u8string());
        this->error = this->error + "\n" + std::strerror(errno);
    }
}

GzOutputStream::~GzOutputStream() {
    if (this->fp) {
        close();
    }
    this->fp = nullptr;
}

auto GzOutputStream::getLastError() const -> const std::string& { return this->error; }

void GzOutputStream::flushBuffer() {
    if (this->buffer.empty() || !this->fp) {
        this->buffer.clear();
        return;
    }

    auto written = gzwrite(this->fp, this->buffer.data(), strict_cast<unsigned int>(this->buffer.size()));
    if (as_unsigned(written) != this->buffer.size()) {
        int errnum = 0;
        const char* error = gzerror(this->fp, &errnum);
        if (errnum != Z_OK) {
            this->error = FS(_F("Error writing data to file: \"{1}\"") % this->file.u8string());
            this->error += "\n" + FS(_F("Error code {1}. Message:") % errnum) + "\n";
            if (errnum == Z_ERRNO) {
                this->error += std::strerror(errno);
            } else {
                this->error += error;
            }
        }
    }
    this->buffer.clear();
}

void GzOutputStream::write(const char* data, size_t len) {
    xoj_assert(len != 0 && this->fp);

    // Buffer small element/attribute writes: XML serialization issues hundreds of
    // thousands of tiny writes per document and one gzwrite per fragment dominates
    // the cost of a save. Flushing in 256 KiB chunks removes that overhead.
    this->buffer.append(data, len);
    if (this->buffer.size() >= kFlushThreshold) {
        this->flushBuffer();
    }
}

void GzOutputStream::close() {
    if (!this->fp) {
        return;
    }

    this->flushBuffer();

    auto errnum = gzclose(this->fp);
    this->fp = nullptr;

    if (errnum != Z_OK) {
        this->error = FS(_F("Error occurred while closing file: \"{1}\"") % this->file.u8string());
        this->error += "\n" + FS(_F("Error code {1}") % errnum);
        if (errnum == Z_ERRNO) {
            this->error = this->error + "\n" + std::strerror(errno);
        }
    }
}
