/*
 * Xournal++
 *
 * Output streams for writing
 *
 * @author Xournal++ Team
 * https://github.com/xournalpp/xournalpp
 *
 * @license GNU GPLv2 or later
 */

#pragma once

#include <cstddef>  // for size_t
#include <string>  // for string

#include <zlib.h>  // for gzFile

#include "filesystem.h"  // for path

class OutputStream {
public:
    OutputStream();
    virtual ~OutputStream();

public:
    void write(const char* str);
    void write(const std::string& str);

    virtual void write(const char* data, size_t len) = 0;
    virtual void close() = 0;
};

class GzOutputStream: public OutputStream {
public:
    explicit GzOutputStream(fs::path file, int compressionLevel = 1);
    ~GzOutputStream() override;

public:
    void write(const char* data, size_t len) override;

    void close() override;

    const std::string& getLastError() const;

private:
    void flushBuffer();

private:
    static constexpr size_t kFlushThreshold = 256 * 1024;

    gzFile fp = nullptr;

    std::string error;
    fs::path file;
    std::string buffer;
    int compressionLevel = 1;
};

/**
 * In-memory output stream, used to serialize a single page for the persistence journal.
 */
class StringOutputStream: public OutputStream {
public:
    StringOutputStream() = default;
    ~StringOutputStream() override = default;

    void write(const char* data, size_t len) override { this->buffer.append(data, len); }
    void close() override {}

    const std::string& str() const { return this->buffer; }

private:
    std::string buffer;
};
