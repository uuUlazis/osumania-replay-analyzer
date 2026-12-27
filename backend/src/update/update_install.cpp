#include "update/update.h"

#include <windows.h>

#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

namespace mra::update {
namespace {

namespace fs = std::filesystem;

std::wstring toWide(const std::string& s) {
    if (s.empty()) return {};
    const int n = MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()),
                                      nullptr, 0);
    if (n <= 0) return {};
    std::wstring out(static_cast<size_t>(n), L'\0');
    MultiByteToWideChar(CP_UTF8, 0, s.data(), static_cast<int>(s.size()),
                        out.data(), n);
    return out;
}

std::string win32ErrorText(DWORD code) {
    wchar_t* buffer = nullptr;
    const DWORD len = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, 0, reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
    std::string out;
    if (len > 0 && buffer) {
        const int utf8Len = WideCharToMultiByte(CP_UTF8, 0, buffer,
                                                static_cast<int>(len), nullptr, 0,
                                                nullptr, nullptr);
        if (utf8Len > 0) {
            out.resize(static_cast<size_t>(utf8Len));
            WideCharToMultiByte(CP_UTF8, 0, buffer, static_cast<int>(len),
                                out.data(), utf8Len, nullptr, nullptr);
        }
        while (!out.empty() && (out.back() == '\r' || out.back() == '\n'))
            out.pop_back();
    }
    if (buffer) LocalFree(buffer);
    if (out.empty()) out = "Win32 error " + std::to_string(code);
    return out;
}

// Quote one argv element following the CommandLineToArgvW rules.
std::wstring quoteArg(const std::wstring& arg) {
    std::wstring out = L"\"";
    size_t backslashes = 0;
    for (wchar_t c : arg) {
        if (c == L'\\') {
            ++backslashes;
        } else if (c == L'"') {
            out.append(backslashes * 2 + 1, L'\\');
            out.push_back(L'"');
            backslashes = 0;
        } else {
            out.append(backslashes, L'\\');
            backslashes = 0;
            out.push_back(c);
        }
    }
    out.append(backslashes * 2, L'\\');
    out.push_back(L'"');
    return out;
}

bool envFlag(const wchar_t* name) {
    wchar_t buffer[8]{};
    const DWORD n = GetEnvironmentVariableW(name, buffer,
                                            static_cast<DWORD>(std::size(buffer)));
    return n > 0 && buffer[0] != L'0';
}

void logUpdate(const fs::path& installDir, const std::string& line) {
    std::error_code ec;
    const fs::path dir = installDir / L"_data" / L"updates";
    fs::create_directories(dir, ec);
    std::ofstream out(dir / L"update.log", std::ios::binary | std::ios::app);
    if (out) out << line << "\n";
}

bool launchInstalledApp(const fs::path& installDir) {
    const fs::path exe = installDir / L"ManiaReplayAnalyzer.exe";
    std::error_code ec;
    if (!fs::is_regular_file(exe, ec)) return false;
    std::wstring cmd = quoteArg(exe.wstring());
    std::vector<wchar_t> mutableCmd(cmd.begin(), cmd.end());
    mutableCmd.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(exe.c_str(), mutableCmd.data(), nullptr, nullptr, FALSE, 0,
                        nullptr, installDir.c_str(), &si, &pi))
        return false;
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return true;
}

void showHelperError(const std::string& text) {
    if (envFlag(L"MRA_UPDATE_TEST_NO_UI")) return;
    MessageBoxW(nullptr, toWide(text).c_str(), L"osu!mania Replay Analyzer",
                MB_OK | MB_ICONWARNING);
}

}  // namespace

bool installStagedFiles(const fs::path& installDir, const fs::path& stagedDir,
                        std::string& error) {
    error.clear();
    const fs::path stagedExe = stagedDir / L"ManiaReplayAnalyzer.exe";
    const fs::path stagedDist = stagedDir / L"frontend" / L"dist";
    const fs::path installExe = installDir / L"ManiaReplayAnalyzer.exe";
    const fs::path installDist = installDir / L"frontend" / L"dist";
    const fs::path oldExe = installDir / L"ManiaReplayAnalyzer.exe.old";
    const fs::path oldDist = installDir / L"frontend" / L"dist.old";
    std::error_code ec;
    if (!fs::is_regular_file(stagedExe, ec) || !fs::is_directory(stagedDist, ec)) {
        error = "staged package is incomplete";
        return false;
    }
    if (!fs::is_regular_file(installExe, ec)) {
        error = "installed executable not found";
        return false;
    }
    fs::remove(oldExe, ec);
    ec.clear();
    fs::remove_all(oldDist, ec);
    ec.clear();
    if (fs::exists(oldExe, ec) || fs::exists(oldDist, ec)) {
        error = "previous update backup is still in use";
        return false;
    }
    fs::rename(installExe, oldExe, ec);
    if (ec) {
        error = "cannot move current executable aside: " + ec.message();
        return false;
    }
    bool hadDist = fs::exists(installDist, ec);
    if (hadDist) {
        fs::rename(installDist, oldDist, ec);
        if (ec) {
            std::error_code e2;
            fs::rename(oldExe, installExe, e2);
            error = "cannot move current frontend aside: " + ec.message();
            return false;
        }
    }
    const auto rollback = [&]() {
        std::error_code e2;
        fs::remove(installExe, e2);
        e2.clear();
        fs::rename(oldExe, installExe, e2);
        if (hadDist) {
            e2.clear();
            fs::remove_all(installDist, e2);
            e2.clear();
            fs::rename(oldDist, installDist, e2);
        }
    };
    if (!CopyFileW(stagedExe.c_str(), installExe.c_str(), FALSE)) {
        error = "cannot copy new executable: " +
                win32ErrorText(GetLastError());
        rollback();
        return false;
    }
    fs::create_directories(installDist.parent_path(), ec);
    if (ec) {
        error = "cannot prepare frontend directory: " + ec.message();
        rollback();
        return false;
    }
    fs::rename(stagedDist, installDist, ec);
    if (ec) {
        error = "cannot install new frontend: " + ec.message();
        rollback();
        return false;
    }
    return true;
}

bool rollbackStagedInstall(const fs::path& installDir, std::string& error) {
    error.clear();
    const fs::path installExe = installDir / L"ManiaReplayAnalyzer.exe";
    const fs::path installDist = installDir / L"frontend" / L"dist";
    const fs::path oldExe = installDir / L"ManiaReplayAnalyzer.exe.old";
    const fs::path oldDist = installDir / L"frontend" / L"dist.old";
    std::error_code ec;
    bool restored = false;
    if (fs::exists(oldExe, ec)) {
        ec.clear();
        fs::remove(installExe, ec);
        ec.clear();
        fs::rename(oldExe, installExe, ec);
        if (ec) {
            error = "cannot restore previous executable: " + ec.message();
            return false;
        }
        restored = true;
    }
    if (fs::exists(oldDist, ec)) {
        ec.clear();
        fs::remove_all(installDist, ec);
        ec.clear();
        fs::rename(oldDist, installDist, ec);
        if (ec) {
            error = "cannot restore previous frontend: " + ec.message();
            return false;
        }
        restored = true;
    }
    if (!restored) {
        error = "no update backup found";
        return false;
    }
    return true;
}

void cleanupUpdateLeftovers(const fs::path& installDir) {
    if (installDir.empty()) return;
    std::error_code ec;
    fs::remove(installDir / L"ManiaReplayAnalyzer.exe.old", ec);
    ec.clear();
    fs::remove_all(installDir / L"frontend" / L"dist.old", ec);
    ec.clear();
    const fs::path updatesRoot = installDir / L"_data" / L"updates";
    std::vector<fs::path> staleDirs;
    fs::directory_iterator it(updatesRoot, ec);
    const fs::directory_iterator end;
    for (; !ec && it != end; it.increment(ec)) {
        std::error_code e2;
        if (it->is_directory(e2)) staleDirs.push_back(it->path());
    }
    for (const auto& dir : staleDirs) {
        std::error_code e2;
        fs::remove_all(dir, e2);
    }
}

UpdateError spawnUpdateHelper(const fs::path& installDir, const fs::path& stagedDir,
                              const std::string& version,
                              unsigned long parentPid) {
    const fs::path stagedExe = stagedDir / L"ManiaReplayAnalyzer.exe";
    std::error_code ec;
    if (!fs::is_regular_file(stagedExe, ec))
        return {"UPDATE_STAGING_MISSING", "staged executable not found"};
    std::wstring cmd = quoteArg(stagedExe.wstring()) + L" --apply-update " +
                      std::to_wstring(parentPid) + L" " +
                      quoteArg(installDir.wstring()) + L" " +
                      quoteArg(stagedDir.wstring()) + L" " + toWide(version);
    std::vector<wchar_t> mutableCmd(cmd.begin(), cmd.end());
    mutableCmd.push_back(L'\0');
    STARTUPINFOW si{};
    si.cb = sizeof(si);
    PROCESS_INFORMATION pi{};
    if (!CreateProcessW(stagedExe.c_str(), mutableCmd.data(), nullptr, nullptr,
                        FALSE, 0, nullptr, stagedDir.c_str(), &si, &pi)) {
        return {"UPDATE_APPLY_FAILED",
                "cannot start update helper: " + win32ErrorText(GetLastError())};
    }
    CloseHandle(pi.hThread);
    CloseHandle(pi.hProcess);
    return {};
}

int runUpdateHelper(unsigned long parentPid, const fs::path& installDir,
                    const fs::path& stagedDir, const std::string& version) {
    const bool noUi = envFlag(L"MRA_UPDATE_TEST_NO_UI");
    const bool noRelaunch = envFlag(L"MRA_UPDATE_TEST_NO_RELAUNCH");
    logUpdate(installDir, "[update] helper start version=" + version +
                              " parentPid=" + std::to_string(parentPid));
    if (parentPid != 0) {
        HANDLE parent = OpenProcess(SYNCHRONIZE, FALSE,
                                    static_cast<DWORD>(parentPid));
        if (parent) {
            const DWORD wait = WaitForSingleObject(parent, 30000);
            CloseHandle(parent);
            if (wait != WAIT_OBJECT_0) {
                logUpdate(installDir, "[update] waiting for parent timed out");
                showHelperError(
                    "更新失败：等待原应用退出超时。\nUpdate failed: timed out "
                    "waiting for the previous app to exit.");
                return 1;
            }
        }
    }
    std::string installError;
    bool installed = false;
    for (int attempt = 0; attempt < 15; ++attempt) {
        if (installStagedFiles(installDir, stagedDir, installError)) {
            installed = true;
            break;
        }
        logUpdate(installDir, "[update] install attempt " +
                                  std::to_string(attempt + 1) + " failed: " +
                                  installError);
        Sleep(200);
    }
    if (!installed) {
        logUpdate(installDir, "[update] install failed; keeping old version");
        if (!noUi)
            showHelperError(
                "更新失败，已保留旧版本。\nUpdate failed; the previous version "
                "was kept.");
        if (!noRelaunch) launchInstalledApp(installDir);
        return 1;
    }
    logUpdate(installDir, "[update] files replaced successfully");
    if (!noRelaunch) {
        if (!launchInstalledApp(installDir)) {
            logUpdate(installDir, "[update] relaunch failed; rolling back");
            std::string rollbackError;
            rollbackStagedInstall(installDir, rollbackError);
            logUpdate(installDir, "[update] rollback: " +
                                      (rollbackError.empty() ? "ok" : rollbackError));
            if (!noUi)
                showHelperError(
                    "更新后启动失败，已恢复旧版本。\nUpdate failed to launch; "
                    "the previous version was restored.");
            launchInstalledApp(installDir);
            return 1;
        }
    }
    logUpdate(installDir, "[update] helper done");
    return 0;
}

}  // namespace mra::update
