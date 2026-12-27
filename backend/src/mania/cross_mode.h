#pragma once
// Cross-mode (stable <-> lazer) recalculation support.
//
// The judgement engines are independent; recalculating an already loaded replay
// under the other profile means running the target engine on the same beatmap
// objects + replay frames, translating only mods whose semantics are common to
// both.  Unsupported source mods/settings are reported as structured issues so
// the HTTP layer and the UI can refuse the recalculation explicitly.
#include "session/session_store.h"

#include <string>
#include <vector>

namespace mra {

enum class CrossTarget { Lazer, StableV1, StableV2 };

struct CrossModeIssue {
    std::string code;   // "mod" | "custom_rate" | "missing_mod_info"
    std::string mod;    // mod acronym / stable bit label when relevant
};

struct CrossModeSupport {
    std::vector<CrossModeIssue> issues;
    bool ok() const { return issues.empty(); }
};

// Checks only the source replay's mod metadata against the common whitelist.
// targetLazer=true checks the lazer side of the whitelist; false checks the
// stable side (stable V1/V2 share the same source-mod requirements).
CrossModeSupport crossModeSupport(const OsrHeader& header, bool targetLazer);

struct CrossRecalcResult {
    bool ok = false;
    std::string errorCode;
    std::string message;
    std::vector<CrossModeIssue> issues;
};

// Runs the target engine against session.beatmap.objects / session.frames and
// replaces the analysis fields only on success.  Source identity (isLazer,
// replay/frames/beatmap/audio/skin, declared counts) is preserved; the
// previous analysis is left untouched when the request is not supported.
CrossRecalcResult recalculateSession(ReplaySession& session, CrossTarget target);

// ---- Same-source profile switches (overview switch) -----------------------
// stable V1 <-> V2: switches between the two already-computed stable passes
// (session.match / session.matchV2).  The stable matcher is NOT rerun and no
// cross-mode mod whitelist applies.  Rejects sessions whose active profile is
// lazer.  recalculated is left untouched; /summary derives profileConverted.
CrossRecalcResult applyStableRules(ReplaySession& session, bool useV2);

// lazer CL <-> no-CL: reruns matchLazer with the stored effective options and
// only overrides `classic`.  SV2 suppression is applied inside matchLazer as
// upstream.  Rejects sessions whose active profile is not lazer.
CrossRecalcResult applyLazerClassic(ReplaySession& session, bool classic);

}  // namespace mra