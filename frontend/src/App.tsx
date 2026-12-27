import { useCallback, useEffect, useState } from "react";
import { api, ApiError } from "./api/client";
import { sessionStore, type SessionSnapshot } from "./app/sessionStore";
import { playerStore } from "./app/playerStore";
import type { RulesSwitchTarget, ScoreSourceMode } from "./models/types";
import Layout from "./components/Layout";
import FileLoader from "./components/FileLoader";
import ScoreBrowser from "./components/ScoreBrowser";
import HandAnalysisWindow, { type HandScope } from "./components/HandAnalysisWindow";
import AdvancedAnalysisWindow, {
  type AdvancedScope,
} from "./components/AdvancedAnalysisWindow";
import InputAnomalyPanel from "./components/InputAnomalyPanel";
import RecalcDialog, { type StableRules } from "./components/RecalcDialog";
import UpdateDialog from "./components/UpdateDialog";
import AnalysisSummary from "./components/AnalysisSummary";
import SegmentPanel from "./components/SegmentPanel";
import ReplayPreview from "./components/ReplayPreview";
import Timeline from "./components/Timeline";
import Transport from "./components/Transport";
import AudioSync from "./components/AudioSync";
import { setLanguage, useLanguage, useT } from "./i18n";

export default function App() {
  const t = useT();
  const language = useLanguage();
  const [snap, setSnap] = useState<SessionSnapshot>(sessionStore.get());
  const [error, setError] = useState<string | null>(null);
  const [loading, setLoading] = useState(false);
  // 数据源模式: stable (.osr / scores.db) | lazer (lazer 数据目录)
  // 持久化到 last_state.scoreSourceMode
  const [mode, setMode] = useState<ScoreSourceMode>("stable");
  // 跨模式重算确认窗的目标模式 (null = 未打开)
  const [recalcTarget, setRecalcTarget] = useState<ScoreSourceMode | null>(null);
  // stable 目标口径选择: 仅本次运行记住; 点“是”时更新, 重启回到 V1
  const [stableRulesMemory, setStableRulesMemory] = useState<StableRules>("v1");
  const [scoresDb, setScoresDb] = useState<
    (import("./models/types").ScoresLoadResult & { path: string }) | null
  >(null);
  const [browserOpen, setBrowserOpen] = useState(false);
  // 应用内更新弹窗与当前应用版本 (版本来自 /api/app/info)
  const [updateOpen, setUpdateOpen] = useState(false);
  const [appVersion, setAppVersion] = useState<string | null>(null);
  // 左右手分析小窗: null=关; {}=全局; {startMs,endMs}=选段 (两处入口共用一窗)
  const [handScope, setHandScope] = useState<HandScope | null>(null);
  // 进阶数据分析小窗 (同样两处入口共用一窗)
  const [advancedScope, setAdvancedScope] = useState<AdvancedScope | null>(null);
  // 异常输入检索浮层 + 阈值 (阈值属分析内热记忆: 新分析载入成功时重置 10)
  const [anomalyOpen, setAnomalyOpen] = useState(false);
  const [anomalyThreshold, setAnomalyThreshold] = useState(20);
  const [skinFolder, setSkinFolder] = useState<string | undefined>();
  const [debugLog, setDebugLog] = useState(false);
  const [resolvedPaths, setResolvedPaths] = useState<{
    replayPath: string;
    beatmapPath: string;
    audioPath?: string;
  } | null>(null);

  useEffect(() => sessionStore.subscribe(() => setSnap(sessionStore.get())), []);
  useEffect(() => {
    let cancelled = false;
    api
      .appInfo()
      .then((info) => {
        if (!cancelled) setAppVersion(info.version || null);
      })
      .catch(() => {});
    return () => {
      cancelled = true;
    };
  }, []);
  useEffect(() => {
    api
      .lastState()
      .then((s) => {
        if (s && typeof s.volume === "number")
          playerStore.setVolume(s.volume);
        if (s && typeof s.showInputJudges === "boolean")
          playerStore.setShowInputJudges(s.showInputJudges);
        if (s && typeof s.showOffsets === "boolean")
          playerStore.setShowOffsets(s.showOffsets);
        // 落速持久化 (Transport 修改时写入)
        if (s && typeof s.scrollSpeed === "number")
          playerStore.setScrollSpeed(s.scrollSpeed);
        if (s && typeof s.debugLog === "boolean")
          setDebugLog(s.debugLog);
        // 上次数据源模式: 从 config 恢复 (无记录时默认 stable);
        // 切换时 scoreSourceMode 持久化到 last_state (见 switchMode)。
        if (s && s.scoreSourceMode === "lazer") setMode("lazer");
        if (s && (s.language === "zh" || s.language === "en"))
          setLanguage(s.language);
      })
      .catch(() => {});
  }, []);

  // 右键菜单白名单: 输入控件放行原生菜单, 其余界面一律拦截
  useEffect(() => {
    const onContextMenu = (e: MouseEvent) => {
      const t = e.target;
      if (t instanceof Element && t.closest("input, textarea, select")) return;
      e.preventDefault();
    };
    document.addEventListener("contextmenu", onContextMenu);
    return () => document.removeEventListener("contextmenu", onContextMenu);
  }, []);

  // 快捷键 (0.1.4): 空格 = 播放/暂停。输入控件聚焦时不拦截 (右键白名单口径,
  // 另放行 contenteditable); 忽略长按自动重复; 无会话不动作。
  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if (e.code !== "Space" || e.repeat) return;
      const t = e.target;
      if (t instanceof Element &&
          t.closest("input, textarea, select, [contenteditable='true']")) {
        return;
      }
      e.preventDefault();
      if (sessionStore.get().sessionId) playerStore.toggle();
    };
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  }, []);

  // 快捷键 (0.1.4): 鼠标滚轮 = 调节播放进度。下滚=前进 / 上滚=后退,
  // 1 格 = ±0.125s, Shift = ±0.625s (0.1.5 调整)。左栏可滚动容器 (总结/选段/成绩库/弹窗) 保留原生滚动
  // 不劫持; 触控板连续小增量按 100 归一累加; 无会话不动作。
  useEffect(() => {
    let acc = 0;
    const onWheel = (e: WheelEvent) => {
      if (!sessionStore.get().sessionId) return;
      const t = e.target;
      if (!(t instanceof Element) || t.closest("input, textarea, select")) return;
      for (let el: Element | null = t; el; el = el.parentElement) {
        const ov = getComputedStyle(el).overflowY;
        if ((ov === "auto" || ov === "scroll") && el.scrollHeight > el.clientHeight) {
          return;
        }
      }
      e.preventDefault();
      const dy =
        e.deltaMode === 1 ? e.deltaY * 33 : e.deltaMode === 2 ? e.deltaY * 100 : e.deltaY;
      acc += dy;
      const notches = Math.trunc(Math.abs(acc) / 100);
      if (notches <= 0) return;
      const dir = acc > 0 ? 1 : -1; // 下滚 (deltaY>0) = 前进
      acc -= Math.sign(acc) * notches * 100;
      const st = playerStore.get();
      if (st.durationMs <= 0) return;
      // 每格 0.125s (0.1.5 调整: 原 1s → 0.25s → 0.125s); Shift 保持 5 倍 = 0.625s
      const step = (e.shiftKey ? 625 : 125) * notches;
      const nt = Math.min(st.durationMs, Math.max(0, st.previewTimeMs + dir * step));
      playerStore.seek(nt);
    };
    window.addEventListener("wheel", onWheel, { passive: false });
    return () => window.removeEventListener("wheel", onWheel);
  }, []);

  // 载入后的公共数据获取 (stable 手动/成绩库 与 lazer 成绩库共用):
  // metadata / summary / 双规则 hits / objects / frames → 各 store。
  const hydrateSession = useCallback(async (sessionId: string) => {
    const [replay, beatmap, summary, hits, hitsV2, objects, frames] =
      await Promise.all([
        api.replayMetadata(sessionId),
        api.beatmapMetadata(sessionId),
        api.summary(sessionId),
        api.hits(sessionId, -8640000000, 8640000000, 50000),
        api.hits(sessionId, -8640000000, 8640000000, 50000, "v2"),
        api.objects(sessionId, -8640000000, 8640000000),
        api.frames(sessionId, -8640000000, 8640000000, 400000),
      ]);
    const mods = replay.mods ?? 0;
    // DT (1<<6)/NC (1<<9) 1.5x, HT (1<<8) 0.75x; lazer 局 (特殊 mod 适配)
    // 用 summary 的实际 rate (尾块 speed_change 小数倍率, 如 DT 1.25×),
    // 音频同步与滚动速度不再被固定 1.5×/0.75× 失真。
    const summaryRate =
      typeof summary.rate === "number" && summary.rate > 0
        ? summary.rate
        : null;
    playerStore.setRate(
      summaryRate ?? (mods & 64 || mods & 512 ? 1.5 : mods & 256 ? 0.75 : 1),
    );
    // NC = 升调 (重采样 1:1 映射); DT/HT = 不升调 (WSOLA 拉伸, timeBase=rate)。
    // stable 看 mod 位 512, lazer 看尾块 acronym。AudioSync load 时消费。
    const lazerNc =
      summary.lazerMods?.some((m) => m.acronym === "NC") ?? false;
    playerStore.setNightcore(!!(mods & 512) || lazerNc);
    // 落速 = 纯用户偏好 (同音量语义, 2026-11-03 验收定案): 启动时从 last_state
    // 恢复一次, Transport 修改时写回; 会话载入不再用回放帧 Eff 重置滑条
    // (旧「载入时 Eff 初始化」行为废除 — 它覆盖用户记忆值, 表现为落速丢记忆)。

    playerStore.setDuration(
      Math.max(
        objects.objects.length
          ? objects.objects[objects.objects.length - 1].endTimeMs ??
              objects.objects[objects.objects.length - 1].startTimeMs
          : 0,
        frames.frames.length ? frames.frames[frames.frames.length - 1].timeMs : 0,
      ) + 2000,
    );
    playerStore.seek(0);
    playerStore.setSelection(null);
    sessionStore.set({
      sessionId,
      replay,
      beatmap,
      analysis: summary,
      events: hits.hits,
      eventsV2: hitsV2.hits,
      objects: objects.objects,
      frames: frames.frames,
      lastEventTimeMs: summary.lastEventTimeMs,
      // 会话级 EffectiveSpeed = replay 帧 y (stable mania 约定); 无 y (旧版/lazer 局)
      // → null, 渲染回退 UI speed。
      scrollSpeedEff:
        typeof replay.scrollSpeedEff === "number" && replay.scrollSpeedEff > 0
          ? replay.scrollSpeedEff
          : null,
    });
    // 新分析载入成功 (手动 / 成绩库 / lazer 三条路径都经此处): 关闭异常输入
    // 浮层并把阈值重置为默认 10。
    setAnomalyOpen(false);
    setAnomalyThreshold(20);
  }, []);

  const loadSession = useCallback(
    async (
      replayPath: string,
      beatmapPath: string,
      skinFolder?: string,
      audioPath?: string,
    ) => {
      setLoading(true);
      setError(null);
      try {
        const { sessionId } = await api.loadReplay(
          replayPath,
          beatmapPath,
          skinFolder,
          audioPath,
        );
        setResolvedPaths({ replayPath, beatmapPath, audioPath });
        await hydrateSession(sessionId);
        playerStore.setMusicUrl(audioPath ? api.audioUrl(sessionId) : null);
      } catch (e) {
        const msg =
          e instanceof ApiError
            ? `${e.code}: ${e.message}`
            : String(e);
        setError(msg);
        sessionStore.reset();
        playerStore.setRate(1);
        playerStore.setMusicUrl(null);
        setResolvedPaths(null);
      } finally {
        setLoading(false);
      }
    },
    [hydrateSession],
  );

  // lazer 成绩载入: /api/lazer/load-replay 直接给 sessionId, 之后取数同 stable。
  // 音频: 后端未显式声明无音频 (audioPath != null) 时按谱面命中尝试加载。
  const loadLazerSession = useCallback(
    async (file: string) => {
      const r = await api.lazerLoadReplay(file);
      // 与 stable 成绩库载入一致: 把解析出的回放/谱面/音乐路径回填输入面板
      setResolvedPaths({
        replayPath: r.replayPath,
        beatmapPath: r.beatmapPath,
        audioPath: r.audioPath ?? undefined,
      });
      await hydrateSession(r.sessionId);
      playerStore.setMusicUrl(
        r.audioPath === null ? null : api.audioUrl(r.sessionId),
      );
      if (skinFolder) {
        try {
          await api.skinsSelect(r.sessionId, skinFolder);
          playerStore.bumpSkin();
        } catch {
          // 皮肤可选: 失败不阻断分析
        }
      }
    },
    [hydrateSession, skinFolder],
  );

  // 真正执行模式切换的回退路径: 清空当前会话, 保留成绩库与皮肤路径;
  // 并把选择持久化到 last_state.scoreSourceMode。
  const applyModeSwitch = (m: ScoreSourceMode) => {
    setMode(m);
    setError(null);
    setBrowserOpen(false);
    setResolvedPaths(null);
    sessionStore.reset();
    playerStore.setRate(1);
    playerStore.setMusicUrl(null);
    playerStore.setSelection(null);
    playerStore.seek(0);
    api.saveLastState({ scoreSourceMode: m }).catch(() => {});
  };

  // 顶栏入口: 未载入回放时保持原有直接切换; 已载入时先询问是否按目标口径重算。
  const requestModeSwitch = (m: ScoreSourceMode) => {
    if (m === mode || loading) return;
    if (!snap.sessionId) {
      applyModeSwitch(m);
      return;
    }
    setRecalcTarget(m);
  };

  const cancelRecalc = useCallback(() => setRecalcTarget(null), []);

  // 总览 ACC 旁口径开关: 直接切换同一会话口径并重新 hydrate, 不弹确认窗;
  // 成功后状态按一次新分析处理, 失败保留当前口径并显示错误。
  const applyRulesSwitch = async (target: RulesSwitchTarget) => {
    const sid = snap.sessionId;
    if (!sid || loading) return;
    setLoading(true);
    setError(null);
    try {
      if (target.kind === "stable") {
        await api.setStableRules(sid, target.rules);
        setStableRulesMemory(target.rules);
      } else {
        await api.setLazerClassic(sid, target.classic);
      }
      await hydrateSession(sid);
      setHandScope(null);
      setAdvancedScope(null);
      setAnomalyOpen(false);
      setAnomalyThreshold(20);
      setBrowserOpen(false);
    } catch (e) {
      const msg = e instanceof ApiError ? `${e.code}: ${e.message}` : String(e);
      setError(msg);
    } finally {
      setLoading(false);
    }
  };

  // 弹窗选“否”/“仅切换模式”: 按现有回退逻辑切模式并清空当前分析。
  const fallbackFromRecalc = () => {
    if (!recalcTarget) return;
    const target = recalcTarget;
    setRecalcTarget(null);
    applyModeSwitch(target);
  };

  // 弹窗选“是”: 同一会话按目标引擎重算, 成功后再 hydrate 并切换顶栏模式。
  // 出错时留在原模式并保留当前分析 (不回退清空)。
  const confirmRecalc = async (stableRules: StableRules | undefined) => {
    const target = recalcTarget;
    const sid = snap.sessionId;
    if (!target || !sid) return;
    setRecalcTarget(null);
    if (target === "stable") setStableRulesMemory(stableRules ?? "v1");
    setLoading(true);
    setError(null);
    try {
      await api.recalculate(
        sid,
        target,
        target === "stable" ? (stableRules ?? "v1") : undefined,
      );
      await hydrateSession(sid);
      // 按一次新分析处理: 关闭左右手/进阶/异常输入浮层;
      // 会话/皮肤/音频/成绩库路径保留在同一 sessionId 上。
      setHandScope(null);
      setAdvancedScope(null);
      setAnomalyOpen(false);
      setAnomalyThreshold(20);
      setBrowserOpen(false);
      setMode(target);
      api.saveLastState({ scoreSourceMode: target }).catch(() => {});
    } catch (e) {
      const msg = e instanceof ApiError ? `${e.code}: ${e.message}` : String(e);
      setError(msg);
    } finally {
      setLoading(false);
    }
  };

  const applySkin = (folder: string | undefined) => {
    setSkinFolder(folder);
    if (snap.sessionId) {
      // 空串 = 卸载自定义皮肤, 切回内置默认渲染 (后端 skins/select 支持空串)
      api.skinsSelect(snap.sessionId, folder ?? "")
        .then(() => playerStore.bumpSkin())
        .catch((e) =>
          setError(e instanceof Error ? e.message : String(e)));
    }
  };

  const closeAnomalies = useCallback(() => setAnomalyOpen(false), []);
  const closeUpdate = useCallback(() => setUpdateOpen(false), []);

  const ready = snap.sessionId !== null;

  // 调试日志开关: 状态持久化到 last-state, 后端写 <exe 目录>/debug/debug.log
  const toggleDebugLog = (v: boolean) => {
    setDebugLog(v);
    api.saveLastState({ debugLog: v }).catch(() => {});
  };

  // 界面语言: 立即生效并持久化到 last_state (下次启动恢复)。
  const changeLanguage = (lang: "zh" | "en") => {
    setLanguage(lang);
    api.saveLastState({ language: lang }).catch(() => {});
  };

  return (
    <Layout title="osu!mania Replay Analyzer">
      <div className="topbar">
        <h1>osu!mania Replay Analyzer</h1>
        <div className="app-version-group">
          {appVersion && (
            <span className="app-version" title={t("当前应用版本")}>
              v{appVersion}
            </span>
          )}
          <button
            type="button"
            className="btn update-check-btn"
            onClick={() => setUpdateOpen(true)}
          >
            {t("检查更新")}
          </button>
        </div>
        <div className="spacer" />
        <div className="mode-switch lang-switch" role="group" aria-label={t("语言")}>
          <button
            type="button"
            className={"mode-btn" + (language === "zh" ? " active" : "")}
            onClick={() => changeLanguage("zh")}
          >
            中文
          </button>
          <button
            type="button"
            className={"mode-btn" + (language === "en" ? " active" : "")}
            onClick={() => changeLanguage("en")}
          >
            English
          </button>
        </div>
        <label
          style={{ display: "flex", alignItems: "center", gap: 6, fontSize: 13, cursor: "pointer" }}
          title={t("开启后在 exe 同级 debug/debug.log 记录会话/错误/SR 计算等诊断日志")}
        >
          <input type="checkbox" checked={debugLog} onChange={(e) => toggleDebugLog(e.target.checked)} />
          {t("输出调试日志")}
        </label>
        <div className="mode-switch" role="group" aria-label={t("数据源模式")}>
          <button
            className={"mode-btn" + (mode === "stable" ? " active" : "")}
            disabled={loading}
            title={t("stable 数据通道 (.osr 回放 / scores.db 成绩库)")}
            onClick={() => requestModeSwitch("stable")}
          >
            stable
          </button>
          <button
            className={"mode-btn" + (mode === "lazer" ? " active" : "")}
            disabled={loading}
            title={t("lazer 数据通道 (lazer 数据目录成绩库)")}
            onClick={() => requestModeSwitch("lazer")}
          >
            lazer
          </button>
        </div>
      </div>
      <div className="main">
        <div className="left-panel">
          <FileLoader
            mode={mode}
            onLoad={loadSession}
            loading={loading}
            onScoresLoaded={(path, result) => setScoresDb({ ...result, path })}
            onScoresDatar={() => undefined}
            onScoresSongs={() => undefined}
            onOpenBrowser={() => setBrowserOpen(true)}
            browserReady={!!scoresDb}
            onSkinFolder={applySkin}
            resolvedPaths={resolvedPaths}
            anomalyEnabled={ready}
            onOpenAnomalies={() => setAnomalyOpen(true)}
          />
          <ScoreBrowser
          open={browserOpen}
          mode={mode}
          onClose={() => setBrowserOpen(false)}
          loading={loading}
          onPlay={(rowKey) => {
            setBrowserOpen(false);
            void (async () => {
              setLoading(true);
              setError(null);
              try {
                if (mode === "lazer") {
                  await loadLazerSession(rowKey);
                } else {
                  const r = await api.scoresLoadReplay(rowKey, skinFolder);
                  await loadSession(
                    r.replayPath,
                    r.beatmapPath,
                    skinFolder,
                    r.audioPath || undefined,
                  );
                }
              } catch (e) {
                setError(e instanceof Error ? e.message : String(e));
              } finally {
                setLoading(false);
              }
            })();
          }}
        />
          <HandAnalysisWindow scope={handScope} onClose={() => setHandScope(null)} />
          <AdvancedAnalysisWindow
            scope={advancedScope}
            onClose={() => setAdvancedScope(null)}
          />
          {error && <div className="error-banner">{error}</div>}
          {!ready && !error && (
            <div className="empty-hint">
              {mode === "lazer"
                ? t("绑定 lazer 数据目录后，从成绩库载入 lazer 成绩开始分析")
                : t("选择 .osr 回放与对应 .osu 谱面开始分析")}
            </div>
          )}
          {ready && (
            <>
              <AnalysisSummary
                onOpenHandAnalysis={() => setHandScope({})}
                onOpenAdvancedAnalysis={() => setAdvancedScope({})}
                onRequestRulesSwitch={(target) => void applyRulesSwitch(target)}
                rulesBusy={loading}
              />
              <SegmentPanel
                onOpenHandAnalysis={(range) => setHandScope(range)}
                onOpenAdvancedAnalysis={(range) => setAdvancedScope(range)}
              />
            </>
          )}
        </div>
        <div className="right-panel">
          {ready && (
            <>
              <AudioSync />
              <Timeline />
              <ReplayPreview brickDefault={!skinFolder} />
              <Transport />
            </>
          )}
        </div>
      </div>
      <InputAnomalyPanel
        open={anomalyOpen}
        threshold={anomalyThreshold}
        onThresholdChange={setAnomalyThreshold}
        onClose={closeAnomalies}
      />
      {updateOpen && <UpdateDialog onClose={closeUpdate} />}
      {recalcTarget && (
        <RecalcDialog
          target={recalcTarget}
          support={snap.analysis?.recalcSupport?.[recalcTarget]}
          initialStableRules={stableRulesMemory}
          showStableNotice={
            recalcTarget === "stable" && snap.analysis?.sourceMode === "lazer"
          }
          onCancel={cancelRecalc}
          onFallback={fallbackFromRecalc}
          onConfirm={(rules) => void confirmRecalc(rules)}
        />
      )}
    </Layout>
  );
}
