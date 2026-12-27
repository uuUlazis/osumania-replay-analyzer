import { useCallback, useEffect, useRef, useState } from "react";
import { api, ApiError } from "../api/client";
import { useT } from "../i18n";
import type { UpdateInfo } from "../models/types";

interface Props {
  onClose: () => void;
}

const RELEASES_URL =
  "https://github.com/uuUlazis/osumania-replay-analyzer/releases";

type Phase =
  | { kind: "checking" }
  | { kind: "latest"; info: UpdateInfo }
  | { kind: "available"; info: UpdateInfo; confirm: boolean }
  | { kind: "preparing"; info: UpdateInfo }
  | { kind: "restarting"; info: UpdateInfo }
  | { kind: "error"; code: string | null; releaseUrl: string | null };

function formatSize(bytes: number): string {
  if (!Number.isFinite(bytes) || bytes <= 0) return "";
  if (bytes >= 1024 * 1024) return `${(bytes / (1024 * 1024)).toFixed(2)} MB`;
  return `${Math.max(1, Math.round(bytes / 1024))} KB`;
}

function safeReleaseUrl(url: string | null): string {
  return url && url.startsWith(RELEASES_URL) ? url : RELEASES_URL;
}

function errorMessage(code: string | null, t: ReturnType<typeof useT>): string {
  switch (code) {
    case "UPDATE_CHECK_FAILED":
      return t("检查更新失败，请检查网络连接或稍后重试");
    case "UPDATE_RATE_LIMITED":
      return t("GitHub 接口请求过于频繁，请稍后再试或前往 Releases 页面下载");
    case "UPDATE_CHANGED":
      return t("发现新的版本信息，请重新检查更新");
    case "UPDATE_NO_PERMISSION":
      return t("安装目录不可写，无法自动更新，请前往下载页手动更新");
    case "UPDATE_OTHER_INSTANCE":
      return t("检测到其他正在运行的应用实例，请先关闭后重试");
    case "UPDATE_MISSING_ASSET":
      return t("未找到可用的更新包，请前往 Releases 页面下载");
    case "UPDATE_DOWNLOAD_FAILED":
      return t("下载更新失败，请检查网络后重试");
    case "UPDATE_HASH_MISMATCH":
      return t("更新包校验失败，已取消本次更新");
    case "UPDATE_EXTRACT_FAILED":
      return t("更新包解压失败，已取消本次更新");
    case "UPDATE_INVALID_PACKAGE":
      return t("更新包内容无效，已取消本次更新");
    case "UPDATE_STAGING_MISSING":
      return t("未找到已准备好的更新文件，请重试");
    case "UPDATE_STAGING_MISMATCH":
      return t("已准备好的更新版本不匹配，请重试");
    case "UPDATE_APPLY_FAILED":
      return t("启动更新失败，请重试或前往 Releases 页面下载");
    default:
      return t("更新失败，请稍后重试或前往 Releases 页面下载");
  }
}

// 应用内更新弹窗 (仅用户手动检查; 检查/下载/替换均由后端完成)。
// 打开时立即检查; 下载与重启阶段禁止 Esc / 背景关闭, 防止替换中途中断。
export default function UpdateDialog({ onClose }: Props) {
  const t = useT();
  const [phase, setPhase] = useState<Phase>({ kind: "checking" });
  const seqRef = useRef(0);
  const actionRef = useRef(false);

  const runCheck = useCallback(async () => {
    const seq = ++seqRef.current;
    setPhase({ kind: "checking" });
    try {
      const info = await api.updateCheck();
      if (seq !== seqRef.current) return;
      if (info.hasUpdate) setPhase({ kind: "available", info, confirm: false });
      else setPhase({ kind: "latest", info });
    } catch (e) {
      if (seq !== seqRef.current) return;
      setPhase({
        kind: "error",
        code: e instanceof ApiError ? e.code : null,
        releaseUrl: null,
      });
    }
  }, []);

  useEffect(() => {
    void runCheck();
    return () => {
      // 卸载后忽略仍在途的检查结果
      seqRef.current++;
    };
  }, [runCheck]);

  const locked = phase.kind === "preparing" || phase.kind === "restarting";
  const requestClose = useCallback(() => {
    if (!locked) onClose();
  }, [locked, onClose]);

  useEffect(() => {
    const onKey = (e: KeyboardEvent) => {
      if (e.key === "Escape" && !locked) onClose();
    };
    window.addEventListener("keydown", onKey);
    return () => window.removeEventListener("keydown", onKey);
  }, [locked, onClose]);

  const openRelease = useCallback((url: string | null) => {
    void api.openRelease(safeReleaseUrl(url)).catch(() => {});
  }, []);

  const startUpdate = useCallback(async (info: UpdateInfo) => {
    if (actionRef.current) return;
    actionRef.current = true;
    setPhase({ kind: "preparing", info });
    try {
      await api.updatePrepare(info.latestVersion);
    } catch (e) {
      actionRef.current = false;
      setPhase({
        kind: "error",
        code: e instanceof ApiError ? e.code : null,
        releaseUrl: info.releaseUrl,
      });
      return;
    }
    setPhase({ kind: "restarting", info });
    try {
      await api.updateApply(info.latestVersion);
    } catch (e) {
      // 后端启动更新 helper 后会退出进程, 响应可能因此中断;
      // 只要不是后端返回的标准 API 错误, 就视为已在重启。
      if (e instanceof ApiError && e.code !== "EMPTY_RESPONSE") {
        actionRef.current = false;
        setPhase({
          kind: "error",
          code: e.code,
          releaseUrl: info.releaseUrl,
        });
      }
    }
  }, []);

  return (
    <div
      className="score-modal-backdrop recalc-backdrop"
      onMouseDown={(e) => {
        if (e.target === e.currentTarget) requestClose();
      }}
    >
      <div
        className="score-modal recalc-modal update-modal"
        role="dialog"
        aria-modal="true"
        aria-labelledby="update-dialog-title"
        onMouseDown={(e) => e.stopPropagation()}
      >
        <div className="score-modal-head">
          <h2 id="update-dialog-title">{t("检查更新")}</h2>
          <button
            type="button"
            className="recalc-close"
            onClick={requestClose}
            disabled={locked}
            aria-label={t("关闭")}
            title={t("关闭 (Esc)")}
          >
            ×
          </button>
        </div>

        {phase.kind === "checking" && (
          <div className="update-progress">{t("正在检查更新…")}</div>
        )}

        {phase.kind === "latest" && (
          <>
            <div className="update-lead">{t("当前已是最新版本")}</div>
            <div className="update-meta">
              {t("当前版本 v{version}", { version: phase.info.currentVersion })}
            </div>
            <div className="recalc-actions">
              <span className="spacer" />
              <button
                type="button"
                className="btn primary"
                onClick={requestClose}
                autoFocus
              >
                {t("关闭")}
              </button>
            </div>
          </>
        )}

        {phase.kind === "available" && !phase.confirm && (
          <>
            <div className="update-lead">
              {t("发现新版本 v{version}", {
                version: phase.info.latestVersion,
              })}
            </div>
            <div className="update-meta">
              <span>
                {t("当前版本 v{version}", {
                  version: phase.info.currentVersion,
                })}
              </span>
              {phase.info.asset && phase.info.asset.size > 0 && (
                <span>
                  {t("更新包大小: {size}", {
                    size: formatSize(phase.info.asset.size),
                  })}
                </span>
              )}
            </div>
            <div className="update-notes-label">{t("更新说明")}</div>
            <div className="update-notes">
              {phase.info.releaseNotes.trim()
                ? phase.info.releaseNotes
                : t("暂无更新说明")}
            </div>
            {!phase.info.canInstall && (
              <div className="update-note">
                {t("此版本暂不支持应用内更新，请前往 Releases 页面手动下载。")}
              </div>
            )}
            <div className="recalc-actions">
              <button type="button" className="btn" onClick={requestClose}>
                {t("关闭")}
              </button>
              <span className="spacer" />
              <button
                type="button"
                className="btn"
                onClick={() => openRelease(phase.info.releaseUrl)}
              >
                {t("前往下载")}
              </button>
              {phase.info.canInstall && (
                <button
                  type="button"
                  className="btn primary"
                  autoFocus
                  onClick={() =>
                    setPhase({
                      kind: "available",
                      info: phase.info,
                      confirm: true,
                    })
                  }
                >
                  {t("立即更新")}
                </button>
              )}
            </div>
          </>
        )}

        {phase.kind === "available" && phase.confirm && (
          <>
            <div className="update-lead">
              {t("确认更新到 v{version}", {
                version: phase.info.latestVersion,
              })}
            </div>
            <div className="recalc-question">
              {t("更新将关闭当前分析并重启应用；设置、成绩库绑定与皮肤路径会保留。")}
            </div>
            <div className="recalc-actions">
              <button
                type="button"
                className="btn"
                autoFocus
                onClick={() =>
                  setPhase({
                    kind: "available",
                    info: phase.info,
                    confirm: false,
                  })
                }
              >
                {t("取消")}
              </button>
              <span className="spacer" />
              <button
                type="button"
                className="btn primary"
                onClick={() => void startUpdate(phase.info)}
              >
                {t("确认并重启更新")}
              </button>
            </div>
          </>
        )}

        {phase.kind === "preparing" && (
          <>
            <div className="update-progress">{t("正在下载并校验更新…")}</div>
            <div className="recalc-note">{t("请勿关闭应用。")}</div>
          </>
        )}

        {phase.kind === "restarting" && (
          <div className="update-progress">{t("正在重启应用…")}</div>
        )}

        {phase.kind === "error" && (
          <>
            <div className="update-error">
              {errorMessage(phase.code, t)}
            </div>
            <div className="recalc-actions">
              <button type="button" className="btn" onClick={requestClose}>
                {t("关闭")}
              </button>
              <span className="spacer" />
              <button
                type="button"
                className="btn"
                onClick={() => openRelease(phase.releaseUrl)}
              >
                {t("前往下载")}
              </button>
              <button
                type="button"
                className="btn primary"
                onClick={() => void runCheck()}
                autoFocus
              >
                {t("重试")}
              </button>
            </div>
          </>
        )}
      </div>
    </div>
  );
}