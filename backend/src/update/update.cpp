#include "update/update.h"

#include "io/paths.h"

#include <nlohmann/json.hpp>
#include <miniz.h>

#include <windows.h>
#include <winhttp.h>
#include <bcrypt.h>
#include <winver.h>
#include <tlhelp32.h>

#include <algorithm>
#include <array>
#include <cctype>
#include <cstring>
#include <fstream>
#include <set>
#include <string>
#include <vector>

namespace mra::update {
namespace {

namespace fs = std::filesystem;
using json = nlohmann::json;

constexpr const char* kDefaultReleasesApiUrl =
    "https://api.github.com/repos/uuUlazis/osumania-replay-analyzer/releases/latest";
constexpr size_t kMaxApiResponse = 2 * 1024 * 1024;
constexpr int64_t kMaxPackageBytes = 64LL * 1024 * 1024;
constexpr mz_uint kMaxZipEntries = 4096;
constexpr uint64_t kMaxExtractFile = 64ULL * 1024 * 1024;
constexpr uint64_t kMaxExtractTotal = 128ULL * 1024 * 1024;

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

std::string asciiLower(std::string s) {
    for (char& c : s)
        c = static_cast<char>(std::tolower(static_cast<unsigned char>(c)));
    return s;
}

std::string hexLower(const unsigned char* data, size_t size) {
    static const char kHex[] = "0123456789abcdef";
    std::string out;
    out.resize(size * 2);
    for (size_t i = 0; i < size; ++i) {
        out[i * 2] = kHex[data[i] >> 4];
        out[i * 2 + 1] = kHex[data[i] & 0x0f];
    }
    return out;
}

bool isHexSha256(const std::string& s) {
    if (s.size() != 64) return false;
    for (unsigned char c : s)
        if (!std::isxdigit(c)) return false;
    return true;
}

class Sha256 {
  public:
    Sha256() {
        if (BCryptOpenAlgorithmProvider(&alg_, BCRYPT_SHA256_ALGORITHM, nullptr, 0) != 0) {
            alg_ = nullptr;
            return;
        }
        DWORD objLen = 0;
        DWORD got = 0;
        if (BCryptGetProperty(alg_, BCRYPT_OBJECT_LENGTH,
                              reinterpret_cast<PUCHAR>(&objLen), sizeof(objLen),
                              &got, 0) != 0) return;
        object_.resize(objLen);
        if (BCryptCreateHash(alg_, &hash_, object_.data(), objLen, nullptr, 0, 0) != 0)
            hash_ = nullptr;
    }
    ~Sha256() {
        if (hash_) BCryptDestroyHash(hash_);
        if (alg_) BCryptCloseAlgorithmProvider(alg_, 0);
    }
    bool update(const unsigned char* data, size_t size) {
        if (!hash_ || !data) return false;
        while (size > 0) {
            const size_t chunk = std::min<size_t>(size, 1u << 30);
            if (BCryptHashData(hash_, const_cast<PUCHAR>(data),
                               static_cast<ULONG>(chunk), 0) != 0)
                return false;
            data += chunk;
            size -= chunk;
        }
        return true;
    }
    bool finish(std::string& hex) {
        if (!hash_) return false;
        std::array<unsigned char, 32> digest{};
        if (BCryptFinishHash(hash_, digest.data(), static_cast<ULONG>(digest.size()),
                             0) != 0)
            return false;
        hex = hexLower(digest.data(), digest.size());
        return true;
    }

  private:
    BCRYPT_ALG_HANDLE alg_ = nullptr;
    BCRYPT_HASH_HANDLE hash_ = nullptr;
    std::vector<unsigned char> object_;
};

std::string win32ErrorText(DWORD code) {
    wchar_t* buffer = nullptr;
    const DWORD len = FormatMessageW(
        FORMAT_MESSAGE_ALLOCATE_BUFFER | FORMAT_MESSAGE_FROM_SYSTEM |
            FORMAT_MESSAGE_IGNORE_INSERTS,
        nullptr, code, 0, reinterpret_cast<LPWSTR>(&buffer), 0, nullptr);
    std::string out;
    if (len > 0 && buffer) {
        const int utf8Len = WideCharToMultiByte(CP_UTF8, 0, buffer, static_cast<int>(len),
                                                nullptr, 0, nullptr, nullptr);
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

std::string updateApiUrl() {
    char buffer[2048]{};
    const DWORD n = GetEnvironmentVariableA("MRA_UPDATE_API_URL", buffer,
                                            static_cast<DWORD>(sizeof(buffer)));
    if (n > 0 && n < sizeof(buffer)) return std::string(buffer, n);
    return kDefaultReleasesApiUrl;
}

bool isLoopbackHttpUrl(const std::string& url) {
    const std::string lower = asciiLower(url);
    if (lower.rfind("http://", 0) != 0) return false;
    std::string rest = lower.substr(7);
    const size_t slash = rest.find('/');
    if (slash != std::string::npos) rest.resize(slash);
    std::string host = rest;
    if (!host.empty() && host[0] == '[') {
        const size_t close = host.find(']');
        if (close != std::string::npos) host.resize(close + 1);
    } else {
        const size_t colon = host.find(':');
        if (colon != std::string::npos) host.resize(colon);
    }
    return host == "127.0.0.1" || host == "localhost" || host == "[::1]";
}

struct HttpHandles {
    HINTERNET session = nullptr;
    HINTERNET connect = nullptr;
    HINTERNET request = nullptr;
    ~HttpHandles() {
        if (request) WinHttpCloseHandle(request);
        if (connect) WinHttpCloseHandle(connect);
        if (session) WinHttpCloseHandle(session);
    }
};

bool openGetRequest(const std::string& url, const std::string& userAgent,
                    HttpHandles& h, int& statusOut, std::string& error) {
    statusOut = 0;
    const std::wstring wurl = toWide(url);
    if (wurl.empty()) {
        error = "update URL is not valid";
        return false;
    }
    URL_COMPONENTS uc{};
    uc.dwStructSize = sizeof(uc);
    wchar_t host[512]{};
    wchar_t path[4096]{};
    wchar_t extra[2048]{};
    uc.lpszHostName = host;
    uc.dwHostNameLength = static_cast<DWORD>(std::size(host) - 1);
    uc.lpszUrlPath = path;
    uc.dwUrlPathLength = static_cast<DWORD>(std::size(path) - 1);
    uc.lpszExtraInfo = extra;
    uc.dwExtraInfoLength = static_cast<DWORD>(std::size(extra) - 1);
    if (!WinHttpCrackUrl(wurl.c_str(), static_cast<DWORD>(wurl.size()), 0, &uc)) {
        error = "cannot parse update URL: " + win32ErrorText(GetLastError());
        return false;
    }
    const std::wstring agent = toWide(userAgent);
    DWORD accessType = WINHTTP_ACCESS_TYPE_DEFAULT_PROXY;
#ifdef WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY
    accessType = WINHTTP_ACCESS_TYPE_AUTOMATIC_PROXY;
#endif
    h.session = WinHttpOpen(agent.c_str(), accessType, WINHTTP_NO_PROXY_NAME,
                            WINHTTP_NO_PROXY_BYPASS, 0);
    if (!h.session) {
        error = "WinHttpOpen failed: " + win32ErrorText(GetLastError());
        return false;
    }
    WinHttpSetTimeouts(h.session, 5000, 5000, 10000, 30000);
    h.connect = WinHttpConnect(h.session, host, uc.nPort, 0);
    if (!h.connect) {
        error = "WinHttpConnect failed: " + win32ErrorText(GetLastError());
        return false;
    }
    std::wstring target = path;
    target += extra;
    if (target.empty()) target = L"/";
    const DWORD flags =
        uc.nScheme == INTERNET_SCHEME_HTTPS ? WINHTTP_FLAG_SECURE : 0;
    h.request = WinHttpOpenRequest(h.connect, L"GET", target.c_str(), nullptr,
                                   WINHTTP_NO_REFERER, WINHTTP_DEFAULT_ACCEPT_TYPES,
                                   flags);
    if (!h.request) {
        error = "WinHttpOpenRequest failed: " + win32ErrorText(GetLastError());
        return false;
    }
    const wchar_t* headers =
        L"Accept: application/vnd.github+json\r\n"
        L"X-GitHub-Api-Version: 2022-11-28\r\n";
    if (!WinHttpSendRequest(h.request, headers, static_cast<DWORD>(-1),
                            WINHTTP_NO_REQUEST_DATA, 0, 0, 0)) {
        error = "WinHttpSendRequest failed: " + win32ErrorText(GetLastError());
        return false;
    }
    if (!WinHttpReceiveResponse(h.request, nullptr)) {
        error = "WinHttpReceiveResponse failed: " + win32ErrorText(GetLastError());
        return false;
    }
    DWORD status = 0;
    DWORD statusLen = sizeof(status);
    if (!WinHttpQueryHeaders(
            h.request,
            WINHTTP_QUERY_STATUS_CODE | WINHTTP_QUERY_FLAG_NUMBER,
            WINHTTP_HEADER_NAME_BY_INDEX, &status, &statusLen,
            WINHTTP_NO_HEADER_INDEX)) {
        error = "WinHttpQueryHeaders failed: " + win32ErrorText(GetLastError());
        return false;
    }
    statusOut = static_cast<int>(status);
    return true;
}

bool httpGetToMemory(const std::string& url, size_t maxBytes,
                     std::vector<unsigned char>& body, int& statusOut,
                     std::string& error, const std::string& currentVersion) {
    HttpHandles h;
    if (!openGetRequest(url, "ManiaReplayAnalyzer/" + currentVersion + " (Windows)",
                        h, statusOut, error))
        return false;
    if (statusOut != 200) {
        error = "HTTP " + std::to_string(statusOut);
        return true;
    }
    body.clear();
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(h.request, &avail)) {
            error = "WinHttpQueryDataAvailable failed: " +
                    win32ErrorText(GetLastError());
            return false;
        }
        if (avail == 0) break;
        if (body.size() + avail > maxBytes) {
            error = "update service response is too large";
            return false;
        }
        const size_t old = body.size();
        body.resize(old + avail);
        DWORD got = 0;
        if (!WinHttpReadData(h.request, body.data() + old, avail, &got)) {
            error = "WinHttpReadData failed: " + win32ErrorText(GetLastError());
            return false;
        }
        body.resize(old + got);
        if (got == 0) break;
    }
    return true;
}

bool httpGetToFile(const std::string& url, const fs::path& dest, size_t maxBytes,
                   int& statusOut, std::string& error,
                   const std::string& currentVersion) {
    HttpHandles h;
    if (!openGetRequest(url, "ManiaReplayAnalyzer/" + currentVersion + " (Windows)",
                        h, statusOut, error))
        return false;
    if (statusOut != 200) {
        error = "HTTP " + std::to_string(statusOut);
        return true;
    }
    std::ofstream out(dest, std::ios::binary | std::ios::trunc);
    if (!out) {
        error = "cannot open download file for writing";
        return false;
    }
    uint64_t total = 0;
    std::vector<unsigned char> chunk;
    for (;;) {
        DWORD avail = 0;
        if (!WinHttpQueryDataAvailable(h.request, &avail)) {
            error = "WinHttpQueryDataAvailable failed: " +
                    win32ErrorText(GetLastError());
            return false;
        }
        if (avail == 0) break;
        if (total + avail > maxBytes) {
            error = "update package exceeds the maximum download size";
            return false;
        }
        chunk.resize(avail);
        DWORD got = 0;
        if (!WinHttpReadData(h.request, chunk.data(), avail, &got)) {
            error = "WinHttpReadData failed: " + win32ErrorText(GetLastError());
            return false;
        }
        if (got > 0) {
            out.write(reinterpret_cast<const char*>(chunk.data()), got);
            if (!out) {
                error = "cannot write update package";
                return false;
            }
            total += got;
        }
        if (got == 0) break;
    }
    out.close();
    if (!out) {
        error = "cannot finish writing update package";
        return false;
    }
    return true;
}

UpdateError fetchLatestRelease(const std::string& currentVersion,
                               ReleaseInfo& out, bool& loopbackMode) {
    const std::string apiUrl = updateApiUrl();
    loopbackMode = isLoopbackHttpUrl(apiUrl);
    if (!isAllowedUpdateUrl(apiUrl, loopbackMode))
        return {"UPDATE_CHECK_FAILED", "update endpoint must use https"};
    std::vector<unsigned char> body;
    int status = 0;
    std::string error;
    if (!httpGetToMemory(apiUrl, kMaxApiResponse, body, status, error,
                         currentVersion)) {
        if (status == 403 || status == 429)
            return {"UPDATE_RATE_LIMITED", "GitHub API rate limit exceeded"};
        return {"UPDATE_CHECK_FAILED",
                error.empty() ? "failed to contact update service" : error};
    }
    if (status == 403 || status == 429)
        return {"UPDATE_RATE_LIMITED", "GitHub API rate limit exceeded"};
    if (status != 200)
        return {"UPDATE_CHECK_FAILED",
                "update service returned HTTP " + std::to_string(status)};
    std::string parseError;
    if (!parseLatestReleaseJson(std::string(body.begin(), body.end()), out,
                                parseError))
        return {"UPDATE_CHECK_FAILED", parseError};
    return {};
}

fs::path currentExePath() {
    std::vector<wchar_t> buffer(1024);
    for (int i = 0; i < 4; ++i) {
        const DWORD n = GetModuleFileNameW(nullptr, buffer.data(),
                                           static_cast<DWORD>(buffer.size()));
        if (n == 0) break;
        if (n < buffer.size() - 1)
            return fs::path(std::wstring(buffer.data(), n));
        buffer.resize(buffer.size() * 2);
    }
    return {};
}

std::string trim(const std::string& s) {
    size_t b = 0;
    size_t e = s.size();
    while (b < e && std::isspace(static_cast<unsigned char>(s[b]))) ++b;
    while (e > b && std::isspace(static_cast<unsigned char>(s[e - 1]))) --e;
    return s.substr(b, e - b);
}

}  // namespace

std::optional<Version> parseVersion(const std::string& textIn) {
    std::string text = trim(textIn);
    if (!text.empty() && (text[0] == 'v' || text[0] == 'V')) text.erase(0, 1);
    if (text.empty()) return std::nullopt;
    Version v;
    int* fields[3] = {&v.major, &v.minor, &v.patch};
    size_t pos = 0;
    for (int i = 0; i < 3; ++i) {
        const size_t start = pos;
        long long value = 0;
        while (pos < text.size() && std::isdigit(static_cast<unsigned char>(text[pos]))) {
            value = value * 10 + (text[pos] - '0');
            if (value > 1000000) return std::nullopt;
            ++pos;
        }
        if (pos == start) return std::nullopt;
        *fields[i] = static_cast<int>(value);
        if (i < 2) {
            if (pos >= text.size() || text[pos] != '.') return std::nullopt;
            ++pos;
        }
    }
    if (pos != text.size()) return std::nullopt;
    return v;
}

std::string versionString(const Version& v) {
    return std::to_string(v.major) + "." + std::to_string(v.minor) + "." +
           std::to_string(v.patch);
}

int compareVersions(const Version& a, const Version& b) {
    if (a.major != b.major) return a.major < b.major ? -1 : 1;
    if (a.minor != b.minor) return a.minor < b.minor ? -1 : 1;
    if (a.patch != b.patch) return a.patch < b.patch ? -1 : 1;
    return 0;
}

std::string expectedAssetName(const std::string& version) {
    return "ManiaReplayAnalyzer-v" + version + ".zip";
}

bool parseLatestReleaseJson(const std::string& jsonText, ReleaseInfo& out,
                            std::string& error) {
    json j;
    try {
        j = json::parse(jsonText);
    } catch (const std::exception& e) {
        error = std::string("invalid release JSON: ") + e.what();
        return false;
    }
    if (!j.is_object()) {
        error = "release JSON is not an object";
        return false;
    }
    if (j.value("draft", false) || j.value("prerelease", false)) {
        error = "latest release is a draft or prerelease";
        return false;
    }
    if (!j.contains("tag_name") || !j["tag_name"].is_string()) {
        error = "release has no tag_name";
        return false;
    }
    const std::string tag = j["tag_name"].get<std::string>();
    const auto parsed = parseVersion(tag);
    if (!parsed) {
        error = "unsupported release tag: " + tag;
        return false;
    }
    out = ReleaseInfo{};
    out.tagName = tag;
    out.version = versionString(*parsed);
    if (j.contains("html_url") && j["html_url"].is_string())
        out.releaseUrl = j["html_url"].get<std::string>();
    if (out.releaseUrl.empty())
        out.releaseUrl =
            "https://github.com/uuUlazis/osumania-replay-analyzer/releases/tag/" + tag;
    if (j.contains("body") && j["body"].is_string())
        out.releaseNotes = j["body"].get<std::string>();
    if (j.contains("assets") && j["assets"].is_array()) {
        for (const auto& a : j["assets"]) {
            if (!a.is_object()) continue;
            if (!a.contains("name") || !a["name"].is_string()) continue;
            if (!a.contains("browser_download_url") ||
                !a["browser_download_url"].is_string())
                continue;
            UpdateAsset asset;
            asset.name = a["name"].get<std::string>();
            asset.url = a["browser_download_url"].get<std::string>();
            if (a.contains("size") && a["size"].is_number_integer()) {
                const int64_t size = a["size"].get<int64_t>();
                asset.size = size > 0 ? size : 0;
            }
            if (a.contains("digest") && a["digest"].is_string()) {
                const std::string digest = a["digest"].get<std::string>();
                const size_t colon = digest.find(':');
                if (colon != std::string::npos) {
                    const std::string algo = asciiLower(digest.substr(0, colon));
                    const std::string hex = asciiLower(digest.substr(colon + 1));
                    if (algo == "sha256" && isHexSha256(hex)) asset.sha256 = hex;
                }
            }
            out.assets.push_back(asset);
        }
    }
    return true;
}

std::string sha256Hex(const std::string& bytes, bool* ok) {
    Sha256 hash;
    bool success = hash.update(reinterpret_cast<const unsigned char*>(bytes.data()),
                               bytes.size());
    std::string out;
    if (success) success = hash.finish(out);
    if (ok) *ok = success;
    return success ? out : std::string();
}

std::string sha256FileHex(const fs::path& path, bool& ok) {
    ok = false;
    std::ifstream in(path, std::ios::binary);
    if (!in) return {};
    Sha256 hash;
    std::vector<char> buffer(64 * 1024);
    bool success = true;
    for (;;) {
        in.read(buffer.data(), static_cast<std::streamsize>(buffer.size()));
        const std::streamsize got = in.gcount();
        if (got > 0 &&
            !hash.update(reinterpret_cast<const unsigned char*>(buffer.data()),
                         static_cast<size_t>(got))) {
            success = false;
            break;
        }
        if (!in) break;
    }
    if (!in.eof() && in.fail()) success = false;
    std::string out;
    if (success) success = hash.finish(out);
    ok = success;
    return success ? out : std::string();
}

bool isAllowedUpdateUrl(const std::string& url, bool allowLoopbackHttp) {
    if (url.empty() || url.size() > 2048) return false;
    for (unsigned char c : url)
        if (c <= 0x20 || c == 0x7f) return false;
    const std::string lower = asciiLower(url);
    if (lower.rfind("https://", 0) == 0) return true;
    if (allowLoopbackHttp && isLoopbackHttpUrl(url)) return true;
    return false;
}

UpdateError checkForUpdate(const std::string& currentVersion, CheckResult& out) {
    const auto current = parseVersion(currentVersion);
    if (!current) return {"UPDATE_CHECK_FAILED", "invalid current version"};
    ReleaseInfo release;
    bool loopback = false;
    const UpdateError err = fetchLatestRelease(currentVersion, release, loopback);
    if (!err.ok()) return err;
    const auto latest = parseVersion(release.version);
    if (!latest) return {"UPDATE_CHECK_FAILED", "invalid latest version"};
    out = CheckResult{};
    out.currentVersion = versionString(*current);
    out.latestVersion = versionString(*latest);
    out.releaseUrl = release.releaseUrl;
    out.releaseNotes = release.releaseNotes;
    out.hasUpdate = compareVersions(*latest, *current) > 0;
    if (out.hasUpdate) {
        const std::string want = expectedAssetName(out.latestVersion);
        for (const auto& a : release.assets) {
            if (a.name == want) {
                out.asset = a;
                break;
            }
        }
        out.canInstall = !out.asset.name.empty() && isHexSha256(out.asset.sha256) &&
                         isAllowedUpdateUrl(out.asset.url, loopback);
    }
    return {};
}

bool hasOtherRunningInstance() {
    const fs::path selfPath = currentExePath();
    if (selfPath.empty()) return false;
    const std::wstring self = selfPath.wstring();
    const DWORD selfPid = GetCurrentProcessId();
    HANDLE snapshot = CreateToolhelp32Snapshot(TH32CS_SNAPPROCESS, 0);
    if (snapshot == INVALID_HANDLE_VALUE) return false;
    bool found = false;
    PROCESSENTRY32W entry{};
    entry.dwSize = sizeof(entry);
    if (Process32FirstW(snapshot, &entry)) {
        do {
            if (entry.th32ProcessID == selfPid) continue;
            HANDLE process = OpenProcess(PROCESS_QUERY_LIMITED_INFORMATION, FALSE,
                                         entry.th32ProcessID);
            if (!process) continue;
            wchar_t image[4096]{};
            DWORD size = static_cast<DWORD>(std::size(image));
            if (QueryFullProcessImageNameW(process, 0, image, &size) &&
                _wcsicmp(image, self.c_str()) == 0) {
                found = true;
            }
            CloseHandle(process);
            if (found) break;
        } while (Process32NextW(snapshot, &entry));
    }
    CloseHandle(snapshot);
    return found;
}

fs::path currentInstallDir() {
    const fs::path exe = currentExePath();
    return exe.empty() ? fs::path() : exe.parent_path();
}

fs::path versionDirFor(const fs::path& installDir, const std::string& version) {
    return installDir / L"_data" / L"updates" / pathFromUtf8("v" + version);
}

fs::path stagedDirFor(const fs::path& installDir, const std::string& version) {
    return versionDirFor(installDir, version) / L"staged";
}

UpdateError prepareUpdate(const std::string& currentVersion,
                          const std::string& expectedVersion,
                          const fs::path& installDir, fs::path& stagedDirOut,
                          std::string& versionOut, int64_t& sizeOut) {
    const auto current = parseVersion(currentVersion);
    if (!current) return {"UPDATE_CHECK_FAILED", "invalid current version"};
    ReleaseInfo release;
    bool loopback = false;
    const UpdateError err = fetchLatestRelease(currentVersion, release, loopback);
    if (!err.ok()) return err;
    const auto latest = parseVersion(release.version);
    if (!latest) return {"UPDATE_CHECK_FAILED", "invalid latest version"};
    if (expectedVersion.empty() || expectedVersion != release.version)
        return {"UPDATE_CHANGED", "the available release changed; check again"};
    if (compareVersions(*latest, *current) <= 0)
        return {"UPDATE_CHANGED", "already up to date"};
    const std::string want = expectedAssetName(release.version);
    UpdateAsset asset;
    bool found = false;
    for (const auto& a : release.assets) {
        if (a.name == want) {
            asset = a;
            found = true;
            break;
        }
    }
    if (!found) return {"UPDATE_MISSING_ASSET", "release asset not found: " + want};
    if (!isHexSha256(asset.sha256))
        return {"UPDATE_MISSING_ASSET", "release asset has no sha256 digest"};
    if (!isAllowedUpdateUrl(asset.url, loopback))
        return {"UPDATE_MISSING_ASSET", "release asset URL is not allowed"};
    if (hasOtherRunningInstance())
        return {"UPDATE_OTHER_INSTANCE", "another instance is running"};
    std::error_code ec;
    const fs::path updatesRoot = installDir / L"_data" / L"updates";
    const fs::path versionDir = versionDirFor(installDir, release.version);
    const fs::path stagedDir = stagedDirFor(installDir, release.version);
    fs::create_directories(updatesRoot, ec);
    if (ec)
        return {"UPDATE_NO_PERMISSION",
                "cannot create update directory (install folder not writable?): " +
                    ec.message()};
    fs::remove_all(versionDir, ec);
    if (ec)
        return {"UPDATE_NO_PERMISSION",
                "cannot clear previous update staging: " + ec.message()};
    fs::create_directories(stagedDir, ec);
    if (ec)
        return {"UPDATE_NO_PERMISSION",
                "cannot create staging directory: " + ec.message()};
    const auto cleanup = [&]() {
        std::error_code c;
        fs::remove_all(versionDir, c);
    };
    const fs::path partPath = versionDir / pathFromUtf8(want + ".part");
    const fs::path zipPath = versionDir / pathFromUtf8(want);
    int status = 0;
    std::string error;
    if (!httpGetToFile(asset.url, partPath, static_cast<size_t>(kMaxPackageBytes),
                       status, error, currentVersion)) {
        cleanup();
        if (status == 403 || status == 429)
            return {"UPDATE_RATE_LIMITED", "download rejected: HTTP rate limit"};
        return {"UPDATE_DOWNLOAD_FAILED",
                error.empty() ? "download failed" : error};
    }
    if (status == 403 || status == 429) {
        cleanup();
        return {"UPDATE_RATE_LIMITED", "download rejected: HTTP rate limit"};
    }
    if (status != 200) {
        cleanup();
        return {"UPDATE_DOWNLOAD_FAILED",
                "download returned HTTP " + std::to_string(status)};
    }
    const uintmax_t actualSize = fs::file_size(partPath, ec);
    if (ec) {
        cleanup();
        return {"UPDATE_DOWNLOAD_FAILED", "cannot stat downloaded package"};
    }
    if (asset.size > 0 && static_cast<int64_t>(actualSize) != asset.size) {
        cleanup();
        return {"UPDATE_DOWNLOAD_FAILED", "download size mismatch"};
    }
    bool hashOk = false;
    const std::string actualHash = sha256FileHex(partPath, hashOk);
    if (!hashOk || actualHash != asset.sha256) {
        cleanup();
        return {"UPDATE_HASH_MISMATCH",
                "downloaded package does not match the release digest"};
    }
    fs::rename(partPath, zipPath, ec);
    if (ec) {
        cleanup();
        return {"UPDATE_DOWNLOAD_FAILED", "cannot finalize downloaded package"};
    }
    if (!extractZipSafely(zipPath, stagedDir, error)) {
        cleanup();
        return {"UPDATE_EXTRACT_FAILED",
                error.empty() ? "cannot extract update package" : error};
    }
    const fs::path stagedExe = stagedDir / L"ManiaReplayAnalyzer.exe";
    const fs::path stagedIndex = stagedDir / L"frontend" / L"dist" / L"index.html";
    if (!fs::is_regular_file(stagedExe, ec) ||
        !fs::is_regular_file(stagedIndex, ec)) {
        cleanup();
        return {"UPDATE_INVALID_PACKAGE",
                "package is missing the executable or frontend/dist"};
    }
    Version fileVersion;
    if (!getFileProductVersion(stagedExe, fileVersion) ||
        compareVersions(fileVersion, *latest) != 0) {
        cleanup();
        return {"UPDATE_INVALID_PACKAGE",
                "packaged executable version does not match the release"};
    }
    stagedDirOut = stagedDir;
    versionOut = versionString(*latest);
    sizeOut = static_cast<int64_t>(actualSize);
    return {};
}

std::string normalizeZipEntry(const std::string& rawName, bool& ok) {
    ok = false;
    const std::string& name = rawName;
    if (name.empty() || name.size() > 512 ||
        name.find('\0') != std::string::npos)
        return {};
    std::string normalized = name;
    for (char& c : normalized)
        if (c == '\\') c = '/';
    if (normalized[0] == '/' || normalized.find(':') != std::string::npos) return {};
    std::string out;
    size_t start = 0;
    for (;;) {
        const size_t slash = normalized.find('/', start);
        const std::string component =
            slash == std::string::npos
                ? normalized.substr(start)
                : normalized.substr(start, slash - start);
        if (component.empty() || component == "." || component == "..") return {};
        for (unsigned char c : component)
            if (c < 0x20 || c == 0x7f) return {};
        if (!out.empty()) out.push_back('/');
        out += component;
        if (slash == std::string::npos) break;
        start = slash + 1;
    }
    if (out.empty()) return {};
    ok = true;
    return out;
}

bool extractZipSafely(const fs::path& zipPath, const fs::path& destDir,
                      std::string& error) {
    error.clear();
    std::error_code ec;
    const uintmax_t zipSize = fs::file_size(zipPath, ec);
    if (ec || zipSize == 0 || zipSize > static_cast<uintmax_t>(kMaxPackageBytes)) {
        error = "update package size is invalid";
        return false;
    }
    std::ifstream in(zipPath, std::ios::binary);
    if (!in) {
        error = "cannot open update package";
        return false;
    }
    std::vector<unsigned char> data(static_cast<size_t>(zipSize));
    if (!in.read(reinterpret_cast<char*>(data.data()),
                 static_cast<std::streamsize>(zipSize))) {
        error = "cannot read update package";
        return false;
    }
    mz_zip_archive zip{};
    if (!mz_zip_reader_init_mem(&zip, data.data(), data.size(), 0)) {
        error = "update package is not a valid zip archive";
        return false;
    }
    struct ZipGuard {
        mz_zip_archive* archive;
        ~ZipGuard() { mz_zip_reader_end(archive); }
    } guard{&zip};
    const mz_uint count = mz_zip_reader_get_num_files(&zip);
    if (count == 0 || count > kMaxZipEntries) {
        error = "update package has an invalid number of entries";
        return false;
    }
    fs::create_directories(destDir, ec);
    if (ec) {
        error = "cannot create staging directory";
        return false;
    }
    uint64_t total = 0;
    std::set<std::string> seen;
    for (mz_uint i = 0; i < count; ++i) {
        if (mz_zip_reader_is_file_a_directory(&zip, i)) continue;
        char nameBuffer[4096]{};
        if (mz_zip_reader_get_filename(&zip, i, nameBuffer, sizeof(nameBuffer)) == 0) {
            error = "zip entry has an invalid name";
            return false;
        }
        std::string raw(nameBuffer);
        bool nameOk = false;
        const std::string normalized = normalizeZipEntry(raw, nameOk);
        if (!nameOk) {
            error = "zip entry has an unsafe path: " + raw;
            return false;
        }
        if (!seen.insert(normalized).second) {
            error = "zip contains a duplicate entry: " + normalized;
            return false;
        }
        mz_zip_archive_file_stat stat{};
        if (!mz_zip_reader_file_stat(&zip, i, &stat)) {
            error = "cannot inspect zip entry: " + normalized;
            return false;
        }
        if (stat.m_uncomp_size > kMaxExtractFile ||
            total + stat.m_uncomp_size > kMaxExtractTotal) {
            error = "update package expands beyond the allowed size";
            return false;
        }
        size_t outSize = 0;
        void* payload = mz_zip_reader_extract_to_heap(&zip, i, &outSize, 0);
        if (!payload) {
            error = "cannot extract zip entry: " + normalized;
            return false;
        }
        total += outSize;
        if (total > kMaxExtractTotal) {
            mz_free(payload);
            error = "update package expands beyond the allowed size";
            return false;
        }
        const fs::path dest = destDir / pathFromUtf8(normalized);
        fs::create_directories(dest.parent_path(), ec);
        if (ec) {
            mz_free(payload);
            error = "cannot create directory for " + normalized;
            return false;
        }
        std::ofstream out(dest, std::ios::binary | std::ios::trunc);
        if (!out) {
            mz_free(payload);
            error = "cannot create extracted file: " + normalized;
            return false;
        }
        out.write(reinterpret_cast<const char*>(payload),
                  static_cast<std::streamsize>(outSize));
        const bool wroteOk = static_cast<bool>(out);
        mz_free(payload);
        if (!wroteOk) {
            error = "cannot write extracted file: " + normalized;
            return false;
        }
    }
    return true;
}

bool getFileProductVersion(const fs::path& exePath, Version& out) {
    DWORD dummy = 0;
    const DWORD size = GetFileVersionInfoSizeW(exePath.c_str(), &dummy);
    if (size == 0) return false;
    std::vector<BYTE> buffer(size);
    if (!GetFileVersionInfoW(exePath.c_str(), 0, size, buffer.data())) return false;
    VS_FIXEDFILEINFO* info = nullptr;
    UINT len = 0;
    if (!VerQueryValueW(buffer.data(), L"\\", reinterpret_cast<void**>(&info),
                        &len) ||
        !info || len < sizeof(VS_FIXEDFILEINFO))
        return false;
    if (info->dwSignature != 0xFEEF04BDUL) return false;
    out.major = static_cast<int>(HIWORD(info->dwProductVersionMS));
    out.minor = static_cast<int>(LOWORD(info->dwProductVersionMS));
    out.patch = static_cast<int>(HIWORD(info->dwProductVersionLS));
    return true;
}

}  // namespace mra::update
