// In-app update helper unit tests (no network; synthetic files only).
#include "update/update.h"

#include <miniz.h>

#include <chrono>
#include <cstdio>
#include <filesystem>
#include <fstream>
#include <string>
#include <vector>

using namespace mra::update;
namespace fs = std::filesystem;

static int g_failures = 0;
#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            ++g_failures;                                                    \
        }                                                                    \
    } while (0)

#define CHECK_EQ(a, b)                                                       \
    do {                                                                     \
        const long long _va = (long long)(a);                                \
        const long long _vb = (long long)(b);                                \
        if (_va != _vb) {                                                    \
            std::printf("FAIL %s:%d: %s == %s (%lld vs %lld)\n", __FILE__,   \
                        __LINE__, #a, #b, _va, _vb);                         \
            ++g_failures;                                                    \
        }                                                                    \
    } while (0)

namespace {

fs::path makeTempDir(const char* tag) {
    const auto ticks = std::chrono::steady_clock::now().time_since_epoch().count();
    const fs::path dir = fs::current_path() / "build" /
                         (std::string("tmp_update_") + tag + "_" +
                          std::to_string(ticks));
    std::error_code ec;
    fs::remove_all(dir, ec);
    fs::create_directories(dir, ec);
    return dir;
}

void writeFile(const fs::path& path, const std::string& content) {
    std::error_code ec;
    fs::create_directories(path.parent_path(), ec);
    std::ofstream out(path, std::ios::binary | std::ios::trunc);
    out.write(content.data(), static_cast<std::streamsize>(content.size()));
}

std::string readFile(const fs::path& path) {
    std::ifstream in(path, std::ios::binary);
    return std::string((std::istreambuf_iterator<char>(in)),
                       std::istreambuf_iterator<char>());
}

void testVersionParse() {
    const auto a = parseVersion("0.2.1");
    CHECK(a.has_value());
    if (a) {
        CHECK_EQ(a->major, 0);
        CHECK_EQ(a->minor, 2);
        CHECK_EQ(a->patch, 1);
    }
    const auto b = parseVersion("v1.10.3");
    CHECK(b.has_value());
    if (b) {
        CHECK_EQ(b->major, 1);
        CHECK_EQ(b->minor, 10);
        CHECK_EQ(b->patch, 3);
    }
    CHECK(versionString(*b) == "1.10.3");
    CHECK(!parseVersion("1.2").has_value());
    CHECK(!parseVersion("1.2.3.4").has_value());
    CHECK(!parseVersion("1.2.3-beta").has_value());
    CHECK(!parseVersion("x.y.z").has_value());
    CHECK(!parseVersion("").has_value());
    CHECK(!parseVersion("1..2").has_value());
    CHECK(compareVersions(*parseVersion("0.2.1"), *parseVersion("0.2.2")) < 0);
    CHECK(compareVersions(*parseVersion("0.10.0"), *parseVersion("0.9.9")) > 0);
    CHECK(compareVersions(*parseVersion("1.0.0"), *parseVersion("v1.0.0")) == 0);
    CHECK(expectedAssetName("0.2.2") == "ManiaReplayAnalyzer-v0.2.2.zip");
}

void testReleaseJson() {
    const std::string json = R"({
      "tag_name": "v0.2.2",
      "html_url": "https://github.com/uuUlazis/osumania-replay-analyzer/releases/tag/v0.2.2",
      "body": "line1\nline2",
      "draft": false,
      "prerelease": false,
      "assets": [
        {"name": "ManiaReplayAnalyzer-v0.2.2.zip",
         "browser_download_url": "https://github.com/uuUlazis/osumania-replay-analyzer/releases/download/v0.2.2/ManiaReplayAnalyzer-v0.2.2.zip",
         "size": 1638199,
         "digest": "sha256:7A10EFC43E51E10E1B8BCC861B0A0670BDBA238617A0A1B6E1C1C369428E8522"},
        {"name": "other.txt", "browser_download_url": "https://example.com/x", "size": 1}
      ]
    })";
    ReleaseInfo rel;
    std::string error;
    CHECK(parseLatestReleaseJson(json, rel, error));
    CHECK(rel.tagName == "v0.2.2");
    CHECK(rel.version == "0.2.2");
    CHECK(rel.releaseNotes == "line1\nline2");
    CHECK(rel.assets.size() == 2);
    CHECK(rel.assets[0].name == "ManiaReplayAnalyzer-v0.2.2.zip");
    CHECK(rel.assets[0].size == 1638199);
    CHECK(rel.assets[0].sha256 ==
          "7a10efc43e51e10e1b8bcc861b0a0670bdba238617a0a1b6e1c1c369428e8522");
    CHECK(rel.assets[1].sha256.empty());

    ReleaseInfo bad;
    CHECK(!parseLatestReleaseJson("not json", bad, error));
    CHECK(!parseLatestReleaseJson("[1,2]", bad, error));
    CHECK(!parseLatestReleaseJson("{\"tag_name\":\"v0.2.2\",\"prerelease\":true}",
                                  bad, error));
    CHECK(!parseLatestReleaseJson("{\"tag_name\":\"nightly\"}", bad, error));
    CHECK(parseLatestReleaseJson("{\"tag_name\":\"v0.2.2\",\"assets\":"
                                  "[{\"name\":\"x\",\"browser_download_url\":\"u\""
                                  ",\"digest\":\"sha512:abc\"}]}",
                                  bad, error));
    CHECK(bad.assets.size() == 1 && bad.assets[0].sha256.empty());
    CHECK(bad.releaseUrl ==
          "https://github.com/uuUlazis/osumania-replay-analyzer/releases/tag/v0.2.2");
}

void testSha256() {
    bool ok = false;
    const std::string abc = sha256Hex("abc", &ok);
    CHECK(ok);
    CHECK(abc == "ba7816bf8f01cfea414140de5dae2223b00361a396177a9cb410ff61f20015ad");
    CHECK(sha256Hex("", &ok) ==
          "e3b0c44298fc1c149afbf4c8996fb92427ae41e4649b934ca495991b7852b855");
    CHECK(ok);
    const fs::path dir = makeTempDir("sha");
    const fs::path file = dir / "payload.bin";
    writeFile(file, "abc");
    ok = false;
    CHECK(sha256FileHex(file, ok) == abc);
    CHECK(ok);
    ok = true;
    CHECK(sha256FileHex(dir / "missing.bin", ok).empty());
    CHECK(!ok);
    std::error_code ec;
    fs::remove_all(dir, ec);
}

void testUrlValidation() {
    CHECK(isAllowedUpdateUrl("https://api.github.com/repos/x/y/releases/latest", false));
    CHECK(!isAllowedUpdateUrl("http://api.github.com/x", false));
    CHECK(!isAllowedUpdateUrl("http://127.0.0.1:8080/x", false));
    CHECK(isAllowedUpdateUrl("http://127.0.0.1:8080/x", true));
    CHECK(isAllowedUpdateUrl("http://localhost:8080/x", true));
    CHECK(isAllowedUpdateUrl("http://[::1]:8080/x", true));
    CHECK(!isAllowedUpdateUrl("http://example.com/x", true));
    CHECK(!isAllowedUpdateUrl("https://example.com/a b", false));
    CHECK(!isAllowedUpdateUrl("file:///C:/x", true));
    CHECK(!isAllowedUpdateUrl("", false));
}

void testZipEntryNormalize() {
    bool ok = false;
    CHECK(normalizeZipEntry("frontend/dist/index.html", ok) ==
          "frontend/dist/index.html");
    CHECK(ok);
    CHECK(normalizeZipEntry("a\\b\\c.txt", ok) == "a/b/c.txt");
    CHECK(ok);
    normalizeZipEntry("../evil.txt", ok);
    CHECK(!ok);
    normalizeZipEntry("a/../../evil.txt", ok);
    CHECK(!ok);
    normalizeZipEntry("/abs.txt", ok);
    CHECK(!ok);
    normalizeZipEntry("C:/abs.txt", ok);
    CHECK(!ok);
    normalizeZipEntry("a//b.txt", ok);
    CHECK(!ok);
    normalizeZipEntry("./a.txt", ok);
    CHECK(!ok);
    normalizeZipEntry("a/./b.txt", ok);
    CHECK(!ok);
    normalizeZipEntry("", ok);
    CHECK(!ok);
    normalizeZipEntry(std::string("a.txt\0evil", 10), ok);
    CHECK(!ok);
}

bool writeZip(const fs::path& zipPath, const std::vector<std::pair<std::string, std::string>>& entries) {
    mz_zip_archive zip{};
    if (!mz_zip_writer_init_heap(&zip, 0, 0)) return false;
    for (const auto& e : entries) {
        if (!mz_zip_writer_add_mem(&zip, e.first.c_str(), e.second.data(),
                                   e.second.size(), MZ_DEFAULT_COMPRESSION)) {
            mz_zip_writer_end(&zip);
            return false;
        }
    }
    void* buffer = nullptr;
    size_t size = 0;
    if (!mz_zip_writer_finalize_heap_archive(&zip, &buffer, &size)) {
        mz_zip_writer_end(&zip);
        return false;
    }
    std::ofstream out(zipPath, std::ios::binary | std::ios::trunc);
    out.write(static_cast<const char*>(buffer), static_cast<std::streamsize>(size));
    const bool ok = static_cast<bool>(out);
    out.close();
    mz_free(buffer);
    mz_zip_writer_end(&zip);
    return ok;
}

void testZipExtract() {
    const fs::path dir = makeTempDir("zip");
    const fs::path zipPath = dir / "ok.zip";
    CHECK(writeZip(zipPath, {{"ManiaReplayAnalyzer.exe", "EXE"},
                             {"frontend/dist/index.html", "<html>"},
                             {"README.md", "readme"}}));
    const fs::path dest = dir / "out";
    std::string error;
    CHECK(extractZipSafely(zipPath, dest, error));
    CHECK(readFile(dest / "ManiaReplayAnalyzer.exe") == "EXE");
    CHECK(readFile(dest / "frontend" / "dist" / "index.html") == "<html>");
    CHECK(readFile(dest / "README.md") == "readme");

    const fs::path evilZip = dir / "evil.zip";
    CHECK(writeZip(evilZip, {{"../evil.txt", "EVIL"},
                             {"ManiaReplayAnalyzer.exe", "EXE"}}));
    const fs::path evilDest = dir / "evil_out";
    error.clear();
    CHECK(!extractZipSafely(evilZip, evilDest, error));
    CHECK(!fs::exists(evilDest / "evil.txt"));
    CHECK(!fs::exists(dest / "evil.txt"));
    CHECK(!fs::exists(dir / "evil.txt"));

    const fs::path notZip = dir / "bad.zip";
    writeFile(notZip, "not a zip");
    CHECK(!extractZipSafely(notZip, dir / "bad_out", error));
    std::error_code ec;
    fs::remove_all(dir, ec);
}

void testInstallAndRollback() {
    const fs::path dir = makeTempDir("install");
    const fs::path install = dir / "install";
    const fs::path staged = install / "_data" / "updates" / "v9.9.9" / "staged";
    writeFile(install / "ManiaReplayAnalyzer.exe", "OLD_EXE");
    writeFile(install / "frontend" / "dist" / "index.html", "OLD_HTML");
    writeFile(install / "frontend" / "dist" / "assets" / "old.js", "OLD_JS");
    writeFile(install / "_data" / "last_state.json", "{\"language\":\"zh\"}");
    writeFile(staged / "ManiaReplayAnalyzer.exe", "NEW_EXE");
    writeFile(staged / "frontend" / "dist" / "index.html", "NEW_HTML");
    writeFile(staged / "frontend" / "dist" / "assets" / "new.js", "NEW_JS");

    std::string error;
    CHECK(installStagedFiles(install, staged, error));
    CHECK(readFile(install / "ManiaReplayAnalyzer.exe") == "NEW_EXE");
    CHECK(readFile(install / "frontend" / "dist" / "index.html") == "NEW_HTML");
    CHECK(readFile(install / "frontend" / "dist" / "assets" / "new.js") == "NEW_JS");
    CHECK(!fs::exists(install / "frontend" / "dist" / "assets" / "old.js"));
    CHECK(readFile(install / "_data" / "last_state.json") ==
          "{\"language\":\"zh\"}");
    CHECK(readFile(install / "ManiaReplayAnalyzer.exe.old") == "OLD_EXE");
    CHECK(readFile(install / "frontend" / "dist.old" / "index.html") == "OLD_HTML");
    CHECK(!fs::exists(staged / "frontend" / "dist"));

    CHECK(rollbackStagedInstall(install, error));
    CHECK(readFile(install / "ManiaReplayAnalyzer.exe") == "OLD_EXE");
    CHECK(readFile(install / "frontend" / "dist" / "index.html") == "OLD_HTML");
    CHECK(readFile(install / "frontend" / "dist" / "assets" / "old.js") == "OLD_JS");
    CHECK(!fs::exists(install / "frontend" / "dist" / "assets" / "new.js"));
    CHECK(!fs::exists(install / "ManiaReplayAnalyzer.exe.old"));
    CHECK(!fs::exists(install / "frontend" / "dist.old"));

    // Missing staged payload must fail without destroying the installed files.
    const fs::path incomplete = install / "_data" / "updates" / "v9.9.9" / "incomplete";
    writeFile(incomplete / "frontend" / "dist" / "index.html", "NEW_HTML");
    CHECK(!installStagedFiles(install, incomplete, error));
    CHECK(readFile(install / "ManiaReplayAnalyzer.exe") == "OLD_EXE");
    CHECK(readFile(install / "frontend" / "dist" / "index.html") == "OLD_HTML");

    // Cleanup removes backups and stale update staging but keeps user data/log.
    writeFile(install / "ManiaReplayAnalyzer.exe.old", "OLD_EXE");
    writeFile(install / "frontend" / "dist.old" / "index.html", "OLD_HTML");
    writeFile(install / "_data" / "updates" / "v9.9.9" / "staged" / "x.txt", "x");
    writeFile(install / "_data" / "updates" / "update.log", "log");
    cleanupUpdateLeftovers(install);
    CHECK(!fs::exists(install / "ManiaReplayAnalyzer.exe.old"));
    CHECK(!fs::exists(install / "frontend" / "dist.old"));
    CHECK(!fs::exists(install / "_data" / "updates" / "v9.9.9"));
    CHECK(fs::exists(install / "_data" / "updates" / "update.log"));
    CHECK(readFile(install / "_data" / "last_state.json") ==
          "{\"language\":\"zh\"}");
    std::error_code ec;
    fs::remove_all(dir, ec);
}

void testFileVersionProbe() {
    Version v;
    CHECK(!getFileProductVersion(fs::path("definitely_missing.exe"), v));
    const fs::path dir = makeTempDir("ver");
    const fs::path fake = dir / "fake.exe";
    writeFile(fake, "not a PE file");
    CHECK(!getFileProductVersion(fake, v));
    std::error_code ec;
    fs::remove_all(dir, ec);
}

}  // namespace

int main() {
    auto run = [](const char* name, void (*fn)()) {
        std::printf("[test] %s\n", name);
        std::fflush(stdout);
        fn();
    };
    run("versionParse", testVersionParse);
    run("releaseJson", testReleaseJson);
    run("sha256", testSha256);
    run("urlValidation", testUrlValidation);
    run("zipEntryNormalize", testZipEntryNormalize);
    run("zipExtract", testZipExtract);
    run("installAndRollback", testInstallAndRollback);
    run("fileVersionProbe", testFileVersionProbe);
    if (g_failures == 0) {
        std::printf("ALL TESTS PASSED (update)\n");
        return 0;
    }
    std::printf("%d FAILURES\n", g_failures);
    return 1;
}
