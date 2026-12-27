// 输入异常检索浮层: 页内可拖动、非模态 (无 backdrop, 可同时操作主界面)。
// 位置与阈值属「分析内热记忆」: 位置存模块级 savedPos (关闭再打开保留),
// 阈值由 App 持有 (新分析载入成功时 App 重置为默认 20)。
import { useCallback, useEffect, useRef, useState, useSyncExternalStore } from "react";
import type { PointerEvent as RPointerEvent } from "react";
import { api } from "../api/client";
import { sessionStore } from "../app/sessionStore";
import { playerStore } from "../app/playerStore";
import type { InputAnomalyResponse, InputAnomalyRow } from "../models/types";
import { useT, t as translate } from "../i18n";

interface Props {
  open: boolean;
  threshold: number;
  onThresholdChange: (v: number) => void;
  onClose: () => void;
}

// 固定行高 (虚拟渲染切片单位) + 列表可视高度
const ROW_H = 26;
const LIST_H = ROW_H * 11;
const OVERSCAN = 6;

// 关闭再打开保留的位置 (分析内热记忆, 不落盘)
let savedPos: { x: number; y: number } | null = null;

function clampThreshold(raw: string, fallback: number): number {
  const t = raw.trim();
  if (t === "") return fallback;
  const n = Number(t);
  if (!Number.isFinite(n)) return fallback;
  return Math.min(100, Math.max(0, Math.round(n)));
}

// 局部毫秒级时间格式 m:ss.mmm (毫秒精度; 不改 AnalysisSummary 的 fmtTime 口径)
export function fmtClockMs(ms: number): string {
  const neg = ms < 0;
  const v = Math.abs(Math.round(ms));
  const m = Math.floor(v / 60000);
  const s = Math.floor((v % 60000) / 1000);
  const msec = v % 1000;
  return (
    (neg ? "-" : "") +
    m +
    ":" +
    String(s).padStart(2, "0") +
    "." +
    String(msec).padStart(3, "0")
  );
}

// 有符号间隔 (ms): 正数显式补 +, 负数保留 -
function fmtSignedMs(ms: number): string {
  return (ms > 0 ? "+" : "") + String(ms);
}

function typeLabel(t: InputAnomalyRow["type"]): string {
  if (t === "rewind") return translate("时间回退");
  return t === "disconnect" ? translate("断触") : translate("连击");
}

function defaultPos(): { x: number; y: number } {
  const x = Math.max(0, Math.round((window.innerWidth - 480) / 2));
  const y = Math.max(0, Math.round(window.innerHeight * 0.12));
  return { x, y };
}

export default function InputAnomalyPanel({
  open,
  threshold,
  onThresholdChange,
  onClose,
}: Props) {
  const t = useT();
  const snap = useSyncExternalStore(sessionStore.subscribe, sessionStore.get);
  const sid = snap.sessionId;
  const frameCount = snap.frames.length;

  const [thrText, setThrText] = useState(String(threshold));
  const [data, setData] = useState<InputAnomalyResponse | null>(null);
  const [searchedThreshold, setSearchedThreshold] = useState<number | null>(null);
  const [busy, setBusy] = useState(false);
  const [error, setError] = useState<string | null>(null);
  const [activeIdx, setActiveIdx] = useState<number | null>(null);
  const [scrollTop, setScrollTop] = useState(0);
  const [pos, setPos] = useState<{ x: number; y: number }>(
    () => savedPos ?? defaultPos(),
  );

  const panelRef = useRef<HTMLDivElement | null>(null);
  const dragRef = useRef<{ dx: number; dy: number } | null>(null);
  const reqRef = useRef(0);

  // 输入框跟随 App 持有的阈值 (新分析载入时被重置为默认 20)
  useEffect(() => {
    setThrText(String(threshold));
  }, [threshold]);

  // 会话变化: 旧结果作废 (invalidate 在飞请求), 列表回到顶部
  useEffect(() => {
    reqRef.current += 1;
    setData(null);
    setSearchedThreshold(null);
    setError(null);
    setActiveIdx(null);
    setScrollTop(0);
    setBusy(false);
    // 位置属「本次分析内热记忆」: 换分析/换谱时回到默认位置 (同一次分析内
    // 关闭再打开仍保留用户拖到的位置, 见 savedPos)。
    savedPos = null;
    setPos(defaultPos());
  }, [sid]);

  const clampPos = useCallback((x: number, y: number) => {
    const el = panelRef.current;
    const w = el?.offsetWidth || 480;
    const h = el?.offsetHeight || 420;
    const maxX = Math.max(0, window.innerWidth - w);
    const maxY = Math.max(0, window.innerHeight - h);
    return {
      x: Math.min(maxX, Math.max(0, x)),
      y: Math.min(maxY, Math.max(0, y)),
    };
  }, []);

  // 打开时把记忆位置夹紧在窗口内; 窗口尺寸变化时重新夹紧
  useEffect(() => {
    if (!open) return;
    const reclamp = () => {
      setPos((p) => {
        const n = clampPos(p.x, p.y);
        savedPos = n;
        return n;
      });
    };
    reclamp();
    window.addEventListener("resize", reclamp);
    return () => window.removeEventListener("resize", reclamp);
  }, [open, clampPos]);

  // 位置记忆 (关闭时组件卸载, 模块级变量保留最后位置)
  useEffect(() => {
    savedPos = pos;
  }, [pos]);

  // Esc 关闭; DOM 中存在模态 backdrop (成绩库/左右手窗) 时不响应, 让模态优先
  useEffect(() => {
    if (!open) return;
    const onKey = (e: KeyboardEvent) => {
      if (e.key !== "Escape") return;
      if (document.querySelector(".score-modal-backdrop")) return;
      onClose();
    };
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  }, [open, onClose]);

  if (!open) return null;

  const rows = data?.rows ?? [];
  const total = data?.total ?? rows.length;
  const rapidCount =
    data?.counts?.rapid ?? rows.filter((r) => r.type === "rapid").length;
  const disconnectCount =
    data?.counts?.disconnect ??
    rows.filter((r) => r.type === "disconnect").length;
  const rewindCount =
    data?.counts?.rewind ?? rows.filter((r) => r.type === "rewind").length;

  // 简单虚拟渲染: 只渲染可视切片 (+ 上下 overscan), 不一次铺满上千行 DOM
  const start = Math.max(0, Math.floor(scrollTop / ROW_H) - OVERSCAN);
  const end = Math.min(total, Math.ceil((scrollTop + LIST_H) / ROW_H) + OVERSCAN);
  const sliceRows = rows.slice(start, end);

  const commitThreshold = (): number => {
    const v = clampThreshold(thrText, threshold);
    setThrText(String(v));
    if (v !== threshold) onThresholdChange(v);
    return v;
  };

  // 输入时即同步合法阈值 (0..100 整数), 让「阈值已修改」提示立即出现;
  // 非法/半成品输入先留在输入框里, 失焦或点「检索」时再夹紧归一。
  const onThrInput = (raw: string) => {
    setThrText(raw);
    const n = Number(raw.trim());
    if (raw.trim() === "" || !Number.isInteger(n) || n < 0 || n > 100) return;
    if (n !== threshold) onThresholdChange(n);
  };

  const runSearch = async () => {
    if (!sid || busy) return;
    const target = commitThreshold();
    const rid = ++reqRef.current;
    setBusy(true);
    setError(null);
    try {
      const d = await api.inputAnomalies(sid, target);
      if (reqRef.current !== rid) return;
      setData(d);
      setSearchedThreshold(target);
      setActiveIdx(null);
      setScrollTop(0);
    } catch (e) {
      if (reqRef.current !== rid) return;
      setData(null);
      setSearchedThreshold(target);
      setError(e instanceof Error ? e.message : String(e));
    } finally {
      if (reqRef.current === rid) setBusy(false);
    }
  };

  // 点行: 只改播放位置/播放状态/判定叠加开关 + 行高亮; 不动选段等其他状态
  const jumpTo = (row: InputAnomalyRow, idx: number) => {
    playerStore.seek(row.firstEventMs);
    playerStore.pause();
    playerStore.setShowInputJudges(true);
    setActiveIdx(idx);
  };

  const onTitlePointerDown = (e: RPointerEvent<HTMLDivElement>) => {
    if (e.button !== 0) return;
    if ((e.target as HTMLElement).closest("button")) return;
    dragRef.current = { dx: e.clientX - pos.x, dy: e.clientY - pos.y };
    e.currentTarget.setPointerCapture(e.pointerId);
  };
  const onTitlePointerMove = (e: RPointerEvent<HTMLDivElement>) => {
    const d = dragRef.current;
    if (!d) return;
    setPos(clampPos(e.clientX - d.dx, e.clientY - d.dy));
  };
  const endDrag = (e: RPointerEvent<HTMLDivElement>) => {
    if (!dragRef.current) return;
    dragRef.current = null;
    try {
      e.currentTarget.releasePointerCapture(e.pointerId);
    } catch {
      // 指针已释放
    }
  };

  const stale =
    data !== null && searchedThreshold !== null && searchedThreshold !== threshold;
  const canSearch = !!sid && frameCount > 0 && !busy;

  return (
    <div
      className="ia-panel"
      ref={panelRef}
      style={{ left: pos.x, top: pos.y }}
      role="dialog"
      aria-label={t("异常输入")}
    >
      <div
        className="ia-title"
        onPointerDown={onTitlePointerDown}
        onPointerMove={onTitlePointerMove}
        onPointerUp={endDrag}
        onPointerCancel={endDrag}
        onLostPointerCapture={() => {
          dragRef.current = null;
        }}
        title={t("拖动标题栏移动 (限制在窗口内)")}
      >
        <h2>{t("异常输入")}</h2>
        <span className="ia-sub">{t("单列内输入过密 / 时间回退")}</span>
        <button className="btn ia-close" onClick={onClose} title={t("关闭 (Esc)")}>
          ✕
        </button>
      </div>
      <div className="ia-controls">
        <label className="ia-label" htmlFor="ia-threshold">
          {t("阈值")}
        </label>
        <input
          id="ia-threshold"
          className="ia-threshold"
          type="number"
          min={0}
          max={100}
          step={1}
          value={thrText}
          onChange={(e) => onThrInput(e.target.value)}
          onBlur={() => {
            commitThreshold();
          }}
          onKeyDown={(e) => {
            if (e.key === "Enter") commitThreshold();
          }}
          title={t("相邻两次输入事件间隔 ≤ 阈值 (ms); 同种事件=连击, 异种事件=断触; 整数 0..100")}
        />
        <span className="ia-unit">ms</span>
        <button
          className="btn primary"
          disabled={!canSearch}
          onClick={() => void runSearch()}
          title={
            !sid
              ? t("需要先载入分析")
              : frameCount === 0
                ? t("当前会话无回放帧数据")
                : t("按当前阈值检索 (改阈值后需重新检索)")
          }
        >
          {busy ? t("检索中…") : t("检索")}
        </button>
      </div>
      {stale ? (
        <div className="ia-warn">{t("阈值已修改，请重新检索")}</div>
      ) : null}
      {sid === null ? (
        <div className="ia-note">{t("无会话：请先载入分析")}</div>
      ) : frameCount === 0 ? (
        <div className="ia-note">{t("无回放帧数据，无法检索输入异常")}</div>
      ) : error ? (
        <div className="ia-error">{t("检索失败: {error}", { error })}</div>
      ) : data === null ? (
        <div className="ia-note">{busy ? t("检索中…") : t("点击「检索」开始")}</div>
      ) : (
        <>
          <div className="ia-stat">
            {t("共 {total} 条（连击 {rapid} · 断触 {disconnect} · 时间回退 {rewind}）", {
              total,
              rapid: rapidCount,
              disconnect: disconnectCount,
              rewind: rewindCount,
            })}
          </div>
          {total === 0 ? (
            <div className="ia-note">{t("未发现异常（≤ {threshold} ms）", { threshold: data.threshold })}</div>
          ) : (
            <>
              <div className="ia-row ia-head">
                <span>{t("列")}</span>
                <span>{t("间隔")}</span>
                <span>{t("第一次事件")}</span>
                <span>{t("类型")}</span>
              </div>
              <div
                className="ia-list"
                style={{ height: LIST_H }}
                onScroll={(e) => setScrollTop(e.currentTarget.scrollTop)}
              >
                <div className="ia-list-inner" style={{ height: total * ROW_H }}>
                  <div style={{ transform: `translateY(${start * ROW_H}px)` }}>
                    {sliceRows.map((row, i) => {
                      const idx = start + i;
                      return (
                        <div
                          key={idx}
                          className={
                            "ia-row" + (activeIdx === idx ? " active" : "")
                          }
                          style={{ height: ROW_H }}
                          onClick={() => jumpTo(row, idx)}
                          title={
                            t("跳转到 {time} 并暂停预览", {
                              time: fmtClockMs(row.firstEventMs),
                            })
                          }
                        >
                          <span className="ia-col">{t("列 {n}", { n: row.column + 1 })}</span>
                          <span
                            className={
                              "ia-int" + (row.intervalMs < 0 ? " neg" : "")
                            }
                          >
                            {fmtSignedMs(row.intervalMs)}
                          </span>
                          <span className="ia-time">
                            {fmtClockMs(row.firstEventMs)}
                          </span>
                          <span className={"ia-type " + row.type}>
                            {typeLabel(row.type)}
                          </span>
                        </div>
                      );
                    })}
                  </div>
                </div>
              </div>
            </>
          )}
        </>
      )}
    </div>
  );
}
