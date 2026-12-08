#include "MarkdownRenderer.h"

#include <algorithm>  // for min, max
#include <atomic>
#include <chrono>
#include <condition_variable>
#include <cstring>
#include <deque>
#include <fstream>
#include <map>
#include <mutex>
#include <string>
#include <thread>
#include <vector>

#include <curl/curl.h>
#include <gdk-pixbuf/gdk-pixbuf.h>
#include <gio/gio.h>
#include <glib.h>
#include <json-glib/json-glib.h>

#include "util/PathUtil.h"    // for getExePath
#include "util/StringUtils.h"  // for char_cast

namespace {

constexpr size_t kMaxSourceBytes = 256 * 1024;
constexpr int kMaxCssWidth = 1600;
constexpr int kRenderTimeoutSeconds = 15;
constexpr int kStartupTimeoutSeconds = 20;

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
    candidates.emplace_back(exeDir / ".." / "share" / "xournalpp" / "resources" / "markdown");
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

auto jsonQuote(const std::string& value) -> std::string {
    std::string out;
    out.reserve(value.size() + 2);
    out.push_back('"');
    for (unsigned char c: value) {
        switch (c) {
            case '"':
                out += "\\\"";
                break;
            case '\\':
                out += "\\\\";
                break;
            case '\b':
                out += "\\b";
                break;
            case '\f':
                out += "\\f";
                break;
            case '\n':
                out += "\\n";
                break;
            case '\r':
                out += "\\r";
                break;
            case '\t':
                out += "\\t";
                break;
            default:
                if (c < 0x20) {
                    char buf[7];
                    g_snprintf(buf, sizeof(buf), "\\u%04x", c);
                    out += buf;
                } else {
                    out.push_back(static_cast<char>(c));
                }
        }
    }
    out.push_back('"');
    return out;
}

auto buildRendererHtml(const fs::path& assetDir) -> std::string {
    std::string html = R"HTML(<!DOCTYPE html>
<html><head><meta charset="utf-8">
<link rel="stylesheet" href="{{KATEX_CSS}}">
<style>
  html, body { margin: 0; padding: 0; background: transparent; }
  body {
    width: 700px;
    color: #111111;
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
<script>
window.render = async function(b64, width, color) {
  document.body.style.width = width + 'px';
  document.body.style.color = color || '#111111';
  const bytes = Uint8Array.from(atob(b64), c => c.charCodeAt(0));
  const source = new TextDecoder().decode(bytes);
  const content = document.getElementById('content');
  content.innerHTML = marked.parse(source, {gfm: true, breaks: false});
  content.querySelectorAll('script,iframe,object,embed,link,meta,base,form,style').forEach(e => e.remove());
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
  await document.fonts.ready;
  await new Promise(r => requestAnimationFrame(() => requestAnimationFrame(r)));
  const rect = content.getBoundingClientRect();
  return {width: Math.ceil(rect.width), height: Math.ceil(rect.height)};
};
document.title = 'RENDERER_READY';
</script>
</body></html>
)HTML";

    html = replaceAll(html, "{{KATEX_CSS}}", toFileUri(assetDir / "katex" / "katex.min.css"));
    html = replaceAll(html, "{{MARKED_JS}}", toFileUri(assetDir / "marked.umd.js"));
    html = replaceAll(html, "{{KATEX_JS}}", toFileUri(assetDir / "katex" / "katex.min.js"));
    html = replaceAll(html, "{{AUTO_RENDER_JS}}", toFileUri(assetDir / "katex" / "auto-render.min.js"));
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

size_t writeStringCallback(char* ptr, size_t size, size_t nmemb, void* userdata) {
    auto* out = static_cast<std::string*>(userdata);
    out->append(ptr, size * nmemb);
    return size * nmemb;
}

auto httpGet(const std::string& url, std::string& body) -> bool {
    CURL* curl = curl_easy_init();
    if (!curl) {
        return false;
    }
    body.clear();
    curl_easy_setopt(curl, CURLOPT_URL, url.c_str());
    curl_easy_setopt(curl, CURLOPT_WRITEFUNCTION, writeStringCallback);
    curl_easy_setopt(curl, CURLOPT_WRITEDATA, &body);
    curl_easy_setopt(curl, CURLOPT_TIMEOUT_MS, 3000L);
    curl_easy_setopt(curl, CURLOPT_NOPROXY, "*");
    curl_easy_setopt(curl, CURLOPT_CONNECTTIMEOUT_MS, 3000L);
    const CURLcode rc = curl_easy_perform(curl);
    long status = 0;
    curl_easy_getinfo(curl, CURLINFO_RESPONSE_CODE, &status);
    curl_easy_cleanup(curl);
    return rc == CURLE_OK && status >= 200 && status < 300;
}

class RendererService {
public:
    ~RendererService() { shutdown(); }

    void prewarm() {
        std::lock_guard lock(startMutex);
        if (started) {
            return;
        }
        started = true;
        starter = std::thread([this] { startInternal(); });
    }

    auto render(const std::string& markdown, int cssWidth, const std::string& textColor, int scale,
                MarkdownRenderer::Result& result) -> bool {
        prewarm();
        {
            std::unique_lock lock(stateMutex);
            const bool ready = stateCv.wait_for(lock, std::chrono::seconds(kStartupTimeoutSeconds),
                                                [this] { return state == State::READY || state == State::FAILED; });
            if (!ready || state == State::FAILED) {
                result.error = ready ? startupError : "Timed out while starting the Markdown rendering service.";
                return false;
            }
        }

        std::lock_guard renderLock(renderMutex);
        if (!ws || state != State::READY) {
            result.error = "The Markdown rendering service is not running.";
            return false;
        }

        cssWidth = std::clamp(cssWidth, 200, kMaxCssWidth);
        scale = std::clamp(scale, 1, 3);

        gchar* encoded = g_base64_encode(reinterpret_cast<const guchar*>(markdown.data()), markdown.size());
        const std::string sourceBase64 = encoded ? encoded : "";
        g_free(encoded);

        const std::string expression = "window.render(\"" + sourceBase64 + "\"," + std::to_string(cssWidth) + ",\"" +
                                       textColor + "\")";
        const std::string evalParams = "{\"expression\":" + jsonQuote(expression) +
                                       ",\"awaitPromise\":true,\"returnByValue\":true}";
        std::string reply;
        // The page must already have the target viewport width before it measures and wraps the
        // block, otherwise the measurement uses the previous render's width.
        const std::string initialMetrics = "{\"width\":" + std::to_string(cssWidth) +
                                           ",\"height\":4000,\"deviceScaleFactor\":" + std::to_string(scale) +
                                           ",\"mobile\":false}";
        if (!call("Emulation.setDeviceMetricsOverride", initialMetrics, reply)) {
            result.error = "Could not set the Markdown renderer viewport.";
            return false;
        }
        if (!call("Runtime.evaluate", evalParams, reply)) {
            result.error = "The Markdown renderer did not respond.";
            return false;
        }

        int contentWidth = 0;
        int contentHeight = 0;
        if (!parseRenderSize(reply, contentWidth, contentHeight, result.error)) {
            return false;
        }
        if (contentWidth <= 0 || contentHeight <= 0) {
            result.error = "Markdown rendering produced an empty image.";
            return false;
        }
        g_message("XOPP-MARKDOWN: service css=%d content=%dx%d", cssWidth, contentWidth, contentHeight);

        const std::string metrics = "{\"width\":" + std::to_string(contentWidth) +
                                    ",\"height\":" + std::to_string(contentHeight) +
                                    ",\"deviceScaleFactor\":" + std::to_string(scale) + ",\"mobile\":false}";
        if (!call("Emulation.setDeviceMetricsOverride", metrics, reply)) {
            result.error = "Could not set the Markdown renderer viewport.";
            return false;
        }
        // Force layout at the final viewport before capturing.
        if (!call("Runtime.evaluate",
                  "{\"expression\":\"document.body.offsetHeight\",\"returnByValue\":true}", reply)) {
            result.error = "The Markdown renderer did not repaint.";
            return false;
        }

        const std::string clip = "{\"x\":0,\"y\":0,\"width\":" + std::to_string(contentWidth) +
                                 ",\"height\":" + std::to_string(contentHeight) + ",\"scale\":1}";
        const std::string shotParams =
                "{\"format\":\"png\",\"fromSurface\":true,\"captureBeyondViewport\":true,\"clip\":" + clip + "}";
        if (!call("Page.captureScreenshot", shotParams, reply)) {
            result.error = "The Markdown renderer could not capture the block.";
            return false;
        }

        std::string pngData;
        if (!parseScreenshot(reply, pngData, result.error)) {
            return false;
        }

        GError* pixbufError = nullptr;
        // Decode through a loader: GdkPixbuf cannot take an arbitrary encoded buffer directly.
        GdkPixbufLoader* loader = gdk_pixbuf_loader_new();
        if (!gdk_pixbuf_loader_write(loader, reinterpret_cast<const guchar*>(pngData.data()), pngData.size(),
                                     &pixbufError) ||
            !gdk_pixbuf_loader_close(loader, &pixbufError)) {
            result.error = std::string("Could not decode the rendered Markdown image: ") +
                           (pixbufError ? pixbufError->message : "unknown");
            if (pixbufError) {
                g_error_free(pixbufError);
            }
            g_object_unref(loader);
            return false;
        }
        GdkPixbuf* raw = gdk_pixbuf_loader_get_pixbuf(loader);
        if (!raw) {
            result.error = "The rendered Markdown image is empty.";
            g_object_unref(loader);
            return false;
        }
        g_object_ref(raw);

        const int rawWidth = gdk_pixbuf_get_width(raw);
        const int rawHeight = gdk_pixbuf_get_height(raw);
        GdkPixbuf* cropped = cropTransparentPixbuf(raw);
        g_object_unref(raw);
        if (!cropped) {
            result.error = "Markdown rendering produced an empty image.";
            g_object_unref(loader);
            return false;
        }

        const int croppedWidth = gdk_pixbuf_get_width(cropped);
        const int croppedHeight = gdk_pixbuf_get_height(cropped);
        if (croppedHeight >= rawHeight - 2 || croppedWidth >= rawWidth - 2) {
            result.error = "The Markdown block is too large to render in one piece. Split it into smaller blocks.";
            g_object_unref(cropped);
            g_object_unref(loader);
            return false;
        }

        gchar* pngBuffer = nullptr;
        gsize pngSize = 0;
        GError* saveError = nullptr;
        if (!gdk_pixbuf_save_to_buffer(cropped, &pngBuffer, &pngSize, "png", &saveError, nullptr)) {
            result.error = std::string("Could not encode the rendered Markdown image: ") +
                           (saveError ? saveError->message : "unknown");
            if (saveError) {
                g_error_free(saveError);
            }
            g_object_unref(cropped);
            g_object_unref(loader);
            return false;
        }

        result.png.assign(pngBuffer, pngSize);
        result.width = croppedWidth;
        result.height = croppedHeight;
        result.scale = scale;
        g_free(pngBuffer);
        g_object_unref(cropped);
        g_object_unref(loader);
        return true;
    }

    void shutdown() {
        {
            std::lock_guard lock(stateMutex);
            if (shuttingDown) {
                return;
            }
            shuttingDown = true;
            state = State::FAILED;
        }
        stateCv.notify_all();
        if (starter.joinable() && starter.get_id() != std::this_thread::get_id()) {
            starter.join();
        }
        {
            std::lock_guard lock(renderMutex);
            if (browserWs) {
                // Ask Edge to close the whole browser tree (rendering page + GPU/renderer
                // children). Killing only the launcher would leave the child processes behind.
                const std::string closeCommand = "{\"id\":1,\"method\":\"Browser.close\"}";
                size_t sent = 0;
                curl_ws_send(browserWs, closeCommand.data(), closeCommand.size(), &sent, 0, CURLWS_TEXT);
                curl_easy_cleanup(browserWs);
                browserWs = nullptr;
            }
            if (ws) {
                curl_easy_cleanup(ws);
                ws = nullptr;
            }
        }
        if (process) {
            g_subprocess_force_exit(process);
            g_subprocess_wait(process, nullptr, nullptr);
            g_object_unref(process);
            process = nullptr;
        }
    }

private:
    enum class State { IDLE, STARTING, READY, FAILED };

    void setFailed(const std::string& message) {
        {
            std::lock_guard lock(stateMutex);
            startupError = message;
            state = State::FAILED;
        }
        stateCv.notify_all();
    }

    void startInternal() {
        {
            std::lock_guard lock(stateMutex);
            state = State::STARTING;
        }

        const fs::path assetDir = findAssetDir();
        const fs::path edge = findEdge();
        if (assetDir.empty()) {
            setFailed("Markdown rendering assets are missing. Reinstall Xournal++ Notebook.");
            return;
        }
        if (edge.empty()) {
            setFailed("Microsoft Edge was not found. Markdown/KaTeX rendering needs Edge (installed by default on "
                      "Windows 10/11).");
            return;
        }

        static std::once_flag curlOnce;
        std::call_once(curlOnce, [] { curl_global_init(CURL_GLOBAL_DEFAULT); });

        const fs::path cacheDir =
                pathFromUtf8(g_get_user_cache_dir()) / "xournalpp" / "markdown-renderer";
        std::error_code ec;
        fs::create_directories(cacheDir, ec);
        const fs::path profileDir = cacheDir / "profile";
        fs::create_directories(profileDir, ec);
        fs::remove(profileDir / "DevToolsActivePort", ec);

        const fs::path htmlPath = cacheDir / "renderer.html";
        {
            std::ofstream out(htmlPath, std::ios::binary | std::ios::trunc);
            if (!out) {
                setFailed("Could not write the Markdown renderer page.");
                return;
            }
            const std::string html = buildRendererHtml(assetDir);
            out.write(html.data(), static_cast<std::streamsize>(html.size()));
        }

        std::vector<std::string> args = {
                std::string(char_cast(edge.u8string())),
                "--headless=new",
                "--disable-gpu",
                "--hide-scrollbars",
                "--no-first-run",
                "--no-default-browser-check",
                "--disable-extensions",
                "--disable-sync",
                "--disable-background-networking",
                "--disable-component-extensions-with-background-pages",
                "--disable-features=Translate,MediaRouter",
                "--user-data-dir=" + std::string(char_cast(profileDir.u8string())),
                "--remote-debugging-port=0",
                "file:///" + std::string(char_cast(htmlPath.generic_u8string())),
        };
        std::vector<char*> argv;
        argv.reserve(args.size() + 1);
        for (auto& arg: args) {
            argv.push_back(arg.data());
        }
        argv.push_back(nullptr);

        GError* spawnError = nullptr;
        process = g_subprocess_newv(argv.data(),
                                    static_cast<GSubprocessFlags>(G_SUBPROCESS_FLAGS_STDOUT_SILENCE |
                                                                  G_SUBPROCESS_FLAGS_STDERR_SILENCE),
                                    &spawnError);
        if (!process) {
            setFailed(std::string("Could not start Microsoft Edge: ") +
                      (spawnError ? spawnError->message : "unknown"));
            if (spawnError) {
                g_error_free(spawnError);
            }
            return;
        }

        int port = 0;
        const gint64 startUs = g_get_monotonic_time();
        while (g_get_monotonic_time() - startUs < kStartupTimeoutSeconds * G_USEC_PER_SEC) {
            gchar* raw = nullptr;
            if (g_file_get_contents(char_cast((profileDir / "DevToolsActivePort").u8string().c_str()), &raw,
                                    nullptr, nullptr)) {
                port = std::atoi(raw);
                g_free(raw);
                if (port > 0) {
                    break;
                }
            }
            g_usleep(100 * 1000);
        }
        if (port <= 0) {
            setFailed("Microsoft Edge did not expose its debugging port.");
            return;
        }

        std::string wsUrl;
        const gint64 listDeadline = g_get_monotonic_time() + 10 * G_USEC_PER_SEC;
        while (g_get_monotonic_time() < listDeadline) {
            std::string list;
            const std::string listUrl = "http://127.0.0.1:" + std::to_string(port) + "/json/list";
            if (httpGet(listUrl, list) && findPageTarget(list, wsUrl)) {
                break;
            }
            g_usleep(100 * 1000);
        }
        if (wsUrl.empty()) {
            setFailed("The Markdown renderer page did not load.");
            return;
        }

        ws = curl_easy_init();
        if (!ws) {
            setFailed("Could not initialize the Markdown renderer connection.");
            return;
        }
        curl_easy_setopt(ws, CURLOPT_URL, wsUrl.c_str());
        curl_easy_setopt(ws, CURLOPT_CONNECT_ONLY, 2L);
        curl_easy_setopt(ws, CURLOPT_NOPROXY, "*");
        curl_easy_setopt(ws, CURLOPT_CONNECTTIMEOUT_MS, 5000L);
        // WebSocket commands must not wedge the render worker if Edge dies.
        curl_easy_setopt(ws, CURLOPT_TIMEOUT_MS, 20000L);
        const CURLcode connectRc = curl_easy_perform(ws);
        if (connectRc != CURLE_OK) {
            setFailed("Could not connect to the Markdown renderer.");
            return;
        }

        // Keep a browser-level connection so shutdown can close Edge's whole process tree.
        std::string versionJson;
        if (httpGet("http://127.0.0.1:" + std::to_string(port) + "/json/version", versionJson)) {
            std::string browserWsUrl = findBrowserWebSocket(versionJson);
            if (!browserWsUrl.empty()) {
                browserWs = curl_easy_init();
                if (browserWs) {
                    curl_easy_setopt(browserWs, CURLOPT_URL, browserWsUrl.c_str());
                    curl_easy_setopt(browserWs, CURLOPT_CONNECT_ONLY, 2L);
                    curl_easy_setopt(browserWs, CURLOPT_NOPROXY, "*");
                    curl_easy_setopt(browserWs, CURLOPT_CONNECTTIMEOUT_MS, 5000L);
                    if (curl_easy_perform(browserWs) != CURLE_OK) {
                        curl_easy_cleanup(browserWs);
                        browserWs = nullptr;
                    }
                }
            }
        }

        // Wait for the page's render function, and make the page background transparent.
        bool pageReady = false;
        for (int i = 0; i < 100; ++i) {
            std::string reply;
            if (call("Runtime.evaluate", "{\"expression\":\"typeof window.render === 'function'\","
                                         "\"returnByValue\":true}",
                     reply)) {
                bool hasRender = false;
                if (parseBoolValue(reply, "result", "result", hasRender) && hasRender) {
                    pageReady = true;
                    break;
                }
            }
            g_usleep(100 * 1000);
        }
        if (!pageReady) {
            setFailed("The Markdown renderer page did not become ready.");
            return;
        }

        std::string reply;
        if (!call("Emulation.setDefaultBackgroundColorOverride",
                  "{\"color\":{\"r\":0,\"g\":0,\"b\":0,\"a\":0}}", reply)) {
            setFailed("Could not configure the Markdown renderer background.");
            return;
        }

        {
            std::lock_guard lock(stateMutex);
            state = State::READY;
        }
        stateCv.notify_all();
    }

    auto findBrowserWebSocket(const std::string& json) -> std::string {
        JsonParser* parser = json_parser_new();
        GError* error = nullptr;
        std::string result;
        if (json_parser_load_from_data(parser, json.c_str(), static_cast<gssize>(json.size()), &error)) {
            JsonNode* root = json_parser_get_root(parser);
            if (root && JSON_NODE_HOLDS_OBJECT(root)) {
                JsonObject* obj = json_node_get_object(root);
                const char* ws = json_object_get_string_member_with_default(obj, "webSocketDebuggerUrl", "");
                if (ws) {
                    result = ws;
                }
            }
        }
        if (error) {
            g_error_free(error);
        }
        g_object_unref(parser);
        return result;
    }

    auto findPageTarget(const std::string& json, std::string& wsUrl) -> bool {
        JsonParser* parser = json_parser_new();
        GError* error = nullptr;
        const bool loaded = json_parser_load_from_data(parser, json.c_str(), static_cast<gssize>(json.size()), &error);
        if (!loaded) {
            if (error) {
                g_error_free(error);
            }
            g_object_unref(parser);
            return false;
        }
        bool found = false;
        JsonNode* root = json_parser_get_root(parser);
        if (root && JSON_NODE_HOLDS_ARRAY(root)) {
            JsonArray* array = json_node_get_array(root);
            const guint n = json_array_get_length(array);
            for (guint i = 0; i < n; ++i) {
                JsonObject* obj = json_array_get_object_element(array, i);
                if (!obj) {
                    continue;
                }
                const char* type = json_object_get_string_member_with_default(obj, "type", "");
                const char* url = json_object_get_string_member_with_default(obj, "url", "");
                if (g_strcmp0(type, "page") == 0 && strstr(url, "renderer.html")) {
                    const char* ws = json_object_get_string_member_with_default(obj, "webSocketDebuggerUrl", "");
                    if (ws && *ws) {
                        wsUrl = ws;
                        found = true;
                    }
                    break;
                }
            }
        }
        g_object_unref(parser);
        return found;
    }

    auto call(const std::string& method, const std::string& params, std::string& reply) -> bool {
        const int id = ++nextId;
        const std::string command = "{\"id\":" + std::to_string(id) + ",\"method\":" + jsonQuote(method) +
                                    (params.empty() ? "" : ",\"params\":" + params) + "}";
        if (!sendText(command)) {
            return false;
        }

        const gint64 deadline = g_get_monotonic_time() + kRenderTimeoutSeconds * G_USEC_PER_SEC;
        GByteArray* buffer = g_byte_array_new();
        bool ok = false;
        while (g_get_monotonic_time() < deadline) {
            char chunk[65536];
            size_t received = 0;
            const curl_ws_frame* meta = nullptr;
            const CURLcode rc = curl_ws_recv(ws, chunk, sizeof(chunk), &received, &meta);
            if (rc == CURLE_AGAIN) {
                g_usleep(2 * 1000);
                continue;
            }
            if (rc != CURLE_OK) {
                break;
            }
            if (received > 0) {
                g_byte_array_append(buffer, reinterpret_cast<const guint8*>(chunk), received);
            }
            const bool frameComplete = !meta || meta->bytesleft == 0;
            if (!frameComplete) {
                continue;
            }
            reply.assign(reinterpret_cast<const char*>(buffer->data), buffer->len);
            g_byte_array_set_size(buffer, 0);
            if (reply.find("\"id\":" + std::to_string(id)) != std::string::npos) {
                ok = true;
                break;
            }
        }
        g_byte_array_free(buffer, TRUE);

        if (!ok) {
            return false;
        }
        if (reply.find("\"error\"") != std::string::npos) {
            JsonParser* parser = json_parser_new();
            GError* error = nullptr;
            if (json_parser_load_from_data(parser, reply.c_str(), static_cast<gssize>(reply.size()), &error)) {
                JsonNode* root = json_parser_get_root(parser);
                if (root && JSON_NODE_HOLDS_OBJECT(root)) {
                    JsonObject* obj = json_node_get_object(root);
                    if (json_object_has_member(obj, "error")) {
                        JsonObject* err = json_object_get_object_member(obj, "error");
                        const char* message =
                                err ? json_object_get_string_member_with_default(err, "message", "unknown") : "unknown";
                        startupError = message ? message : "unknown";
                    }
                }
            }
            if (error) {
                g_error_free(error);
            }
            g_object_unref(parser);
            return false;
        }
        return true;
    }

    auto sendText(const std::string& text) -> bool {
        size_t offset = 0;
        const gint64 deadline = g_get_monotonic_time() + kRenderTimeoutSeconds * G_USEC_PER_SEC;
        while (offset < text.size() && g_get_monotonic_time() < deadline) {
            size_t sent = 0;
            const CURLcode rc = curl_ws_send(ws, text.data() + offset, text.size() - offset, &sent, 0, CURLWS_TEXT);
            if (rc == CURLE_OK) {
                offset += sent;
            } else if (rc == CURLE_AGAIN) {
                g_usleep(2 * 1000);
            } else {
                return false;
            }
        }
        return offset == text.size();
    }

    auto parseRenderSize(const std::string& reply, int& width, int& height, std::string& error) -> bool {
        JsonParser* parser = json_parser_new();
        GError* parseError = nullptr;
        if (!json_parser_load_from_data(parser, reply.c_str(), static_cast<gssize>(reply.size()), &parseError)) {
            error = "Could not parse the Markdown renderer response.";
            if (parseError) {
                g_error_free(parseError);
            }
            g_object_unref(parser);
            return false;
        }
        bool ok = false;
        JsonNode* root = json_parser_get_root(parser);
        if (root && JSON_NODE_HOLDS_OBJECT(root)) {
            JsonObject* obj = json_node_get_object(root);
            JsonObject* result = json_object_get_object_member(obj, "result");
            JsonObject* inner = result ? json_object_get_object_member(result, "result") : nullptr;
            JsonObject* value = inner ? json_object_get_object_member(inner, "value") : nullptr;
            if (value) {
                width = static_cast<int>(json_object_get_double_member_with_default(value, "width", 0));
                height = static_cast<int>(json_object_get_double_member_with_default(value, "height", 0));
                ok = width > 0 && height > 0;
            }
            if (!ok) {
                JsonObject* details = result ? json_object_get_object_member(result, "exceptionDetails") : nullptr;
                if (details) {
                    error = "The Markdown renderer reported an error.";
                }
            }
        }
        if (!ok && error.empty()) {
            error = "Markdown rendering produced an empty image.";
        }
        g_object_unref(parser);
        return ok;
    }

    auto parseScreenshot(const std::string& reply, std::string& png, std::string& error) -> bool {
        JsonParser* parser = json_parser_new();
        GError* parseError = nullptr;
        if (!json_parser_load_from_data(parser, reply.c_str(), static_cast<gssize>(reply.size()), &parseError)) {
            error = "Could not parse the rendered Markdown image.";
            if (parseError) {
                g_error_free(parseError);
            }
            g_object_unref(parser);
            return false;
        }
        bool ok = false;
        JsonNode* root = json_parser_get_root(parser);
        if (root && JSON_NODE_HOLDS_OBJECT(root)) {
            JsonObject* obj = json_node_get_object(root);
            JsonObject* result = json_object_get_object_member(obj, "result");
            if (result && json_object_has_member(result, "data")) {
                const char* encoded = json_object_get_string_member(result, "data");
                gsize length = 0;
                guchar* decoded = g_base64_decode(encoded, &length);
                if (decoded && length > 0) {
                    png.assign(reinterpret_cast<const char*>(decoded), length);
                    ok = true;
                }
                g_free(decoded);
            }
        }
        if (!ok) {
            error = "The Markdown renderer did not return an image.";
        }
        g_object_unref(parser);
        return ok;
    }

    auto parseBoolValue(const std::string& reply, const char* /*outer*/, const char* /*inner*/, bool& value) -> bool {
        JsonParser* parser = json_parser_new();
        GError* error = nullptr;
        if (!json_parser_load_from_data(parser, reply.c_str(), static_cast<gssize>(reply.size()), &error)) {
            if (error) {
                g_error_free(error);
            }
            g_object_unref(parser);
            return false;
        }
        bool ok = false;
        JsonNode* root = json_parser_get_root(parser);
        if (root && JSON_NODE_HOLDS_OBJECT(root)) {
            JsonObject* obj = json_node_get_object(root);
            JsonObject* result = json_object_get_object_member(obj, "result");
            if (result) {
                JsonNode* node = json_object_get_member(result, "result");
                if (node) {
                    JsonNode* valueNode = json_node_get_object(node) ? json_object_get_member(json_node_get_object(node), "value") : nullptr;
                    if (valueNode && JSON_NODE_HOLDS_VALUE(valueNode)) {
                        value = json_node_get_boolean(valueNode);
                        ok = true;
                    }
                }
            }
        }
        g_object_unref(parser);
        return ok;
    }

    std::mutex startMutex;
    std::thread starter;
    std::atomic<bool> started{false};
    std::mutex stateMutex;
    std::condition_variable stateCv;
    State state = State::IDLE;
    std::string startupError;
    bool shuttingDown = false;

    std::mutex renderMutex;
    CURL* ws = nullptr;
    CURL* browserWs = nullptr;
    GSubprocess* process = nullptr;
    int nextId = 0;
};

auto service() -> RendererService& {
    static RendererService instance;
    return instance;
}

std::mutex cacheMutex;
std::map<std::string, MarkdownRenderer::Result> renderCache;
std::deque<std::string> renderCacheOrder;
constexpr size_t kRenderCacheEntries = 24;

auto makeCacheKey(const std::string& source, int width, const std::string& color, int scale) -> std::string {
    return std::to_string(width) + "|" + std::to_string(scale) + "|" + color + "|" + source;
}

auto cacheGet(const std::string& key, MarkdownRenderer::Result& result) -> bool {
    std::lock_guard lock(cacheMutex);
    const auto it = renderCache.find(key);
    if (it == renderCache.end()) {
        return false;
    }
    result = it->second;
    return true;
}

void cachePut(const std::string& key, const MarkdownRenderer::Result& result) {
    std::lock_guard lock(cacheMutex);
    if (renderCache.find(key) != renderCache.end()) {
        return;
    }
    renderCache.emplace(key, result);
    renderCacheOrder.push_back(key);
    while (renderCacheOrder.size() > kRenderCacheEntries) {
        renderCache.erase(renderCacheOrder.front());
        renderCacheOrder.pop_front();
    }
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

void MarkdownRenderer::prewarm() {
    if (getAvailabilityError().empty() && !g_getenv("XOPP_DISABLE_MARKDOWN_PREWARM")) {
        service().prewarm();
    }
}

void MarkdownRenderer::shutdown() { service().shutdown(); }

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
    const std::string availability = getAvailabilityError();
    if (!availability.empty()) {
        result.error = availability;
        return result;
    }

    const std::string cacheKey = makeCacheKey(markdown, cssWidth, textColor, scale);
    if (cacheGet(cacheKey, result)) {
        g_message("XOPP-MARKDOWN: cache hit");
        return result;
    }

    service().render(markdown, cssWidth, textColor, scale, result);
    if (result.error.empty() && !result.png.empty()) {
        cachePut(cacheKey, result);
    }
    return result;
}
