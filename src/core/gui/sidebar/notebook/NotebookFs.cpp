/*
 * Xournal++
 *
 * Filesystem helpers for creating notebooks content from the notebook dock.
 *
 * @license GNU GPLv2 or later
 */

#include "NotebookFs.h"

#include <algorithm>     // for sort
#include <cmath>         // for abs, round
#include <cstddef>       // for size_t
#include <fstream>       // for ofstream
#include <ios>           // for ios
#include <optional>      // for optional
#include <string>        // for string
#include <string_view>   // for string_view
#include <system_error>  // for error_code
#include <utility>       // for move
#include <vector>        // for vector

#include <glib.h>  // for g_ascii_formatd, g_ascii_strcasecmp, g_message, g_utf8_collate, g_unichar_isspace

#include "control/xojfile/SaveHandler.h"  // for SaveHandler
#include "model/Document.h"                  // for Document
#include "model/DocumentHandler.h"           // for DocumentHandler

#include "util/StringUtils.h"  // for char_cast
#include "util/i18n.h"         // for _
#include "util/utf8_view.h"    // for xoj::util::utf8

namespace NotebookFs {

namespace {

constexpr size_t kMaxNameBytes = 120;
constexpr size_t kXoppExtensionLength = 5;
constexpr const char* kPdfExtension = ".pdf";
constexpr const char* kXoppExtension = ".xopp";
constexpr const char* kCreatorString = "xournalpp 1.3.8";
constexpr const char* kDefaultBackground = "#ffffffff";
constexpr size_t kMaxSearchDepth = 4;

/// Windows reserves these device names, with or without an extension ("CON.txt" is invalid too).
constexpr const char* kReservedDeviceNames[] = {
        "CON",  "PRN",  "AUX",  "NUL",  "COM1", "COM2", "COM3", "COM4", "COM5", "COM6", "COM7",
        "COM8", "COM9", "LPT1", "LPT2", "LPT3", "LPT4", "LPT5", "LPT6", "LPT7", "LPT8", "LPT9",
};

auto toPath(const std::string& text) -> fs::path { return fs::path(xoj::util::utf8(text)); }

auto toUtf8(const fs::path& path) -> std::string { return std::string(char_cast(path.u8string())); }

auto fileNameUtf8(const fs::path& path) -> std::string { return toUtf8(path.filename()); }

auto hasPdfExtension(const std::string& fileName) -> bool {
    constexpr size_t length = 4;
    if (fileName.size() < length) {
        return false;
    }
    return g_ascii_strcasecmp(fileName.c_str() + (fileName.size() - length), kPdfExtension) == 0;
}

auto hasXoppExtension(const std::string& fileName) -> bool {
    if (fileName.size() < kXoppExtensionLength) {
        return false;
    }
    return g_ascii_strcasecmp(fileName.c_str() + (fileName.size() - kXoppExtensionLength), kXoppExtension) == 0;
}

/// Title of a blank page: the file name without its .xopp extension.
auto baseNameOf(const std::string& fileName) -> std::string {
    if (!hasXoppExtension(fileName)) {
        return fileName;
    }
    return fileName.substr(0, fileName.size() - kXoppExtensionLength);
}

auto makeResult(Error error, fs::path path, std::string message) -> Result {
    Result result;
    result.error = error;
    result.path = std::move(path);
    result.message = std::move(message);
    return result;
}

auto pathExists(const fs::path& path) -> bool {
    std::error_code ec;
    const bool exists = fs::exists(path, ec);
    if (ec) {
        g_message("XOPP-NOTEBOOK-FS: cannot check \"%s\": %s", toUtf8(path).c_str(), ec.message().c_str());
    }
    return exists;
}

auto errorFromCode(const std::error_code& ec) -> Error {
    if (ec == std::errc::permission_denied) {
        return Error::PermissionDenied;
    }
    if (ec == std::errc::no_such_file_or_directory) {
        return Error::NoSuchDirectory;
    }
    if (ec == std::errc::not_a_directory) {
        return Error::NotADirectory;
    }
    return Error::IoError;
}

auto reasonFor(Error error, const std::string& ioMessage) -> std::string {
    switch (error) {
        case Error::PermissionDenied:
            return _("Permission denied.");
        case Error::NoSuchDirectory:
            return _("The folder does not exist.");
        case Error::NotADirectory:
            return _("The selected path is not a folder.");
        default:
            return ioMessage;
    }
}

auto failureFromCode(const std::error_code& ec, const fs::path& path, const std::string& ioMessage) -> Result {
    const Error error = errorFromCode(ec);
    g_message("XOPP-NOTEBOOK-FS: operation on \"%s\" failed: %s", toUtf8(path).c_str(), ec.message().c_str());
    return makeResult(error, path, reasonFor(error, ioMessage));
}

/// Returns a localized failure when folder is not an existing directory, std::nullopt otherwise.
auto checkFolder(const fs::path& folder, const std::string& ioMessage) -> std::optional<Result> {
    if (folder.empty()) {
        return makeResult(Error::NoSuchDirectory, folder, _("The folder does not exist."));
    }

    std::error_code ec;
    const bool exists = fs::exists(folder, ec);
    if (ec) {
        return failureFromCode(ec, folder, ioMessage);
    }
    if (!exists) {
        g_message("XOPP-NOTEBOOK-FS: folder does not exist: \"%s\"", toUtf8(folder).c_str());
        return makeResult(Error::NoSuchDirectory, folder, _("The folder does not exist."));
    }

    const bool directory = fs::is_directory(folder, ec);
    if (ec) {
        return failureFromCode(ec, folder, ioMessage);
    }
    if (!directory) {
        g_message("XOPP-NOTEBOOK-FS: not a directory: \"%s\"", toUtf8(folder).c_str());
        return makeResult(Error::NotADirectory, folder, _("The selected path is not a folder."));
    }

    return std::nullopt;
}

auto isUnicodeSpace(const gchar* position, gssize length) -> bool {
    const gunichar character = g_utf8_get_char_validated(position, length);
    if (character == static_cast<gunichar>(-1) || character == static_cast<gunichar>(-2)) {
        return false;
    }
    return g_unichar_isspace(character) != FALSE;
}

/// Start of the last UTF-8 character in [begin, end); invalid input is left untouched.
auto previousCharStart(const gchar* begin, const gchar* end) -> const gchar* {
    const gchar* position = end - 1;
    while (position > begin && (static_cast<guchar>(*position) & 0xC0U) == 0x80U) {
        --position;
    }
    return position;
}

auto isReservedDeviceName(const std::string& value) -> bool {
    const std::string base = value.substr(0, value.find('.'));
    for (const char* reserved : kReservedDeviceNames) {
        if (g_ascii_strcasecmp(base.c_str(), reserved) == 0) {
            return true;
        }
    }
    return false;
}

/// Integers without decimals, everything else with the platform-independent default float format.
auto formatDimension(double value) -> std::string {
    const double rounded = std::round(value);
    if (std::abs(value - rounded) < 1e-9) {
        return std::to_string(static_cast<long long>(rounded));
    }
    char buffer[G_ASCII_DTOSTR_BUF_SIZE];
    g_ascii_formatd(buffer, static_cast<gint>(sizeof(buffer)), "%g", value);
    return buffer;
}

auto xmlEscape(std::string_view text) -> std::string {
    std::string escaped;
    escaped.reserve(text.size());
    for (const char character : text) {
        switch (character) {
            case '&':
                escaped += "&amp;";
                break;
            case '<':
                escaped += "&lt;";
                break;
            case '>':
                escaped += "&gt;";
                break;
            case '"':
                escaped += "&quot;";
                break;
            case '\'':
                escaped += "&apos;";
                break;
            default:
                escaped += character;
                break;
        }
    }
    return escaped;
}

/// Plain-XML (uncompressed) one-page .xopp; gzip is not used so the file is readable without zlib.
auto buildBlankPageXml(const std::string& title, const PageTemplate& pageTemplate) -> std::string {
    const std::string background =
            pageTemplate.background.empty() ? std::string(kDefaultBackground) : pageTemplate.background;

    std::string xml;
    xml.reserve(320 + title.size());
    xml += "<?xml version=\"1.0\" standalone=\"no\"?>\n";
    xml += "<xournal creator=\"";
    xml += kCreatorString;
    xml += "\" fileversion=\"4\">\n";
    xml += "<title>";
    xml += xmlEscape(title);
    xml += "</title>\n";
    xml += "<page width=\"";
    xml += formatDimension(pageTemplate.width);
    xml += "\" height=\"";
    xml += formatDimension(pageTemplate.height);
    xml += "\">\n";
    xml += "<background type=\"solid\" color=\"";
    xml += xmlEscape(background);
    xml += "\"/>\n";
    xml += "<layer/>\n";
    xml += "</page>\n";
    xml += "</xournal>\n";
    return xml;
}

auto writeTextFile(const fs::path& target, const std::string& content) -> bool {
    std::ofstream stream(target, std::ios::binary | std::ios::trunc);
    if (!stream) {
        g_message("XOPP-NOTEBOOK-FS: cannot open \"%s\" for writing", toUtf8(target).c_str());
        return false;
    }
    stream.write(content.data(), static_cast<std::streamsize>(content.size()));
    stream.close();
    if (!stream) {
        g_message("XOPP-NOTEBOOK-FS: cannot write \"%s\"", toUtf8(target).c_str());
        return false;
    }
    return true;
}

auto findFirstPageIn(const fs::path& folder, size_t depth) -> fs::path {
    std::error_code ec;
    fs::directory_iterator iterator(folder, fs::directory_options::skip_permission_denied, ec);
    if (ec) {
        g_message("XOPP-NOTEBOOK-FS: cannot list \"%s\": %s", toUtf8(folder).c_str(), ec.message().c_str());
        return {};
    }

    std::vector<fs::directory_entry> entries;
    const fs::directory_iterator end;
    for (std::error_code incrementEc; iterator != end; iterator.increment(incrementEc)) {
        if (incrementEc) {
            g_message("XOPP-NOTEBOOK-FS: cannot read an entry of \"%s\": %s", toUtf8(folder).c_str(),
                      incrementEc.message().c_str());
            break;
        }
        entries.push_back(*iterator);
    }

    std::sort(entries.begin(), entries.end(), [](const fs::directory_entry& left, const fs::directory_entry& right) {
        const std::string leftName = fileNameUtf8(left.path());
        const std::string rightName = fileNameUtf8(right.path());
        return g_utf8_collate(leftName.c_str(), rightName.c_str()) < 0;
    });

    for (const fs::directory_entry& entry : entries) {
        std::error_code typeEc;
        if (!entry.is_regular_file(typeEc)) {
            continue;
        }
        if (hasXoppExtension(fileNameUtf8(entry.path()))) {
            return entry.path();
        }
    }

    if (depth >= kMaxSearchDepth) {
        return {};
    }

    for (const fs::directory_entry& entry : entries) {
        std::error_code typeEc;
        if (entry.is_symlink(typeEc)) {
            continue;  // never follow linked directories, they can form loops
        }
        if (!entry.is_directory(typeEc)) {
            continue;
        }
        const fs::path found = findFirstPageIn(entry.path(), depth + 1);
        if (!found.empty()) {
            return found;
        }
    }

    return {};
}

}  // namespace

auto trimmed(const std::string& name) -> std::string {
    const gchar* begin = name.c_str();
    const gchar* end = begin + name.size();
    while (begin < end && isUnicodeSpace(begin, static_cast<gssize>(end - begin))) {
        begin = g_utf8_next_char(begin);
    }
    while (end > begin) {
        const gchar* previous = previousCharStart(begin, end);
        if (!isUnicodeSpace(previous, static_cast<gssize>(end - previous))) {
            break;
        }
        end = previous;
    }
    return std::string(begin, static_cast<size_t>(end - begin));
}

auto validateName(const std::string& name) -> std::optional<std::string> {
    // The trimmed form is what createSection()/createBlankPage() use, so it is validated here.
    const std::string value = trimmed(name);
    if (value.empty()) {
        return _("The name is empty.");
    }
    if (value == "." || value == "..") {
        return _("The name \".\" or \"..\" is not allowed.");
    }
    if (value.size() > kMaxNameBytes) {
        return _("The name is too long (maximum 120 bytes).");
    }
    for (const char character : value) {
        const unsigned char byte = static_cast<unsigned char>(character);
        if (byte < 0x20) {
            return _("The name must not contain control characters or any of the characters < > : \" / \\ | ? *");
        }
        switch (character) {
            case '<':
            case '>':
            case ':':
            case '"':
            case '/':
            case '\\':
            case '|':
            case '?':
            case '*':
                return _("The name must not contain control characters or any of the characters < > : \" / \\ | ? *");
            default:
                break;
        }
    }
    // Trailing spaces never survive trimmed(), trailing dots would be stripped by Windows.
    if (value.back() == '.' || value.back() == ' ') {
        return _("The name must not end with a dot or a space.");
    }
    if (isReservedDeviceName(value)) {
        return _("The name is a reserved Windows device name (CON, PRN, AUX, NUL, COM1-9, LPT1-9).");
    }
    return std::nullopt;
}

auto pageFileName(const std::string& name) -> std::string {
    std::string fileName = trimmed(name);
    if (!hasXoppExtension(fileName)) {
        fileName += kXoppExtension;
    }
    return fileName;
}

auto createSection(const fs::path& notebook, const std::string& name) -> Result {
    if (const std::optional<std::string> reason = validateName(name); reason.has_value()) {
        return makeResult(Error::InvalidName, fs::path(), *reason);
    }

    const std::string ioMessage = _("The section folder could not be created.");
    if (const std::optional<Result> problem = checkFolder(notebook, ioMessage); problem.has_value()) {
        return *problem;
    }

    const fs::path target = notebook / toPath(trimmed(name));
    if (pathExists(target)) {
        return makeResult(Error::AlreadyExists, target, _("A folder with this name already exists."));
    }

    std::error_code ec;
    const bool created = fs::create_directory(target, ec);
    if (ec) {
        return failureFromCode(ec, target, ioMessage);
    }
    if (!created) {
        // create_directory() reports "nothing to do" without an error when the path appeared meanwhile.
        if (pathExists(target)) {
            return makeResult(Error::AlreadyExists, target, _("A folder with this name already exists."));
        }
        g_message("XOPP-NOTEBOOK-FS: no directory was created at \"%s\"", toUtf8(target).c_str());
        return makeResult(Error::IoError, target, ioMessage);
    }

    g_message("XOPP-NOTEBOOK-FS: created section \"%s\"", toUtf8(target).c_str());
    return makeResult(Error::None, target, std::string());
}

auto createBlankPage(const fs::path& folder, const std::string& name, const PageTemplate& pageTemplate) -> Result {
    if (const std::optional<std::string> reason = validateName(name); reason.has_value()) {
        return makeResult(Error::InvalidName, fs::path(), *reason);
    }

    const std::string ioMessage = _("The page could not be created.");
    if (const std::optional<Result> problem = checkFolder(folder, ioMessage); problem.has_value()) {
        return *problem;
    }

    const std::string fileName = pageFileName(name);
    const fs::path target = folder / toPath(fileName);
    if (pathExists(target)) {
        return makeResult(Error::AlreadyExists, target, _("A page with this name already exists."));
    }

    const std::string content = buildBlankPageXml(baseNameOf(fileName), pageTemplate);
    if (!writeTextFile(target, content)) {
        std::error_code removeEc;
        fs::remove(target, removeEc);
        if (removeEc) {
            g_message("XOPP-NOTEBOOK-FS: cannot remove partial \"%s\": %s", toUtf8(target).c_str(),
                      removeEc.message().c_str());
        }
        return makeResult(Error::IoError, target, ioMessage);
    }

    g_message("XOPP-NOTEBOOK-FS: created page \"%s\"", toUtf8(target).c_str());
    return makeResult(Error::None, target, std::string());
}

auto copyExistingPage(const fs::path& source, const fs::path& folder) -> Result {
    std::error_code ec;
    if (source.empty() || !fs::exists(source, ec)) {
        if (ec) {
            return failureFromCode(ec, source, _("The selected file does not exist."));
        }
        g_message("XOPP-NOTEBOOK-FS: source file does not exist: \"%s\"", toUtf8(source).c_str());
        return makeResult(Error::IoError, source, _("The selected file does not exist."));
    }

    const bool regularFile = fs::is_regular_file(source, ec);
    if (ec) {
        return failureFromCode(ec, source, _("The selected file is not a valid page."));
    }
    if (!regularFile) {
        g_message("XOPP-NOTEBOOK-FS: source is not a regular file: \"%s\"", toUtf8(source).c_str());
        return makeResult(Error::IoError, source, _("The selected file is not a valid page."));
    }

    const std::string sourceName = fileNameUtf8(source);
    if (!hasXoppExtension(sourceName)) {
        g_message("XOPP-NOTEBOOK-FS: source is not a .xopp file: \"%s\"", toUtf8(source).c_str());
        return makeResult(Error::InvalidName, source, _("Only .xopp files can be copied as pages."));
    }

    const std::string ioMessage = _("The page could not be copied.");
    if (const std::optional<Result> problem = checkFolder(folder, ioMessage); problem.has_value()) {
        return *problem;
    }

    // Never overwrite: "page (2).xopp", "page (3).xopp", ...
    const std::string stem = sourceName.substr(0, sourceName.size() - kXoppExtensionLength);
    const std::string extension = sourceName.substr(sourceName.size() - kXoppExtensionLength);
    fs::path target = folder / toPath(sourceName);
    for (size_t counter = 2; pathExists(target); ++counter) {
        target = folder / toPath(stem + " (" + std::to_string(counter) + ")" + extension);
    }

    std::error_code copyEc;
    fs::copy_file(source, target, fs::copy_options::none, copyEc);
    if (copyEc) {
        g_message("XOPP-NOTEBOOK-FS: cannot copy \"%s\" to \"%s\": %s", toUtf8(source).c_str(),
                  toUtf8(target).c_str(), copyEc.message().c_str());
        if (copyEc != std::errc::file_exists) {
            // Do not touch a pre-existing file that only won a race with the existence check.
            std::error_code removeEc;
            fs::remove(target, removeEc);
            if (removeEc) {
                g_message("XOPP-NOTEBOOK-FS: cannot remove partial \"%s\": %s", toUtf8(target).c_str(),
                          removeEc.message().c_str());
            }
        }
        const Error error = errorFromCode(copyEc);
        return makeResult(error, target, reasonFor(error, ioMessage));
    }

    g_message("XOPP-NOTEBOOK-FS: copied \"%s\" to \"%s\"", toUtf8(source).c_str(), toUtf8(target).c_str());
    return makeResult(Error::None, target, std::string());
}

auto createPageFromPdf(const fs::path& pdf, const fs::path& folder, const std::string& name) -> Result {
    std::string baseName = trimmed(name);
    if (pdf.empty()) {
        return makeResult(Error::IoError, pdf, _("The selected PDF does not exist."));
    }

    std::error_code ec;
    fs::path pdfPath = fs::absolute(pdf, ec);
    if (ec || pdfPath.empty()) {
        pdfPath = pdf;
    }
    pdfPath = pdfPath.lexically_normal();

    if (!fs::is_regular_file(pdfPath, ec)) {
        return makeResult(Error::IoError, pdfPath, _("The selected PDF does not exist."));
    }
    if (!hasPdfExtension(fileNameUtf8(pdfPath))) {
        return makeResult(Error::InvalidName, pdfPath, _("The selected file is not a PDF."));
    }

    if (baseName.empty()) {
        baseName = toUtf8(pdfPath.stem());
    }
    if (const std::optional<std::string> reason = validateName(baseName); reason.has_value()) {
        return makeResult(Error::InvalidName, fs::path(), *reason);
    }

    const std::string ioMessage = _("The page could not be created from the PDF.");
    if (const std::optional<Result> problem = checkFolder(folder, ioMessage); problem.has_value()) {
        return *problem;
    }

    const std::string fileName = pageFileName(baseName);
    const std::string stem = baseNameOf(fileName);
    fs::path target = folder / toPath(fileName);
    for (size_t counter = 2; pathExists(target); ++counter) {
        target = folder / toPath(stem + " (" + std::to_string(counter) + ").xopp");
    }

    DocumentHandler handler;
    Document document(&handler);
    if (!document.readPdf(pdfPath, /*initPages=*/true, /*attachToDocument=*/false)) {
        return makeResult(Error::IoError, pdfPath,
                          std::string(_("The PDF could not be read.")) + "\n" + document.getLastErrorMsg());
    }

    SaveHandler saver;
    saver.prepareSave(&document, target);
    saver.saveTo(target);
    if (!saver.getErrorMessage().empty() || !fs::is_regular_file(target, ec)) {
        std::error_code removeEc;
        fs::remove(target, removeEc);
        return makeResult(Error::IoError, target, saver.getErrorMessage().empty() ?
                                                        std::string(ioMessage) :
                                                        saver.getErrorMessage());
    }

    g_message("XOPP-NOTEBOOK-FS: created page \"%s\" from PDF \"%s\"", toUtf8(target).c_str(),
              toUtf8(pdfPath).c_str());
    return makeResult(Error::None, target, std::string());
}

auto renamePage(const fs::path& page, const std::string& newBaseName) -> Result {
    if (const std::optional<std::string> reason = validateName(newBaseName); reason.has_value()) {
        return makeResult(Error::InvalidName, fs::path(), *reason);
    }

    std::error_code ec;
    if (!fs::is_regular_file(page, ec)) {
        return makeResult(Error::IoError, page, _("The selected file is not a page."));
    }
    if (!hasXoppExtension(fileNameUtf8(page))) {
        return makeResult(Error::InvalidName, page, _("Only .xopp files can be renamed as pages."));
    }

    const fs::path target = page.parent_path() / toPath(pageFileName(newBaseName));
    if (target == page) {
        return makeResult(Error::None, page, std::string());
    }
    if (pathExists(target)) {
        return makeResult(Error::AlreadyExists, target, _("A page with this name already exists."));
    }

    fs::rename(page, target, ec);
    if (ec) {
        return failureFromCode(ec, target, _("The page could not be renamed."));
    }
    g_message("XOPP-NOTEBOOK-FS: renamed page \"%s\" to \"%s\"", toUtf8(page).c_str(), toUtf8(target).c_str());
    return makeResult(Error::None, target, std::string());
}

auto renameDirectory(const fs::path& directory, const std::string& newName) -> Result {
    const std::string cleanName = trimmed(newName);
    if (const std::optional<std::string> reason = validateName(cleanName); reason.has_value()) {
        return makeResult(Error::InvalidName, fs::path(), *reason);
    }

    const std::string ioMessage = _("The folder could not be renamed.");
    if (const std::optional<Result> problem = checkFolder(directory, ioMessage); problem.has_value()) {
        return *problem;
    }

    const fs::path target = directory.parent_path() / toPath(cleanName);
    if (target == directory) {
        return makeResult(Error::None, directory, std::string());
    }
    if (pathExists(target)) {
        return makeResult(Error::AlreadyExists, target, _("A folder with this name already exists."));
    }

    std::error_code ec;
    fs::rename(directory, target, ec);
    if (ec) {
        return failureFromCode(ec, target, ioMessage);
    }
    g_message("XOPP-NOTEBOOK-FS: renamed directory \"%s\" to \"%s\"", toUtf8(directory).c_str(),
              toUtf8(target).c_str());
    return makeResult(Error::None, target, std::string());
}

auto findFirstPage(const fs::path& folder) -> fs::path {
    if (folder.empty()) {
        return {};
    }

    std::error_code ec;
    const bool directory = fs::is_directory(folder, ec);
    if (ec) {
        g_message("XOPP-NOTEBOOK-FS: cannot check \"%s\": %s", toUtf8(folder).c_str(), ec.message().c_str());
        return {};
    }
    if (!directory) {
        return {};
    }

    return findFirstPageIn(folder, 0);
}

}  // namespace NotebookFs
