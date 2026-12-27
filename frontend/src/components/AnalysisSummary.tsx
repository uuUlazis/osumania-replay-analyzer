import { useSyncExternalStore } from "react";
import { sessionStore } from "../app/sessionStore";
import {
  JUDGEMENT_COLORS,
  JUDGEMENT_COUNT_KEY,
  JUDGEMENT_ORDER,
  LAZER_JUDGEMENTS,
  type JudgementCounts,
  type JudgementLabel,
} from "../models/types";
import { overviewModsTokens } from "../utils/modsText";
import type { RulesSwitchTarget } from "../models/types";
import { useT } from "../i18n";

export function fmtMs(ms: number): string {
  const sign = ms < 0 ? "-" : "+";
  return sign + Math.abs(ms).toFixed(1);
}

export function fmtTime(ms: number): string {
  const m = Math.floor(ms / 60000);
  const s = Math.floor((ms % 60000) / 1000);
  const cs = Math.floor((ms % 1000) / 10);
  return m + ":" + String(s).padStart(2, "0") + "." + String(cs).padStart(2, "0");
}

// 判定列定义: stable = 300g/300/... 映射; lazer = Perfect/Great/... 六档直名
function judgementDefs(lazer: boolean): JudgementLabel[] {
  if (lazer) return LAZER_JUDGEMENTS;
  return JUDGEMENT_ORDER.map((name) => ({
    label: name,
    key: JUDGEMENT_COUNT_KEY[name],
    color: JUDGEMENT_COLORS[name],
  }));
}

export function countsRow(counts: JudgementCounts, lazer: boolean) {
  const defs = judgementDefs(lazer);
  return (
    <tr key="c">
      {defs.map((d) => {
        const v = counts[d.key];
        return (
          <td key={d.label} className="judge-count-cell">
            <div className="judge-count-wrap">
              <span className="judge-badge" style={{ background: d.color }}>
                {d.label}
              </span>
              <span className="judge-count">{v}</span>
            </div>
          </td>
        );
      })}
    </tr>
  );
}


export function fmtAcc(v: number | undefined | null): string {
  return v != null && Number.isFinite(v) ? v.toFixed(2) + "%" : "—";
}


export default function AnalysisSummary({
  onOpenHandAnalysis,
  onOpenAdvancedAnalysis,
  onRequestRulesSwitch,
  rulesBusy = false,
}: {
  onOpenHandAnalysis: () => void;
  onOpenAdvancedAnalysis: () => void;
  onRequestRulesSwitch: (target: RulesSwitchTarget) => void;
  rulesBusy?: boolean;
}) {
  const t = useT();
  const snap = useSyncExternalStore(sessionStore.subscribe, sessionStore.get);
  const a = snap.analysis;
  if (!a) return null;
  const isLazer = a.scoreSource === "lazer";
  const lazerInfo = a.lazer;
  const recalc = a.recalculated === true;
  // 同源开关造成当前口径偏离原始口径时, 与跨模式重算一样按重算展示.
  const converted = recalc || a.profileConverted === true;
  const lazerClassic = a.lazerClassic === true;
  const sourceMode = a.sourceMode ?? a.scoreSource ?? "stable";
  const activeProfile = isLazer
    ? t(lazerClassic ? "lazer CL" : "lazer 无CL")
    : (a.rulesProfile ?? "v1") === "v2"
      ? "stable V2"
      : "stable V1";
  const modTokens = overviewModsTokens(a.mods, a.lazerMods, {
    activeLazer: isLazer,
    recalculated: recalc,
    rulesProfile: a.rulesProfile,
    sourceRulesProfile: a.sourceRulesProfile ?? null,
    lazerClassic,
  });
  const modsText = modTokens.length
    ? modTokens.map((tok) => tok.text).join(" ")
    : "-";
  const rulesSwitchTitle = isLazer
    ? a.lazerSv2 === true
      ? t("SV2 压制 CL 窗口分支，判定结果不变")
      : t("切换 lazer Classic (CL) 窗口分支")
    : t("切换 stable V1/V2 判定口径");
  const currentStableRules = (a.rulesProfile ?? "v1") === "v2" ? "v2" : "v1";
  // 切换口径后展示算法重算的 Score/Combo (未切换仍展示源回放声明值)。
  const scoreText = converted
    ? a.recomputed
      ? a.recomputed.score.toLocaleString()
      : "—"
    : snap.replay?.score.toLocaleString();
  const comboText = converted
    ? a.recomputed
      ? `${a.recomputed.maxCombo}x`
      : "—"
    : `${snap.replay?.maxCombo ?? 0}x`;
  // Accuracy 主值仍显示 2 位小数; 悬浮文本给出计算值的 4 位小数版本。
  const accuracyValue =
    isLazer || (a.rulesProfile ?? "v1") === "v2"
      ? a.accuracy?.scoreV2
      : a.accuracy?.scoreV1;
  const accuracyTitle =
    accuracyValue != null && Number.isFinite(accuracyValue)
      ? accuracyValue.toFixed(4) + "%"
      : undefined;

  return (
    <div className="panel">
      <h2>{t("总览")}</h2>
      {converted && (
        <div className="recalc-provenance">
          {t("原始来源 {source} · 当前按 {profile} 口径重算", {
            source: sourceMode,
            profile: activeProfile,
          })}
        </div>
      )}
      {converted && a.scoreSource === "stable" && sourceMode === "lazer" && (
        <div className="recalc-warning recalc-warning-summary">
          {t("由于 stable 的结算界面直接沿用 lazer 回放文件里的判定计数数据并直接按照 v1 口径计算 ACC，这将导致 LN 数较多的回放结算界面的计算结果没有实际意义；转换后以重算出的回放最后成绩为准。")}
        </div>
      )}
      {snap.replay && (
        <div className="stat-grid" style={{ marginBottom: 8 }}>
          <div className="stat">
            <div className="label">{t("玩家")}</div>
            <div className="value" style={{ fontSize: 14 }}>{snap.replay.player}</div>
          </div>
          <div className="stat" title={modsText}>
            <div className="label">Mods</div>
            <div
              className="value"
              style={{
                fontSize: 14,
                whiteSpace: "normal",
                wordBreak: "break-word",
              }}
            >
              {modTokens.length === 0
                ? "-"
                : modTokens.map((tok, i) => (
                    <span key={i}>
                      {i > 0 ? " " : ""}
                      <span className={tok.className}>{tok.text}</span>
                    </span>
                  ))}
            </div>
          </div>
          <div className="stat acc-stat">
            <div className="acc-main" title={accuracyTitle}>
              <div className="label">Accuracy</div>
              <div className="value" style={{ fontSize: 14 }}>
                {fmtAcc(accuracyValue)}
              </div>
            </div>
            <div
              className="rules-switch"
              role="group"
              aria-label={t("判定口径")}
              title={rulesSwitchTitle}
            >
              {isLazer ? (
                <>
                  <button
                    type="button"
                    className={
                      "rules-switch-btn" + (!lazerClassic ? " active" : "")
                    }
                    aria-pressed={!lazerClassic}
                    disabled={rulesBusy}
                    onClick={() => {
                      if (lazerClassic)
                        onRequestRulesSwitch({ kind: "lazer", classic: false });
                    }}
                  >
                    {t("无CL")}
                  </button>
                  <button
                    type="button"
                    className={
                      "rules-switch-btn" + (lazerClassic ? " active" : "")
                    }
                    aria-pressed={lazerClassic}
                    disabled={rulesBusy}
                    onClick={() => {
                      if (!lazerClassic)
                        onRequestRulesSwitch({ kind: "lazer", classic: true });
                    }}
                  >
                    CL
                  </button>
                </>
              ) : (
                <>
                  {(["v1", "v2"] as const).map((rules) => (
                    <button
                      key={rules}
                      type="button"
                      className={
                        "rules-switch-btn" +
                        (currentStableRules === rules ? " active" : "")
                      }
                      aria-pressed={currentStableRules === rules}
                      disabled={rulesBusy}
                      onClick={() => {
                        if (currentStableRules !== rules)
                          onRequestRulesSwitch({ kind: "stable", rules });
                      }}
                    >
                      {rules}
                    </button>
                  ))}
                </>
              )}
            </div>
          </div>
          {isLazer && !converted && (
            <div className="stat">
              <div className="label">Rank</div>
              <div className="value" style={{ fontSize: 14 }}>
                {lazerInfo?.rank || "—"}
              </div>
            </div>
          )}
          <div
            className="stat"
            title={t(
              converted
                ? "官方公式 · lazer 移植 SR · 按当前重算 counts"
                : "官方公式 · lazer 移植 SR · .osr 标定 counts",
            )}
          >
            <div className="label">pp</div>
            <div className="value" style={{ fontSize: 14 }}>
              {a.pp != null && a.pp >= 0 ? a.pp.toFixed(1) : "—"}
            </div>
          </div>
          {/* 切换口径后 Score/Combo 改用当前口径的算法重算值；
              未切换时仍展示源回放声明值。 */}
          <div className="stat" title={converted ? t("按当前口径重算") : undefined}>
            <div className="label">Score</div>
            <div className="value" style={{ fontSize: 14 }}>
              {scoreText}
            </div>
          </div>
          <div className="stat" title={converted ? t("按当前口径重算") : undefined}>
            <div className="label">Combo</div>
            <div className="value" style={{ fontSize: 14 }}>
              {comboText}
            </div>
          </div>
          <div className="stat">
            {/* 与选段分析的「平均偏移」同口径: 有符号均值 (不再取绝对值) */}
            <div className="label">{t("平均偏移")}</div>
            <div className="value">{fmtMs(a.offsets.mean)} ms</div>
          </div>
          <div className="stat">
            <div className="label">{t("打早平均 ({count})", { count: a.offsets.early })}</div>
            <div className="value">
              {a.offsets.early > 0 ? fmtMs(a.offsets.earlyMean) : "-"} ms
            </div>
          </div>
          <div className="stat">
            <div className="label">{t("打晚平均 ({count})", { count: a.offsets.late })}</div>
            <div className="value">
              {a.offsets.late > 0 ? fmtMs(a.offsets.lateMean) : "-"} ms
            </div>
          </div>
        </div>
      )}
      <div className="hand-open-row">
        <button
          className="btn"
          onClick={onOpenHandAnalysis}
          title={t("分析整局的左右手判定分布")}
        >
          {t("左右手分析")}
        </button>
        <button
          className="btn"
          onClick={onOpenAdvancedAnalysis}
          title={t("查看整局的进阶数据分析")}
        >
          {t("进阶数据分析")}
        </button>
      </div>
      <table className="hits">
        <tbody>{countsRow(a.counts, isLazer)}</tbody>
      </table>
      {isLazer && !converted && (
        <div style={{ color: "var(--text-dim)", fontSize: 12, marginTop: 4 }}>
          {lazerInfo?.countsSource === "ushort"
            ? t("判定计数与 ACC 为 stable 兼容近似 (尾块缺失, ushort 档重建)")
            : t("判定计数与 ACC 为 lazer 判定 profile 直接计算 (305 权重) · 声明值 (直接读取) 见成绩库")}
        </div>
      )}
    </div>
  );
}
