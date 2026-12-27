import { useEffect, useState } from "react";
import type { RecalcIssue, RecalcSupport, ScoreSourceMode } from "../models/types";
import { useT } from "../i18n";

export type StableRules = "v1" | "v2";

interface Props {
  target: ScoreSourceMode;
  support: RecalcSupport | undefined;
  initialStableRules: StableRules;
  // lazer source -> stable target: stable's own result screen may reuse the
  // replay file's declared counts; the recalculation uses algorithm values.
  showStableNotice: boolean;
  onCancel: () => void;
  onFallback: () => void;
  onConfirm: (stableRules: StableRules | undefined) => void;
}

function formatIssue(issue: RecalcIssue, t: ReturnType<typeof useT>): string {
  switch (issue.code) {
    case "missing_mod_info":
      return t("缺少 lazer 尾块 mod 信息");
    case "custom_rate":
      return t("自定义倍率 ({mod})", { mod: issue.mod || "?" });
    case "mod":
      return issue.mod || "?";
    default:
      return issue.mod || issue.code;
  }
}

// Cross-mode recalculation confirmation.  The caller owns the session/mode;
// this component only renders the yes / no / cancel (or unsupported fallback)
// decision and the in-memory stable V1/V2 draft choice.
export default function RecalcDialog({
  target,
  support,
  initialStableRules,
  showStableNotice,
  onCancel,
  onFallback,
  onConfirm,
}: Props) {
  const t = useT();
  const [stableRules, setStableRules] = useState<StableRules>(initialStableRules);
  const supported = support?.ok === true;
  const issues = support?.unsupported ?? [];

  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if (e.key === "Escape") onCancel();
    };
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  }, [onCancel]);

  const profile =
    target === "lazer"
      ? "lazer"
      : supported
        ? stableRules === "v2"
          ? "stable V2"
          : "stable V1"
        : "stable";

  return (
    <div
      className="score-modal-backdrop recalc-backdrop"
      onMouseDown={(e) => {
        if (e.target === e.currentTarget) onCancel();
      }}
    >
      <div
        className="score-modal recalc-modal"
        role="dialog"
        aria-modal="true"
        aria-labelledby="recalc-dialog-title"
        onMouseDown={(e) => e.stopPropagation()}
      >
        <div className="score-modal-head">
          <h2 id="recalc-dialog-title">{t("切换计算口径")}</h2>
          <button
            type="button"
            className="recalc-close"
            onClick={onCancel}
            aria-label={t("关闭")}
            title={t("关闭 (Esc)")}
          >
            ×
          </button>
        </div>

        {supported ? (
          <>
            <div className="recalc-question">
              {t("当前已载入一个回放，是否按 {profile} 口径重新计算当前成绩？", { profile })}
            </div>
            {target === "stable" && showStableNotice && (
              <div className="recalc-warning">
                {t("由于 stable 的结算界面直接沿用 lazer 回放文件里的判定计数数据并直接按照 v1 口径计算 ACC，这将导致 LN 数较多的回放结算界面的计算结果没有实际意义；转换后以重算出的回放最后成绩为准。")}
              </div>
            )}
            {target === "stable" ? (
              <fieldset className="recalc-rules">
                <legend>{t("stable 判定规则")}</legend>
                <label>
                  <input
                    type="radio"
                    name="recalc-stable-rules"
                    checked={stableRules === "v1"}
                    onChange={() => setStableRules("v1")}
                  />
                  {t("stable V1 — 长条整条一次判定")}
                </label>
                <label>
                  <input
                    type="radio"
                    name="recalc-stable-rules"
                    checked={stableRules === "v2"}
                    onChange={() => setStableRules("v2")}
                  />
                  {t("stable V2 — 长条头尾分别判定")}
                </label>
              </fieldset>
            ) : (
              <div className="recalc-note">
                {t("lazer 口径：长条头尾分别计，305 权重")}
              </div>
            )}
          </>
        ) : (
          <>
            <div className="recalc-question">
              {t("当前回放含以下无法按 {profile} 口径等价重算的项目：", { profile })}
            </div>
            <ul className="recalc-issues">
              {issues.map((issue, i) => (
                <li key={`${issue.code}:${issue.mod ?? ""}:${i}`}>
                  {formatIssue(issue, t)}
                </li>
              ))}
            </ul>
            <div className="recalc-note">
              {t("本轮先支持通用 mod；这些项目的专项重算将在后续提供。你可以仅切换模式（会清空当前分析，保留成绩库与皮肤路径），或取消。")}
            </div>
          </>
        )}

        <div className="recalc-actions">
          {supported ? (
            <>
              <button type="button" className="btn" onClick={onCancel} autoFocus>
                {t("取消")}
              </button>
              <span className="spacer" />
              <button type="button" className="btn" onClick={onFallback}>
                {t("否")}
              </button>
              <button
                type="button"
                className="btn primary"
                onClick={() => onConfirm(target === "stable" ? stableRules : undefined)}
              >
                {t("是")}
              </button>
            </>
          ) : (
            <>
              <button type="button" className="btn" onClick={onCancel} autoFocus>
                {t("取消")}
              </button>
              <span className="spacer" />
              <button type="button" className="btn primary" onClick={onFallback}>
                {t("仅切换模式")}
              </button>
            </>
          )}
        </div>
      </div>
    </div>
  );
}
