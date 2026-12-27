#include "mania/cross_mode.h"

#include "mania/analysis.h"
#include "mania/hit_matcher.h"
#include "mania/lazer_matcher.h"

#include <cmath>
#include <cstdio>
#include <cstdlib>

namespace mra {
namespace {

void addIssue(std::vector<CrossModeIssue>& out, const char* code,
              const std::string& mod = std::string()) {
    for (const auto& issue : out)
        if (issue.code == code && issue.mod == mod) return;
    out.push_back(CrossModeIssue{code, mod});
}

bool parseFinite(const std::string& raw, double& out) {
    try {
        size_t used = 0;
        const double v = std::stod(raw, &used);
        if (used == raw.size() && std::isfinite(v)) { out = v; return true; }
    } catch (...) {
    }
    return false;
}

// speed_change defaults: HT 0.75, DT/NC 1.5.  Any other/absent-unparseable
// value is outside the common whitelist (standard rates only).
bool lazerRateIsStandard(const LazerMod& mod) {
    const double standard = mod.acronym == "HT" ? 0.75 : 1.5;
    const auto it = mod.settings.find("speed_change");
    if (it == mod.settings.end()) return true;
    double rate = 0.0;
    return parseFinite(it->second, rate) && std::fabs(rate - standard) < 1e-9;
}

double lazerRateValue(const LazerMod& mod) {
    const double standard = mod.acronym == "HT" ? 0.75 : 1.5;
    const auto it = mod.settings.find("speed_change");
    if (it == mod.settings.end()) return standard;
    double rate = 0.0;
    return parseFinite(it->second, rate) ? rate : standard;
}

const char* stableBlockedLabel(uint32_t bit) {
    switch (bit) {
        case kModRelax: return "RX";
        case kModAutoplay: return "AT";
        case kModAutopilot: return "AP";
        case kModRandom: return "RD";
        case kModTarget: return "TP";
        case kModKeyCoop: return "COOP";
        default: return nullptr;
    }
}

bool stableBitAllowed(uint32_t bit) {
    // Common judging mods + known non-judging / key-count / score-mode bits.
    // Random, Relax, Autoplay, Autopilot, Target, KeyCoop and unknown bits
    // are deliberately excluded.
    switch (bit) {
        case kModNoFail:
        case kModEasy:
        case kModTouch:
        case kModHidden:
        case kModHardRock:
        case kModSuddenDeath:
        case kModDoubleTime:
        case kModHalfTime:
        case kModNightcore:
        case kModFlashlight:
        case kModSpunOut:
        case kModPerfect:
        case kModKey4:
        case kModKey5:
        case kModKey6:
        case kModKey7:
        case kModKey8:
        case kModFadeIn:
        case kModCinema:
        case kModKey9:
        case kModScoreV2:
        case kModMirror:
        case kModKey1:
        case kModKey2:
        case kModKey3:
            return true;
        default:
            return false;
    }
}

bool lazerModAllowed(const std::string& acronym) {
    return acronym == "HR" || acronym == "EZ" || acronym == "DT" ||
           acronym == "NC" || acronym == "HT" || acronym == "MR" ||
           acronym == "SV2" || acronym == "NF" || acronym == "HD" ||
           acronym == "SD" || acronym == "PF" || acronym == "FL";
}

struct StableModBits {
    uint32_t mods = 0;
    bool mirror = false;
};

StableModBits stableBitsFromLazer(const std::vector<LazerMod>& mods) {
    StableModBits out;
    bool hr = false, ez = false;
    double rate = 1.0;
    for (const LazerMod& m : mods) {
        if (m.acronym == "HR") hr = true;
        else if (m.acronym == "EZ") ez = true;
        else if (m.acronym == "MR") out.mirror = true;
        else if (m.acronym == "DT" || m.acronym == "NC" || m.acronym == "HT")
            rate = lazerRateValue(m);
    }
    if (hr) out.mods |= kModHardRock;
    if (ez) out.mods |= kModEasy;
    if (out.mirror) out.mods |= kModMirror;
    if (std::fabs(rate - 1.5) < 1e-9) out.mods |= kModDoubleTime;
    else if (std::fabs(rate - 0.75) < 1e-9) out.mods |= kModHalfTime;
    return out;
}

}  // namespace

CrossModeSupport crossModeSupport(const OsrHeader& header, bool targetLazer) {
    CrossModeSupport out;
    (void)targetLazer;  // both targets require the same source-mod whitelist
    if (header.isLazer) {
        if (!header.lazerExtra.present) {
            addIssue(out.issues, "missing_mod_info");
            return out;
        }
        for (const LazerMod& m : header.lazerExtra.mods) {
            const std::string& a = m.acronym;
            if (!lazerModAllowed(a)) {
                addIssue(out.issues, "mod", a.empty() ? "?" : a);
                continue;
            }
            if ((a == "DT" || a == "NC" || a == "HT") &&
                !lazerRateIsStandard(m)) {
                addIssue(out.issues, "custom_rate", a);
            }
        }
        return out;
    }
    for (uint32_t bit = 1u; bit != 0u; bit <<= 1) {
        if ((header.mods & bit) == 0u) continue;
        if (stableBitAllowed(bit)) continue;
        const char* label = stableBlockedLabel(bit);
        if (label) {
            addIssue(out.issues, "mod", label);
        } else {
            char buf[32];
            std::snprintf(buf, sizeof(buf), "MOD_0x%08X", bit);
            addIssue(out.issues, "mod", buf);
        }
    }
    return out;
}

CrossRecalcResult recalculateSession(ReplaySession& session, CrossTarget target) {
    CrossRecalcResult result;
    if (!session.ready || session.keyCount <= 0) {
        result.errorCode = "SESSION_NOT_READY";
        result.message = "session is not ready for recalculation";
        return result;
    }
    const bool targetLazer = target == CrossTarget::Lazer;
    CrossModeSupport support =
        crossModeSupport(session.replay.header, targetLazer);
    if (!support.ok()) {
        result.errorCode = "RECALC_UNSUPPORTED";
        result.message =
            "replay has mods/settings that cannot be equivalently recalculated";
        result.issues = std::move(support.issues);
        return result;
    }
    const OsrHeader& h = session.replay.header;

    if (targetLazer) {
        LazerMatchOptions lo;
        lo.od = session.beatmap.overallDifficulty;
        lo.keyCount = session.keyCount;
        if (h.isLazer) {
            for (const LazerMod& m : h.lazerExtra.mods) {
                const std::string& a = m.acronym;
                if (a == "DT" || a == "NC") lo.rate = lazerRateValue(m);
                else if (a == "HT") lo.rate = lazerRateValue(m);
                else if (a == "HR") lo.hardRock = true;
                else if (a == "EZ") lo.easy = true;
                else if (a == "MR") lo.mirror = true;
                else if (a == "SV2") lo.scoreV2 = true;
            }
        } else {
            if (h.mods & kModHardRock) lo.hardRock = true;
            if (h.mods & kModEasy) lo.easy = true;
            if (h.mods & (kModDoubleTime | kModNightcore)) lo.rate = 1.5;
            else if (h.mods & kModHalfTime) lo.rate = 0.75;
            if (h.mods & kModMirror) lo.mirror = true;
            if (h.mods & kModScoreV2) lo.scoreV2 = true;
        }
        lo.scoreMultiplier = h.isLazer
            ? lazerManiaScoreMultiplier(h.lazerExtra.mods)
            : lazerManiaScoreMultiplierFromStableMods(h.mods);
        LazerMatchResult lm =
            matchLazer(session.beatmap.objects, session.frames, lo);
        MatchResult m = lm.match;
        session.match = std::move(lm.match);
        session.matchV2 = std::move(m);
        session.analysis = analyzeMatch(session.match, session.keyCount);
        session.rulesScoreV2 = true;
        session.stableCountMode = false;
        session.rulesLazer = true;
        session.hasLazerOptions = true;
        session.lazerOptions = lo;
        session.lazerClassic = lo.classic;
    } else {
        StableModBits bits;
        if (h.isLazer) {
            bits = stableBitsFromLazer(h.lazerExtra.mods);
        } else {
            const uint32_t keep = kModEasy | kModHardRock | kModDoubleTime |
                                  kModNightcore | kModHalfTime | kModMirror;
            bits.mods = h.mods & keep;
            bits.mirror = (h.mods & kModMirror) != 0;
        }
        const bool useV2 = target == CrossTarget::StableV2;
        MatchOptions base;
        base.windows = ManiaWindows::fromOD(session.beatmap.overallDifficulty);
        base.od = session.beatmap.overallDifficulty;
        base.nativeManiaBeatmap = session.beatmap.isMania();
        base.mirrorColumns = bits.mirror;
        base.mods = bits.mods & ~kModScoreV2;
        base.scoreV2 = false;
        MatchResult m1 = matchReplayToObjects(
            session.beatmap.objects, session.keyCount, session.frames, base);
        MatchOptions v2 = base;
        v2.scoreV2 = true;
        v2.mods = base.mods | kModScoreV2;
        MatchResult m2 = matchReplayToObjects(
            session.beatmap.objects, session.keyCount, session.frames, v2);
        session.match = std::move(m1);
        session.matchV2 = std::move(m2);
        session.analysis =
            analyzeMatch(useV2 ? session.matchV2 : session.match, session.keyCount);
        session.rulesScoreV2 = useV2;
        session.stableCountMode = !useV2;
        session.rulesLazer = false;
    }
    session.recalculated = true;
    session.segments.clear();
    result.ok = true;
    return result;
}

CrossRecalcResult applyStableRules(ReplaySession& session, bool useV2) {
    CrossRecalcResult result;
    if (!session.ready || session.keyCount <= 0) {
        result.errorCode = "SESSION_NOT_READY";
        result.message = "session is not ready for recalculation";
        return result;
    }
    if (session.rulesLazer) {
        result.errorCode = "PROFILE_NOT_STABLE";
        result.message = "active judgement profile is not stable";
        return result;
    }
    session.analysis = analyzeMatch(
        useV2 ? session.matchV2 : session.match, session.keyCount);
    session.rulesScoreV2 = useV2;
    // V1 = one judgement per object (stableCounts); V2 = LN heads+tails.
    session.stableCountMode = !useV2;
    session.rulesLazer = false;
    session.segments.clear();
    result.ok = true;
    return result;
}

CrossRecalcResult applyLazerClassic(ReplaySession& session, bool classic) {
    CrossRecalcResult result;
    if (!session.ready || session.keyCount <= 0) {
        result.errorCode = "SESSION_NOT_READY";
        result.message = "session is not ready for recalculation";
        return result;
    }
    if (!session.rulesLazer) {
        result.errorCode = "PROFILE_NOT_LAZER";
        result.message = "active judgement profile is not lazer";
        return result;
    }
    if (!session.hasLazerOptions) {
        result.errorCode = "LAZER_OPTIONS_UNAVAILABLE";
        result.message = "lazer engine options are unavailable";
        return result;
    }
    LazerMatchOptions opts = session.lazerOptions;
    opts.classic = classic;
    LazerMatchResult lm = matchLazer(session.beatmap.objects, session.frames, opts);
    session.match = std::move(lm.match);
    session.matchV2 = session.match;  // lazer has a single judgement profile
    session.analysis = analyzeMatch(session.match, session.keyCount);
    session.rulesLazer = true;
    session.rulesScoreV2 = true;
    session.stableCountMode = false;
    session.lazerClassic = classic;
    session.lazerOptions = opts;
    session.hasLazerOptions = true;
    session.segments.clear();
    result.ok = true;
    return result;
}

}  // namespace mra