/*
 * Xournal++
 *
 * Filesystem helpers for creating notebooks content from the notebook dock.
 *
 * @license GNU GPLv2 or later
 */
#pragma once

#include <optional>  // for optional
#include <string>    // for string

#include "filesystem.h"  // for fs

namespace NotebookFs {

enum class Error {
    None,
    InvalidName,
    AlreadyExists,
    NoSuchDirectory,
    NotADirectory,
    PermissionDenied,
    IoError,
};

struct Result {
    Error error = Error::None;
    fs::path path;
    std::string message;  ///< localized, user-facing (empty on success)

    explicit operator bool() const { return error == Error::None; }
};

/// Page dimensions for a newly created blank .xopp; colors use the .xopp "#AARRGGBB" notation.
struct PageTemplate {
    double width = 612.0;
    double height = 792.0;
    std::string background = "#ffffffff";
};

/// Trim ASCII/Unicode whitespace at both ends.
auto trimmed(const std::string& name) -> std::string;

/**
 * Validates a section/page base name (without the .xopp extension).
 * @return empty optional when valid, otherwise a localized reason.
 */
auto validateName(const std::string& name) -> std::optional<std::string>;

/// Normalizes a user-entered page name to "<base>.xopp" (a .xopp suffix is not duplicated).
auto pageFileName(const std::string& name) -> std::string;

/// Creates "<notebook>/<name>" directory. The notebook must be an existing directory.
auto createSection(const fs::path& notebook, const std::string& name) -> Result;

/// Creates a one-page plain-XML .xopp at "<folder>/<name>.xopp". Never overwrites.
auto createBlankPage(const fs::path& folder, const std::string& name, const PageTemplate& pageTemplate)
        -> Result;

/**
 * Copies an existing .xopp into folder. On name collisions a " (2)", " (3)", ... suffix is added.
 * The source file is left untouched.
 */
auto copyExistingPage(const fs::path& source, const fs::path& folder) -> Result;

/**
 * Creates a .xopp using every page of a PDF as its background page. The PDF is referenced by
 * the new document (relative path), not copied. Never overwrites: name collisions get " (2)", ...
 */
auto createPageFromPdf(const fs::path& pdf, const fs::path& folder, const std::string& name) -> Result;

/// Renames a page file inside its folder. newBaseName may include .xopp. Never overwrites.
auto renamePage(const fs::path& page, const std::string& newBaseName) -> Result;

/// Renames a directory inside its parent. Never overwrites.
auto renameDirectory(const fs::path& directory, const std::string& newName) -> Result;

/// First .xopp below folder (sorted); recurses into sections. Empty when none is found.
auto findFirstPage(const fs::path& folder) -> fs::path;

}  // namespace NotebookFs
