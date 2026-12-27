import { useEffect, useSyncExternalStore, useState } from "react";
import { api } from "../api/client";
import { sessionStore } from "../app/sessionStore";
import { playerStore } from "../app/playerStore";
import { fmtMs, fmtTime, fmtAcc, countsRow } from "./AnalysisSummary";
import type { SegmentResult } from "../models/types";
import { useT } from "../i18n";

interface Props {
  // 打开选段范围的左右手分析小窗 (携带当前选段, 窗内按当前选段重新请求)
  onOpenHandAnalysis: (range: { startMs: number; endMs: number }) => void;
  // 打开选段范围的进阶数据分析小窗 (同条件: 先有选段分析结果)
  onOpenAdvancedAnalysis: (range: { startMs: number; endMs: number }) => void;
}

export default function SegmentPanel({
  onOpenHandAnalysis,
  onOpenAdvancedAnalysis,
}: Props) {
  const t = useT();
  const snap = useSyncExternalStore(sessionStore.subscribe, sessionStore.get);
  const player = useSyncExternalStore(playerStore.subscribe, playerStore.get);
  const [seg, setSeg] = useState<SegmentResult | null>(null);
  const [busy, setBusy] = useState(false);
  const sid = snap.sessionId;
  const sel = player.selection;
  const isLazer = snap.analysis?.scoreSource === "lazer";

  // 新分析载入或跨模式重算后, 旧的选段结果不再对应当前口径, 清掉。
  useEffect(() => {
    setSeg(null);
  }, [snap.sessionId, snap.analysis]);

  const analyze = async () => {
    if (!sid || !sel) return;
    setBusy(true);
    try {
      setSeg(await api.segment(sid, sel.startMs, sel.endMs));
    } finally {
      setBusy(false);
    }
  };

  return (
    <div className="panel">
      <h2>{t("选段分析")}</h2>
      <div className="seg-hint">
        {sel ? (
          <span className="range">
            {fmtTime(sel.startMs)} – {fmtTime(sel.endMs)}
          </span>
        ) : (
          <span className="range">{t("在时间轴上右键拖动选择一个区间")}</span>
        )}
      </div>
      <div className="seg-row">
        <button className="btn" disabled={busy || !sid || !sel} onClick={analyze}>
          {t("分析选中区间")}
        </button>
        <button
          className="btn"
          disabled={!seg || !sid || !sel}
          onClick={() =>
            sel && onOpenHandAnalysis({ startMs: sel.startMs, endMs: sel.endMs })
          }
          title={
            seg
              ? t("按当前选段请求左右手判定分布")
              : t("先点「分析选中区间」, 有选段结果后才可用")
          }
        >
          {t("左右手分析")}
        </button>
        <button
          className="btn"
          disabled={!seg || !sid || !sel}
          onClick={() =>
            sel &&
            onOpenAdvancedAnalysis({ startMs: sel.startMs, endMs: sel.endMs })
          }
          title={
            seg
              ? t("按当前选段查看进阶数据分析")
              : t("先点「分析选中区间」, 有选段结果后才可用")
          }
        >
          {t("进阶数据分析")}
        </button>
      </div>
      {seg && (
        <table className="hits" style={{ marginTop: 8 }}>
          <tbody>{countsRow(seg.counts, isLazer)}</tbody>
        </table>
      )}
      {seg && (
        <div className="stat-grid" style={{ marginTop: 8 }}>
          <div className="stat">
            <div className="label">
              {isLazer ? t("Accuracy (lazer 重建)") : "Accuracy"}
            </div>
            <div className="value" style={{ fontSize: 14 }}>
              {fmtAcc(
                isLazer || (snap.analysis?.rulesProfile ?? "v1") === "v2"
                  ? seg.accuracyScoreV2
                  : seg.accuracyScoreV1,
              )}
            </div>
          </div>
          <div className="stat">
            <div className="label">Stable SR</div>
            <div className="value" style={{ fontSize: 14 }}>
              {seg.officialSr != null && seg.officialSr >= 0 ? seg.officialSr.toFixed(2) : t("无法计算")}
            </div>
          </div>
          <div className="stat">
            <div className="label">Sunny SR</div>
            <div className="value" style={{ fontSize: 14 }}>
              {seg.srrSr != null && seg.srrSr >= 0 ? seg.srrSr.toFixed(2) : t("无法计算")}
            </div>
          </div>
          <div className="stat">
            <div className="label">{t("平均偏移")}</div>
            <div className="value">{fmtMs(seg.offsets.mean)} ms</div>
          </div>
          <div className="stat">
            <div className="label">{t("打早平均 ({count})", { count: seg.offsets.early })}</div>
            <div className="value">
              {seg.offsets.early > 0 ? fmtMs(seg.offsets.earlyMean) : "-"} ms
            </div>
          </div>
          <div className="stat">
            <div className="label">{t("打晚平均 ({count})", { count: seg.offsets.late })}</div>
            <div className="value">
              {seg.offsets.late > 0 ? fmtMs(seg.offsets.lateMean) : "-"} ms
            </div>
          </div>
        </div>
      )}
      {seg && isLazer && (
        <div style={{ color: "var(--text-dim)", fontSize: 12, marginTop: 4 }}>
          {t("选段 ACC 为 lazer 判定 profile 重建 (305 权重) · LN 尾档存在 .osr 写盘取整噪声 (±0.5ms 内原则上不可复现，残差 ~0.01-0.05pp 级)")}
        </div>
      )}
    </div>
  );
}
