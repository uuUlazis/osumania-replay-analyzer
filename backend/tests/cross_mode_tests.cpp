// Cross-mode (stable <-> lazer) recalculation unit tests (synthetic data only).
// Covers the common-mod whitelist / unsupported issue reporting and the
// recalculation wiring (profile fields + engine outputs).
#include "mania/cross_mode.h"

#include "mania/analysis.h"

#include <cmath>
#include <cstdio>
#include <string>
#include <vector>

using namespace mra;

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

ManiaHitObject note(int idx, int col, int64_t t) {
    ManiaHitObject o;
    o.type = ManiaObjectType::Note;
    o.column = col;
    o.startTimeMs = t;
    o.sourceIndex = idx;
    return o;
}

ManiaHitObject hold(int idx, int col, int64_t t, int64_t end) {
    ManiaHitObject o;
    o.type = ManiaObjectType::Hold;
    o.column = col;
    o.startTimeMs = t;
    o.endTimeMs = end;
    o.sourceIndex = idx;
    return o;
}

struct Frames {
    std::vector<ReplayFrame> v;
    uint32_t prev = 0;
    void add(int64_t t, uint32_t mask) {
        ReplayFrame f;
        f.timeMs = t;
        f.rawKeys = mask;
        f.keyDownMask = mask & ~prev;
        f.keyUpMask = ~mask & prev;
        prev = mask;
        v.push_back(f);
    }
};

ReplaySession makeSession(bool lazerSource, uint32_t stableMods = 0,
                          std::vector<LazerMod> lazerMods = {},
                          bool tailPresent = true) {
    ReplaySession s;
    s.ready = true;
    s.keyCount = 4;
    s.beatmap.mode = 3;
    s.beatmap.keyCount = 4;
    s.beatmap.overallDifficulty = 5.0;
    s.beatmap.objects = {note(0, 0, 1000), hold(1, 1, 2000, 2600),
                         note(2, 2, 3200), hold(3, 3, 4000, 4600)};
    Frames f;
    f.add(0, 0);
    f.add(1020, 1u << 0);       // note col0: +20 ms
    f.add(1120, 0);
    f.add(2010, 1u << 1);       // hold col1 head: +10 ms
    f.add(2610, 0);             // tail release: +10 ms
    f.add(3200, 1u << 2);       // note col2: +0 ms
    f.add(3300, 0);
    f.add(4000, 1u << 3);       // hold col3 head: +0 ms
    f.add(4610, 0);             // tail release: +10 ms
    s.frames = std::move(f.v);
    s.replay.header.isLazer = lazerSource;
    s.replay.header.mods = stableMods;
    if (lazerSource) {
        s.replay.header.lazerExtra.present = tailPresent;
        s.replay.header.lazerExtra.mods = std::move(lazerMods);
    }
    s.isLazer = lazerSource;
    s.rulesLazer = lazerSource;
    s.rulesScoreV2 = lazerSource;
    s.stableCountMode = !lazerSource;
    return s;
}

LazerMod mod(const char* acronym, const char* settingKey = nullptr,
             const char* settingValue = nullptr) {
    LazerMod m;
    m.acronym = acronym;
    if (settingKey) m.settings[settingKey] = settingValue;
    return m;
}

bool hasIssue(const CrossModeSupport& s, const std::string& code,
              const std::string& mod = std::string()) {
    for (const auto& issue : s.issues)
        if (issue.code == code && issue.mod == mod) return true;
    return false;
}

void testStableWhitelist() {
    OsrHeader h;
    h.isLazer = false;
    h.mods = 0;
    CHECK(crossModeSupport(h, true).ok());
    CHECK(crossModeSupport(h, false).ok());
    h.mods = kModNoFail | kModEasy | kModHidden | kModHardRock |
             kModSuddenDeath | kModDoubleTime | kModHalfTime | kModNightcore |
             kModFlashlight | kModPerfect | kModKey4 | kModKey5 | kModKey6 |
             kModKey7 | kModKey8 | kModFadeIn | kModCinema | kModKey9 |
             kModScoreV2 | kModMirror | kModKey1 | kModKey2 | kModKey3;
    CHECK(crossModeSupport(h, true).ok());
    CHECK(crossModeSupport(h, false).ok());
    h.mods = kModRandom | kModRelax;
    CrossModeSupport sup = crossModeSupport(h, true);
    CHECK(!sup.ok());
    CHECK_EQ(sup.issues.size(), 2u);
    CHECK(hasIssue(sup, "mod", "RD"));
    CHECK(hasIssue(sup, "mod", "RX"));
    h.mods = (1u << 31);
    sup = crossModeSupport(h, false);
    CHECK(!sup.ok());
    CHECK(hasIssue(sup, "mod", "MOD_0x80000000"));
    h.mods = kModAutoplay | kModAutopilot | kModTarget | kModKeyCoop;
    sup = crossModeSupport(h, true);
    CHECK(!sup.ok());
    CHECK_EQ(sup.issues.size(), 4u);
    CHECK(hasIssue(sup, "mod", "AT"));
    CHECK(hasIssue(sup, "mod", "AP"));
    CHECK(hasIssue(sup, "mod", "TP"));
    CHECK(hasIssue(sup, "mod", "COOP"));
}

void testLazerWhitelist() {
    OsrHeader h;
    h.isLazer = true;
    h.lazerExtra.present = false;
    CrossModeSupport sup = crossModeSupport(h, false);
    CHECK(!sup.ok());
    CHECK(hasIssue(sup, "missing_mod_info"));
    h.lazerExtra.present = true;
    CHECK(crossModeSupport(h, true).ok());
    h.lazerExtra.mods = {mod("NF"), mod("HD"), mod("SD"), mod("PF"),
                         mod("FL"), mod("HR"), mod("EZ"), mod("DT"),
                         mod("NC", "speed_change", "1.5"),
                         mod("HT", "speed_change", "0.75"), mod("MR"),
                         mod("SV2")};
    CHECK(crossModeSupport(h, false).ok());
    h.lazerExtra.mods = {mod("CL"), mod("NR"), mod("DA"), mod("IN"),
                         mod("HO"), mod("RD"), mod("DC"), mod("ZZ")};
    sup = crossModeSupport(h, true);
    CHECK(!sup.ok());
    CHECK_EQ(sup.issues.size(), 8u);
    for (const char* a : {"CL", "NR", "DA", "IN", "HO", "RD", "DC", "ZZ"})
        CHECK(hasIssue(sup, "mod", a));
    h.lazerExtra.mods = {mod("DT", "speed_change", "1.25")};
    sup = crossModeSupport(h, true);
    CHECK(!sup.ok());
    CHECK(hasIssue(sup, "custom_rate", "DT"));
    h.lazerExtra.mods = {mod("HT", "speed_change", "0.5"),
                         mod("NC", "speed_change", "abc")};
    sup = crossModeSupport(h, true);
    CHECK(!sup.ok());
    CHECK(hasIssue(sup, "custom_rate", "HT"));
    CHECK(hasIssue(sup, "custom_rate", "NC"));
}

void testRecalcStableToLazerAndBack() {
    ReplaySession s = makeSession(false);
    CrossRecalcResult r = recalculateSession(s, CrossTarget::Lazer);
    CHECK(r.ok);
    CHECK(s.recalculated);
    CHECK(s.rulesLazer);
    CHECK(s.rulesScoreV2);
    CHECK(!s.stableCountMode);
    CHECK_EQ(s.analysis.counts.judged(), 6);  // 2 notes + 2 LN head/tail
    CHECK_EQ(s.match.events.size(), s.matchV2.events.size());
    CHECK(s.isLazer == false);  // source identity preserved
    r = recalculateSession(s, CrossTarget::StableV1);
    CHECK(r.ok);
    CHECK(s.recalculated);
    CHECK(!s.rulesLazer);
    CHECK(!s.rulesScoreV2);
    CHECK(s.stableCountMode);
    CHECK_EQ(s.analysis.stableCounts.judged(), 4);  // whole-LN stable view
    CHECK_EQ(s.analysis.counts.judged(), 6);
    r = recalculateSession(s, CrossTarget::StableV2);
    CHECK(r.ok);
    CHECK(!s.rulesLazer);
    CHECK(s.rulesScoreV2);
    CHECK(!s.stableCountMode);
    CHECK_EQ(s.analysis.counts.judged(), 6);
    CHECK(s.isLazer == false);
    // Common mods translate (DT is the same 1.5x on both sides).
    ReplaySession dt = makeSession(false, kModDoubleTime | kModHardRock);
    r = recalculateSession(dt, CrossTarget::Lazer);
    CHECK(r.ok);
    CHECK_EQ(dt.analysis.counts.judged(), 6);
}

void testRecalcLazerToStable() {
    ReplaySession s = makeSession(true, 0,
                                  {mod("HR"), mod("DT"), mod("MR")}, true);
    CrossRecalcResult r = recalculateSession(s, CrossTarget::StableV1);
    CHECK(r.ok);
    CHECK(s.isLazer == true);  // source identity preserved
    CHECK(s.recalculated);
    CHECK(!s.rulesLazer);
    CHECK(!s.rulesScoreV2);
    CHECK(s.stableCountMode);
    CHECK_EQ(s.analysis.stableCounts.judged(), 4);
    r = recalculateSession(s, CrossTarget::StableV2);
    CHECK(r.ok);
    CHECK(s.rulesScoreV2);
    CHECK(!s.stableCountMode);
    CHECK_EQ(s.analysis.counts.judged(), 6);
}

void testUnsupportedLeavesSessionUntouched() {
    ReplaySession s = makeSession(false, kModRandom);
    const auto beforeCounts = s.analysis.counts;
    CrossRecalcResult r = recalculateSession(s, CrossTarget::Lazer);
    CHECK(!r.ok);
    CHECK(r.errorCode == "RECALC_UNSUPPORTED");
    CHECK(!r.issues.empty());
    CHECK(!s.recalculated);
    CHECK(!s.rulesLazer);
    CHECK_EQ(s.analysis.counts.judged(), beforeCounts.judged());
    ReplaySession lz = makeSession(true, 0, {mod("CL")}, true);
    r = recalculateSession(lz, CrossTarget::StableV1);
    CHECK(!r.ok);
    CHECK(r.errorCode == "RECALC_UNSUPPORTED");
    CHECK(!lz.recalculated);
    CHECK(lz.isLazer);
    ReplaySession missing = makeSession(true, 0, {}, false);
    r = recalculateSession(missing, CrossTarget::StableV1);
    CHECK(!r.ok);
    CHECK(!r.issues.empty() && r.issues[0].code == "missing_mod_info");
}

void testStableRuleSwitch() {
    ReplaySession s = makeSession(false);
    CrossRecalcResult r = recalculateSession(s, CrossTarget::StableV1);
    CHECK(r.ok);
    CHECK(!s.rulesLazer);
    CHECK(!s.rulesScoreV2);
    CHECK(s.stableCountMode);
    CHECK_EQ(s.analysis.stableCounts.judged(), 4);
    r = applyStableRules(s, true);
    CHECK(r.ok);
    CHECK(!s.rulesLazer);
    CHECK(s.rulesScoreV2);
    CHECK(!s.stableCountMode);
    CHECK_EQ(s.analysis.counts.judged(), 6);
    // V1 pass stays available and switching back restores stable unit counts.
    r = applyStableRules(s, false);
    CHECK(r.ok);
    CHECK(!s.rulesScoreV2);
    CHECK(s.stableCountMode);
    CHECK_EQ(s.analysis.stableCounts.judged(), 4);
    CHECK_EQ(s.analysis.counts.judged(), 6);
    // Active lazer profile rejects the stable V1/V2 switch.
    ReplaySession lz = makeSession(true, 0, {}, true);
    r = recalculateSession(lz, CrossTarget::Lazer);
    CHECK(r.ok);
    r = applyStableRules(lz, true);
    CHECK(!r.ok);
    CHECK(r.errorCode == "PROFILE_NOT_STABLE");
}

void testLazerClassicSwitch() {
    // Note at 1000 pressed at +18 ms: OD5 normal perfect window is 19.4 ms
    // (perfect) while Classic native perfect window is floor(16*m)+0.5 =
    // 16.5 ms (great).  This makes the classic toggle observable in counts.
    auto retime = [](ReplaySession& s) {
        for (ReplayFrame& f : s.frames) {
            if (f.timeMs == 1020) f.timeMs = 1018;
            if (f.timeMs == 1120) f.timeMs = 1118;
        }
    };
    ReplaySession s = makeSession(true, 0, {}, true);
    retime(s);
    CrossRecalcResult r = recalculateSession(s, CrossTarget::Lazer);
    CHECK(r.ok);
    CHECK(s.hasLazerOptions);
    CHECK(!s.lazerClassic);
    const int basePerfect = s.analysis.counts.perfect;
    r = applyLazerClassic(s, true);
    CHECK(r.ok);
    CHECK(s.rulesLazer);
    CHECK(s.rulesScoreV2);
    CHECK(!s.stableCountMode);
    CHECK(s.lazerClassic);
    CHECK(s.lazerOptions.classic);
    CHECK(s.analysis.counts.perfect < basePerfect);
    CHECK_EQ(s.match.events.size(), s.matchV2.events.size());
    r = applyLazerClassic(s, false);
    CHECK(r.ok);
    CHECK(!s.lazerClassic);
    CHECK_EQ(s.analysis.counts.perfect, basePerfect);
    // Active stable profile rejects the lazer CL switch.
    ReplaySession st = makeSession(false);
    r = recalculateSession(st, CrossTarget::StableV1);
    CHECK(r.ok);
    r = applyLazerClassic(st, true);
    CHECK(!r.ok);
    CHECK(r.errorCode == "PROFILE_NOT_LAZER");
    // SV2 suppresses the Classic window branch, so the toggle keeps counts.
    ReplaySession sv2s = makeSession(true, 0, {mod("SV2")}, true);
    retime(sv2s);
    r = recalculateSession(sv2s, CrossTarget::Lazer);
    CHECK(r.ok);
    CHECK(sv2s.lazerOptions.scoreV2);
    const int sv2Perfect = sv2s.analysis.counts.perfect;
    r = applyLazerClassic(sv2s, true);
    CHECK(r.ok);
    CHECK(sv2s.lazerClassic);
    CHECK_EQ(sv2s.analysis.counts.perfect, sv2Perfect);
}

}  // namespace

int main() {
    struct Case { const char* name; void (*fn)(); } cases[] = {
        {"stable whitelist", testStableWhitelist},
        {"lazer whitelist", testLazerWhitelist},
        {"stable -> lazer -> stable", testRecalcStableToLazerAndBack},
        {"lazer -> stable", testRecalcLazerToStable},
        {"unsupported untouched", testUnsupportedLeavesSessionUntouched},
        {"stable rules switch", testStableRuleSwitch},
        {"lazer classic switch", testLazerClassicSwitch},
    };
    for (const Case& c : cases) {
        const int before = g_failures;
        c.fn();
        std::printf("[%s] %s\n", g_failures == before ? "ok  " : "FAIL", c.name);
    }
    if (g_failures == 0) {
        std::printf("ALL TESTS PASSED (cross mode)\n");
        return 0;
    }
    std::printf("%d FAILURES\n", g_failures);
    return 1;
}