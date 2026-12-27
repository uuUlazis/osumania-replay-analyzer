// 进阶数据分析小窗: 全局 / 选段两用模态 (与左右手分析同构:
// backdrop 不点击关闭, 只走关闭按钮 / Esc)。
import { useEffect, useState, useSyncExternalStore } from "react";
import { api } from "../api/client";
import { sessionStore } from "../app/sessionStore";
import { fmtTime } from "./AnalysisSummary";
import type { AdvancedAnalysisResponse } from "../models/types";
import { useT } from "../i18n";

// scope = { startMs, endMs } → 选段; scope = {} → 全局; null → 关闭
export interface AdvancedScope {
  startMs?: number;
  endMs?: number;
}

interface Props {
  scope: AdvancedScope | null;
  onClose: () => void;
}

function fmtSigned3(ms: number): string {
  return (ms < 0 ? "-" : "+") + Math.abs(ms).toFixed(3);
}

export default function AdvancedAnalysisWindow({ scope, onClose }: Props) {
  const t = useT();
  const sid = useSyncExternalStore(sessionStore.subscribe, sessionStore.get).sessionId;
  const [data, setData] = useState<AdvancedAnalysisResponse | null>(null);
  const [error, setError] = useState<string | null>(null);
  const [busy, setBusy] = useState(false);
  // 多押左右手复用左右手分析的同一持久化中键归属
  const [centerToLeft, setCenterToLeft] = useState(false);

  const isSegment = scope?.startMs != null && scope?.endMs != null;

  useEffect(() => {
    if (!scope) return;
    let cancelled = false;
    api
      .lastState()
      .then((s) => {
        if (!cancelled && typeof s.handCenterToLeft === "boolean")
          setCenterToLeft(s.handCenterToLeft);
      })
      .catch(() => {});
    return () => {
      cancelled = true;
    };
  }, [scope]);

  useEffect(() => {
    if (!scope || !sid) return;
    let cancelled = false;
    setBusy(true);
    setError(null);
    api
      .advanced(sid, centerToLeft, scope.startMs, scope.endMs)
      .then((d) => {
        if (!cancelled) setData(d);
      })
      .catch((e) => {
        if (!cancelled) {
          setData(null);
          setError(e instanceof Error ? e.message : String(e));
        }
      })
      .finally(() => {
        if (!cancelled) setBusy(false);
      });
    return () => {
      cancelled = true;
    };
  }, [scope, sid, centerToLeft]);

  useEffect(() => {
    if (!scope) return;
    const onKey = (e: KeyboardEvent) => {
      if (e.key === "Escape") onClose();
    };
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  }, [scope, onClose]);

  if (!scope) return null;

  const toggleCenter = (v: boolean) => {
    setCenterToLeft(v);
    api.saveLastState({ handCenterToLeft: v }).catch(() => undefined);
  };

  return (
    <div className="score-modal-backdrop">
      <div className="score-modal hand-modal advanced-modal">
        <div className="score-modal-head">
          <h2>{t("进阶数据分析")}</h2>
          <span className="hand-subtitle">
            {isSegment && scope.startMs != null && scope.endMs != null
              ? t("选段 {start}–{end}", {
                  start: fmtTime(scope.startMs),
                  end: fmtTime(scope.endMs),
                })
              : t("全局")}
          </span>
          <button className="btn hand-close" onClick={onClose} title={t("关闭 (Esc)")}>
            ✕
          </button>
        </div>
        {data?.odd && (
          <div className="hand-center-row">
            <button
              type="button"
              className={"hand-switch" + (centerToLeft ? " on-left" : " on-right")}
              title={t("切换中键归属 (写入 last_state)")}
              onClick={() => toggleCenter(!centerToLeft)}
            >
              <span className="hand-switch-knob" />
            </button>
            <span className="hand-switch-text">{centerToLeft ? t("中键归左") : t("中键归右")}</span>
          </div>
        )}
        {busy && <div className="hand-loading">{t("分析中…")}</div>}
        {error && <div className="hand-error">{t("请求失败:")} {error}</div>}
        {!busy && !error && data && (
          <div className="adv-body">
            <section className="adv-section">
              <div className="adv-section-head">
                <h3>{t("面尾平均偏移")}</h3>
                <span className="adv-unit">ms</span>
              </div>
              {data.tailOffset.hasMean ? (
                <>
                  <table className="adv-table">
                    <thead>
                      <tr>
                        <th>{t("样本数")}</th>
                        <th>{t("平均偏移")}</th>
                        <th>{t("左手平均偏移")}</th>
                        <th>{t("右手平均偏移")}</th>
                      </tr>
                    </thead>
                    <tbody>
                      <tr>
                        <td>{data.tailOffset.count}</td>
                        <td>{fmtSigned3(data.tailOffset.meanMs)}</td>
                        <td>
                          {data.tailOffset.hasLeft
                            ? fmtSigned3(data.tailOffset.leftMeanMs)
                            : "-"}
                        </td>
                        <td>
                          {data.tailOffset.hasRight
                            ? fmtSigned3(data.tailOffset.rightMeanMs)
                            : "-"}
                        </td>
                      </tr>
                    </tbody>
                  </table>
                  <div className="adv-note">
                    {t("左手 {leftCount} 条 · 右手 {rightCount} 条", {
                      leftCount: data.tailOffset.leftCount,
                      rightCount: data.tailOffset.rightCount,
                    })}
                  </div>
                </>
              ) : (
                <>
                  <div className="adv-tail adv-tail-empty">
                    <span className="adv-tail-value">—</span>
                  </div>
                  <div className="adv-note">
                    {t("当前范围没有可用的 LN 尾偏移样本")}
                  </div>
                </>
              )}
            </section>
            <section className="adv-section">
              <div className="adv-section-head">
                <h3>{t("多押平均偏移")}</h3>
                <span className="adv-unit">ms</span>
              </div>
              {data.multiPress.length > 0 ? (
                <table className="adv-table">
                  <thead>
                    <tr>
                      <th>{t("押数")}</th>
                      <th>{t("样本数")}</th>
                      <th>{t("平均偏移")}</th>
                      <th>{t("左手平均偏移")}</th>
                      <th>{t("右手平均偏移")}</th>
                    </tr>
                  </thead>
                  <tbody>
                    {data.multiPress.map((row) => (
                      <tr key={row.pressCount}>
                        <td>{row.pressCount}</td>
                        <td>{row.chordCount}</td>
                        <td>{fmtSigned3(row.meanMs)}</td>
                        <td>{row.hasLeft ? fmtSigned3(row.leftMeanMs) : "-"}</td>
                        <td>{row.hasRight ? fmtSigned3(row.rightMeanMs) : "-"}</td>
                      </tr>
                    ))}
                  </tbody>
                </table>
              ) : (
                <div className="adv-note">
                  {t("当前范围没有符合押数门槛的多押样本")}
                </div>
              )}
            </section>
          </div>
        )}
      </div>
    </div>
  );
}
