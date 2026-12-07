#include "MarkdownRenderer.h"

#include <algorithm>  // for min, max
#include <cstring>    // for memcpy
#include <fstream>    // for ofstream
#include <string>     // for string
#include <vector>     // for vector

#include <gdk-pixbuf/gdk-pixbuf.h>  // for gdk_pixbuf_new_from_file
#include <gio/gio.h>                // for GSubprocess
#include <glib.h>                   // for g_dir_make_tmp, g_base64_encode

#include "util/PathUtil.h"    // for getExePath
#include "util/StringUtils.h"  // for char_cast

namespace {

constexpr size_t kMaxSourceBytes = 256 * 1024;
constexpr int kMaxCssWidth = 1600;
constexpr int kRenderWindowHeightCss = 4000;

auto pathExists(const fs::path& p) -> bool {
    std::error_code ec;
    return fs::exists(p, ec);
}

auto pathFromUtf8(const char* text) -> fs::path {
    return fs::path(std::u8string(reinterpret_cast<const char8_t*>(text)));
}

auto candidateAssetDirs() -> std::vector<fs::path> {
    std::vector<fs::path> candidates;
    const fs::path exeDir = Util::getExePath();
    // Installed layout: <prefix>/bin/xournalpp.exe, resources at <prefix>/share/xournalpp/resources.
    candidates.emplace_back(exeDir / ".." / "share" / "xournalpp" / "resources" / "markdown");
    // Some packaging layouts put share next to the executable.
    candidates.emplace_back(exeDir / "share" / "xournalpp" / "resources" / "markdown");
    candidates.emplace_back(Util::getDataPath() / "resources" / "markdown");
    candidates.emplace_back(Util::getInstallUiPath().parent_path() / "resources" / "markdown");
    return candidates;
}

auto findAssetDir() -> fs::path {
    for (const auto& dir: candidateAssetDirs()) {
        if (pathExists(dir / "marked.umd.js") && pathExists(dir / "katex" / "katex.min.js") &&
            pathExists(dir / "katex" / "auto-render.min.js") && pathExists(dir / "katex" / "katex.min.css")) {
            return dir;
        }
    }
    return {};
}

auto findEdge() -> fs::path {
    if (const char* env = g_getenv("XOPP_EDGE_PATH"); env && *env) {
        fs::path p = pathFromUtf8(env);
        if (pathExists(p)) {
            return p;
        }
    }

    std::vector<fs::path> candidates;
#ifdef _WIN32
    if (const char* pf = g_getenv("ProgramFiles(x86)"); pf && *pf) {
        candidates.emplace_back(pathFromUtf8(pf) / "Microsoft" / "Edge" / "Application" / "msedge.exe");
    }
    if (const char* pf = g_getenv("ProgramFiles"); pf && *pf) {
        candidates.emplace_back(pathFromUtf8(pf) / "Microsoft" / "Edge" / "Application" / "msedge.exe");
    }
    if (const char* local = g_getenv("LOCALAPPDATA"); local && *local) {
        candidates.emplace_back(pathFromUtf8(local) / "Microsoft" / "Edge" / "Application" / "msedge.exe");
    }
#endif
    for (const auto& p: candidates) {
        if (pathExists(p)) {
            return p;
        }
    }

    if (gchar* inPath = g_find_program_in_path("msedge.exe")) {
        fs::path p = pathFromUtf8(inPath);
        g_free(inPath);
        if (pathExists(p)) {
            return p;
        }
    }
    return {};
}

auto toFileUri(const fs::path& path) -> std::string {
    GError* error = nullptr;
    gchar* uri = g_filename_to_uri(char_cast(path.u8string().c_str()), nullptr, &error);
    std::string result = uri ? uri : "";
    g_free(uri);
    if (error) {
        g_error_free(error);
    }
    return result;
}

auto replaceAll(std::string text, const std::string& from, const std::string& to) -> std::string {
    size_t pos = 0;
    while ((pos = text.find(from, pos)) != std::string::npos) {
        text.replace(pos, from.size(), to);
        pos += to.size();
    }
    return text;
}

auto buildHtml(const std::string& markdown, int cssWidth, const std::string& textColor, const fs::path& assetDir)
        -> std::string {
    gchar* encoded = g_base64_encode(reinterpret_cast<const guchar*>(markdown.data()), markdown.size());
    std::string sourceBase64 = encoded ? encoded : "";
    g_free(encoded);

    std::string html = R"HTML(<!DOCTYPE html>
<html><head><meta charset="utf-8">
<meta http-equiv="Content-Security-Policy" content="default-src 'none'; style-src 'unsafe-inline' file:; script-src 'unsafe-inline' file:; img-src data: file:; font-src file: data:;">
<link rel="stylesheet" href="{{KATEX_CSS}}">
<style>
  html, body { margin: 0; padding: 0; background: transparent; }
  body {
    width: {{WIDTH}}px;
    color: {{COLOR}};
    font-family: "Segoe UI", "Microsoft YaHei", "Noto Sans CJK SC", "Noto Sans", sans-serif;
    font-size: 18px;
    line-height: 1.55;
    -webkit-font-smoothing: antialiased;
    text-rendering: optimizeLegibility;
  }
  #content { padding: 6px 8px; box-sizing: border-box; overflow-wrap: anywhere; }
  h1 { font-size: 26px; line-height: 1.3; margin: 0.25em 0 0.45em; }
  h2 { font-size: 22px; line-height: 1.32; margin: 0.5em 0 0.35em; }
  h3 { font-size: 19px; line-height: 1.35; margin: 0.5em 0 0.3em; }
  p { margin: 0.4em 0; }
  ul, ol { margin: 0.3em 0 0.3em 1.35em; padding: 0; }
  li { margin: 0.12em 0; }
  blockquote { margin: 0.45em 0; padding: 0.1em 0.8em; border-left: 3px solid currentColor; opacity: 0.85; }
  code { font-family: "Cascadia Mono", Consolas, monospace; font-size: 0.88em; background: rgba(127,127,127,0.16); padding: 0 3px; border-radius: 3px; }
  pre { background: rgba(127,127,127,0.12); padding: 8px 10px; border-radius: 5px; overflow-wrap: anywhere; white-space: pre-wrap; }
  pre code { background: transparent; padding: 0; }
  table { border-collapse: collapse; margin: 0.45em 0; max-width: 100%; }
  th, td { border: 1px solid rgba(127,127,127,0.45); padding: 3px 8px; }
  th { background: rgba(127,127,127,0.12); }
  img { max-width: 100%; }
  a { color: inherit; text-decoration: underline; }
  hr { border: 0; border-top: 1px solid rgba(127,127,127,0.4); margin: 0.6em 0; }
  .katex { font-size: 1.04em; }
  .katex-display { margin: 0.45em 0; }
</style>
<script src="{{MARKED_JS}}"></script>
<script src="{{KATEX_JS}}"></script>
<script src="{{AUTO_RENDER_JS}}"></script>
</head>
<body>
<div id="content"></div>
<script id="xopp-md-source" type="text/plain">{{SOURCE_B64}}</script>
<script>
(function() {
  const source = new TextDecoder().decode(Uint8Array.from(atob(document.getElementById('xopp-md-source').textContent.trim()), c => c.charCodeAt(0)));
  const content = document.getElementById('content');
  try {
    content.innerHTML = marked.parse(source, {gfm: true, breaks: false});
    // Basic sanitising: Markdown is user content; never run embedded scripts or remote loads.
    content.querySelectorAll('script,iframe,object,embed,link,meta,base,form').forEach(e => e.remove());
    content.querySelectorAll('*').forEach(el => {
      for (const attr of Array.from(el.attributes)) {
        if (/^on/i.test(attr.name) || /^javascript:/i.test(attr.value)) {
          el.removeAttribute(attr.name);
        }
      }
    });
    renderMathInElement(content, {
      delimiters: [
        {left: '$$', right: '$$', display: true},
        {left: '$', right: '$', display: false},
        {left: '\\(', right: '\\)', display: false},
        {left: '\\[', right: '\\]', display: true}
      ],
      throwOnError: false,
      errorColor: '#cc2222',
      strict: false,
      trust: false
    });
  } catch (e) {
    content.textContent = 'Markdown render error: ' + e;
  }
  document.fonts.ready.then(() => {
    window.__xoppRenderReady = true;
    document.title = 'READY';
  });
})();
</script>
</body></html>
)HTML";

    html = replaceAll(html, "{{KATEX_CSS}}", toFileUri(assetDir / "katex" / "katex.min.css"));
    html = replaceAll(html, "{{MARKED_JS}}", toFileUri(assetDir / "marked.umd.js"));
    html = replaceAll(html, "{{KATEX_JS}}", toFileUri(assetDir / "katex" / "katex.min.js"));
    html = replaceAll(html, "{{AUTO_RENDER_JS}}", toFileUri(assetDir / "katex" / "auto-render.min.js"));
    html = replaceAll(html, "{{SOURCE_B64}}", sourceBase64);
    html = replaceAll(html, "{{WIDTH}}", std::to_string(cssWidth));
    html = replaceAll(html, "{{COLOR}}", textColor.empty() ? "#111111" : textColor);
    return html;
}

auto cropTransparentPixbuf(GdkPixbuf* src) -> GdkPixbuf* {
    if (!src || gdk_pixbuf_get_n_channels(src) < 4) {
        return nullptr;
    }
    const int width = gdk_pixbuf_get_width(src);
    const int height = gdk_pixbuf_get_height(src);
    const int rowstride = gdk_pixbuf_get_rowstride(src);
    const int channels = gdk_pixbuf_get_n_channels(src);
    const guchar* pixels = gdk_pixbuf_read_pixels(src);

    int minX = width;
    int minY = height;
    int maxX = -1;
    int maxY = -1;
    for (int y = 0; y < height; ++y) {
        const guchar* row = pixels + y * rowstride;
        for (int x = 0; x < width; ++x) {
            if (row[x * channels + 3] != 0) {
                minX = std::min(minX, x);
                maxX = std::max(maxX, x);
                minY = std::min(minY, y);
                maxY = std::max(maxY, y);
            }
        }
    }
    if (maxX < minX || maxY < minY) {
        return nullptr;
    }
    return gdk_pixbuf_new_subpixbuf(src, minX, minY, maxX - minX + 1, maxY - minY + 1);
}

}  // namespace

auto MarkdownRenderer::getAvailabilityError() -> std::string {
    const fs::path assetDir = findAssetDir();
    if (assetDir.empty()) {
        return "Markdown rendering assets are missing. Reinstall Xournal++ Notebook.";
    }
    if (findEdge().empty()) {
        return "Microsoft Edge was not found. Markdown/KaTeX rendering needs Edge (installed by default on "
               "Windows 10/11).";
    }
    return {};
}

auto MarkdownRenderer::isAvailable() -> bool { return getAvailabilityError().empty(); }

auto MarkdownRenderer::render(const std::string& markdown, int cssWidth, const std::string& textColor, int scale)
        -> Result {
    Result result;
    if (markdown.empty()) {
        result.error = "Nothing to render: the clipboard text is empty.";
        return result;
    }
    if (markdown.size() > kMaxSourceBytes) {
        result.error = "The Markdown text is too large. Split it into smaller blocks.";
        return result;
    }

    const fs::path assetDir = findAssetDir();
    const fs::path edge = findEdge();
    if (assetDir.empty()) {
        result.error = "Markdown rendering assets are missing. Reinstall Xournal++ Notebook.";
        return result;
    }
    if (edge.empty()) {
        result.error = "Microsoft Edge was not found. Markdown/KaTeX rendering needs Edge (installed by default on "
                       "Windows 10/11).";
        return result;
    }

    cssWidth = std::clamp(cssWidth, 200, kMaxCssWidth);
    scale = std::clamp(scale, 1, 3);

    GError* error = nullptr;
    gchar* tempDirRaw = g_dir_make_tmp("xopp-md-XXXXXX", &error);
    if (!tempDirRaw) {
        result.error = std::string("Could not create a temporary directory: ") + (error ? error->message : "unknown");
        if (error) {
            g_error_free(error);
        }
        return result;
    }
    const fs::path tempDir = pathFromUtf8(tempDirRaw);
    g_free(tempDirRaw);

    const fs::path htmlPath = tempDir / "block.html";
    const fs::path pngPath = tempDir / "block.png";
    const fs::path profileDir = tempDir / "profile";

    const std::string html = buildHtml(markdown, cssWidth, textColor, assetDir);
    {
        std::ofstream out(htmlPath, std::ios::binary | std::ios::trunc);
        if (!out) {
            result.error = "Could not write the temporary Markdown page.";
            std::error_code ec;
            fs::remove_all(tempDir, ec);
            return result;
        }
        out.write(html.data(), static_cast<std::streamsize>(html.size()));
    }

    std::vector<std::string> args = {
            std::string(char_cast(edge.u8string())),
            "--headless=new",
            "--disable-gpu",
            "--hide-scrollbars",
            "--no-first-run",
            "--no-default-browser-check",
            "--disable-background-networking",
            "--disable-sync",
            "--disable-extensions",
            "--disable-features=Translate,MediaRouter",
            "--user-data-dir=" + std::string(char_cast(profileDir.u8string())),
            "--default-background-color=00000000",
            "--force-device-scale-factor=" + std::to_string(scale),
            "--window-size=" + std::to_string(cssWidth) + "," + std::to_string(kRenderWindowHeightCss),
            "--virtual-time-budget=6000",
            "--run-all-compositor-stages-before-draw",
            "--screenshot=" + std::string(char_cast(pngPath.u8string())),
            "file:///" + std::string(char_cast(htmlPath.generic_u8string())),
    };

    std::vector<char*> argv;
    argv.reserve(args.size() + 1);
    for (auto& arg: args) {
        argv.push_back(arg.data());
    }
    argv.push_back(nullptr);

    constexpr int kRenderTimeoutSeconds = 20;

    GError* spawnError = nullptr;
    GSubprocess* process = g_subprocess_newv(argv.data(),
                                             static_cast<GSubprocessFlags>(G_SUBPROCESS_FLAGS_STDOUT_SILENCE |
                                                                           G_SUBPROCESS_FLAGS_STDERR_SILENCE),
                                             &spawnError);
    int exitStatus = -1;
    bool timedOut = false;
    if (!process) {
        result.error = std::string("Could not start Microsoft Edge: ") + (spawnError ? spawnError->message : "unknown");
        if (spawnError) {
            g_error_free(spawnError);
        }
        std::error_code ec;
        fs::remove_all(tempDir, ec);
        return result;
    }

    const gint64 startUs = g_get_monotonic_time();
    while (!g_subprocess_get_if_exited(process) && !g_subprocess_get_if_signaled(process)) {
        if (g_get_monotonic_time() - startUs > kRenderTimeoutSeconds * G_USEC_PER_SEC) {
            timedOut = true;
            g_subprocess_force_exit(process);
            break;
        }
        g_usleep(50 * 1000);
    }
    g_subprocess_wait(process, nullptr, nullptr);
    if (!timedOut && g_subprocess_get_if_exited(process)) {
        exitStatus = g_subprocess_get_exit_status(process);
    }
    g_object_unref(process);

    if (timedOut) {
        result.error = "Markdown rendering timed out (Microsoft Edge did not finish).";
        std::error_code ec;
        fs::remove_all(tempDir, ec);
        return result;
    }

    // Edge sometimes exits before its screenshot has been flushed/written (especially when a
    // normal Edge browser is already running). Poll briefly instead of failing immediately.
    auto screenshotReady = [&pngPath]() -> bool {
        std::error_code ec;
        const auto size = fs::file_size(pngPath, ec);
        return !ec && size > 0;
    };
    if (!screenshotReady()) {
        for (int i = 0; i < 200; ++i) {  // up to 10 s
            g_usleep(50 * 1000);
            if (screenshotReady()) {
                // Let the writer finish the file before decoding it.
                g_usleep(100 * 1000);
                break;
            }
        }
    }

    if (!screenshotReady()) {
        g_warning("XOPP-MARKDOWN: Edge exit %d but no screenshot at \"%s\"", exitStatus,
                  pngPath.string().c_str());
        result.error = "Markdown rendering did not produce an image (Edge exit code " + std::to_string(exitStatus) +
                       ").";
        std::error_code ec;
        fs::remove_all(tempDir, ec);
        return result;
    }

    GError* pixbufError = nullptr;
    GdkPixbuf* pixbuf = gdk_pixbuf_new_from_file(char_cast(pngPath.u8string().c_str()), &pixbufError);
    if (!pixbuf) {
        result.error = std::string("Could not read the rendered Markdown image: ") +
                       (pixbufError ? pixbufError->message : "unknown");
        if (pixbufError) {
            g_error_free(pixbufError);
        }
        std::error_code ec;
        fs::remove_all(tempDir, ec);
        return result;
    }

    const int rawWidth = gdk_pixbuf_get_width(pixbuf);
    const int rawHeight = gdk_pixbuf_get_height(pixbuf);
    GdkPixbuf* cropped = cropTransparentPixbuf(pixbuf);
    g_object_unref(pixbuf);

    if (!cropped) {
        result.error = "Markdown rendering produced an empty image.";
        std::error_code ec;
        fs::remove_all(tempDir, ec);
        return result;
    }

    const int croppedWidth = gdk_pixbuf_get_width(cropped);
    const int croppedHeight = gdk_pixbuf_get_height(cropped);
    if (croppedHeight >= rawHeight - 2 || croppedWidth >= rawWidth - 2) {
        result.error = "The Markdown block is too large to render in one piece. Split it into smaller blocks.";
        g_object_unref(cropped);
        std::error_code ec;
        fs::remove_all(tempDir, ec);
        return result;
    }

    gchar* pngBuffer = nullptr;
    gsize pngSize = 0;
    GError* saveError = nullptr;
    const gboolean saved =
            gdk_pixbuf_save_to_buffer(cropped, &pngBuffer, &pngSize, "png", &saveError, nullptr);
    if (!saved) {
        result.error = std::string("Could not encode the rendered Markdown image: ") +
                       (saveError ? saveError->message : "unknown");
        if (saveError) {
            g_error_free(saveError);
        }
        g_object_unref(cropped);
        std::error_code ec;
        fs::remove_all(tempDir, ec);
        return result;
    }

    result.png.assign(pngBuffer, pngSize);
    result.width = gdk_pixbuf_get_width(cropped);
    result.height = gdk_pixbuf_get_height(cropped);
    result.scale = scale;

    g_free(pngBuffer);
    g_object_unref(cropped);
    std::error_code ec;
    fs::remove_all(tempDir, ec);
    return result;
}


