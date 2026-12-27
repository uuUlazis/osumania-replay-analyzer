#pragma once
// In-app update support (manual check + download + staged replacement).
// Network access is WinHTTP only and happens exclusively on explicit user
// requests; update sources default to the project's GitHub Releases.
#include <cstdint>
#include <filesystem>
#include <optional>
#include <string>
#include <vector>

namespace mra::update {

struct Version {
    int major = 0;
    int minor = 0;
    int patch = 0;
};

// Accepts "x.y.z" with an optional leading 'v'/'V'.
std::optional<Version> parseVersion(const std::string& text);
std::string versionString(const Version& v);
// <0 when a < b, 0 when equal, >0 when a > b.
int compareVersions(const Version& a, const Version& b);

struct UpdateAsset {
    std::string name;
    std::string url;
    int64_t size = 0;
    std::string sha256;  // lowercase hex, empty when the release has no sha256 digest
};

struct ReleaseInfo {
    std::string tagName;
    std::string version;     // normalized without leading v
    std::string releaseUrl;  // GitHub release page
    std::string releaseNotes;
    std::vector<UpdateAsset> assets;
};

std::string expectedAssetName(const std::string& version);
bool parseLatestReleaseJson(const std::string& jsonText, ReleaseInfo& out,
                            std::string& error);

struct CheckResult {
    std::string currentVersion;
    std::string latestVersion;
    bool hasUpdate = false;
    std::string releaseUrl;
    std::string releaseNotes;
    bool canInstall = false;
    UpdateAsset asset;
};

struct UpdateError {
    std::string code;
    std::string message;
    bool ok() const { return code.empty(); }
};

// ---- network-backed operations -------------------------------------------
// Query the latest GitHub release and compare it with currentVersion.
UpdateError checkForUpdate(const std::string& currentVersion, CheckResult& out);

// Re-query the latest release, download & verify the package and extract it
// into <installDir>/_data/updates/v<version>/staged. Never touches user data.
UpdateError prepareUpdate(const std::string& currentVersion,
                          const std::string& expectedVersion,
                          const std::filesystem::path& installDir,
                          std::filesystem::path& stagedDirOut,
                          std::string& versionOut, int64_t& sizeOut);

// ---- install / helper ----------------------------------------------------
std::filesystem::path currentInstallDir();
std::filesystem::path versionDirFor(const std::filesystem::path& installDir,
                                    const std::string& version);
std::filesystem::path stagedDirFor(const std::filesystem::path& installDir,
                                   const std::string& version);

// Start the extracted new exe in --apply-update helper mode.
UpdateError spawnUpdateHelper(const std::filesystem::path& installDir,
                              const std::filesystem::path& stagedDir,
                              const std::string& version,
                              unsigned long parentPid);

// Helper process entry point: wait for parent exit, swap exe + frontend/dist,
// roll back on failure and relaunch the installed app.
int runUpdateHelper(unsigned long parentPid,
                    const std::filesystem::path& installDir,
                    const std::filesystem::path& stagedDir,
                    const std::string& version);

// Best-effort cleanup of .old backups and stale staging dirs on normal start.
void cleanupUpdateLeftovers(const std::filesystem::path& installDir);

// ---- pure / testable helpers --------------------------------------------
std::string sha256Hex(const std::string& bytes, bool* ok = nullptr);
std::string sha256FileHex(const std::filesystem::path& path, bool& ok);

// Normalizes a ZIP entry name to '/' separators; rejects absolute paths,
// drive letters and '.'/'..' components. Empty result => invalid.
std::string normalizeZipEntry(const std::string& rawName, bool& ok);
bool extractZipSafely(const std::filesystem::path& zipPath,
                      const std::filesystem::path& destDir,
                      std::string& error);

// Moves the staged exe/frontend/dist into place, leaving *.old backups.
bool installStagedFiles(const std::filesystem::path& installDir,
                        const std::filesystem::path& stagedDir,
                        std::string& error);
bool rollbackStagedInstall(const std::filesystem::path& installDir,
                           std::string& error);

bool getFileProductVersion(const std::filesystem::path& exePath, Version& out);
bool isAllowedUpdateUrl(const std::string& url, bool allowLoopbackHttp);
bool hasOtherRunningInstance();

}  // namespace mra::update
