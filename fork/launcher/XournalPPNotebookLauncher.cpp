// Minimal GUI launcher for the personal Xournal++ notebook fork.
// It sets the MSYS2 UCRT64 runtime on PATH, then starts install/bin/xournalpp.exe.
// The .cmd wrapper cannot be indexed as a native app by some launchers (uTools).

#include <windows.h>
#include <shellapi.h>

#include <string>
#include <vector>

namespace {

std::wstring getLauncherDir() {
    std::vector<wchar_t> buffer(MAX_PATH);
    DWORD length = 0;
    for (;;) {
        length = GetModuleFileNameW(nullptr, buffer.data(), static_cast<DWORD>(buffer.size()));
        if (length < buffer.size()) {
            break;
        }
        buffer.resize(buffer.size() * 2);
    }
    std::wstring path(buffer.data(), length);
    const size_t slash = path.find_last_of(L"\\/");
    return slash == std::wstring::npos ? L"." : path.substr(0, slash);
}

std::wstring quoteArg(const wchar_t* arg) {
    std::wstring out = L"\"";
    for (const wchar_t* p = arg; *p; ++p) {
        if (*p == L'"' || *p == L'\\') {
            out.push_back(L'\\');
        }
        out.push_back(*p);
    }
    out.push_back(L'"');
    return out;
}

std::wstring buildCommandLine(const std::wstring& app) {
    int argc = 0;
    LPWSTR* argv = CommandLineToArgvW(GetCommandLineW(), &argc);
    std::wstring command = quoteArg(app.c_str());
    if (argv) {
        for (int i = 1; i < argc; ++i) {
            command += L' ';
            command += quoteArg(argv[i]);
        }
        LocalFree(argv);
    }
    return command;
}

void prependRuntimePath() {
    DWORD needed = GetEnvironmentVariableW(L"PATH", nullptr, 0);
    std::wstring oldPath(needed > 0 ? needed - 1 : 0, L'\0');
    if (needed > 0) {
        GetEnvironmentVariableW(L"PATH", oldPath.data(), needed);
    }
    const std::wstring path = L"C:\\msys64\\ucrt64\\bin;C:\\msys64\\usr\\bin;" + oldPath;
    SetEnvironmentVariableW(L"PATH", path.c_str());
    SetEnvironmentVariableW(L"MSYSTEM", L"UCRT64");
}

}  // namespace

int WINAPI wWinMain(HINSTANCE, HINSTANCE, PWSTR, int) {
    const std::wstring dir = getLauncherDir();
    const std::wstring app = dir + L"\\install\\bin\\xournalpp.exe";
    if (GetFileAttributesW(app.c_str()) == INVALID_FILE_ATTRIBUTES) {
        MessageBoxW(nullptr, app.c_str(), L"Xournal++ Notebook launcher: xournalpp.exe not found",
                    MB_OK | MB_ICONERROR);
        return 2;
    }

    prependRuntimePath();
    std::wstring command = buildCommandLine(app);
    STARTUPINFOW startup{};
    startup.cb = sizeof(startup);
    PROCESS_INFORMATION process{};
    if (!CreateProcessW(app.c_str(), command.data(), nullptr, nullptr, FALSE, 0, nullptr, dir.c_str(),
                        &startup, &process)) {
        MessageBoxW(nullptr, L"Could not start install\\bin\\xournalpp.exe.", L"Xournal++ Notebook launcher",
                    MB_OK | MB_ICONERROR);
        return 3;
    }
    CloseHandle(process.hThread);
    CloseHandle(process.hProcess);
    return 0;
}
