// Mod 列表格式化 (总览与成绩库共用):
// - stable: legacy 位 → acronym 串 (键数位在前), 无 mod = "-"
// - lazer: acronym + 非默认 settings, 小数倍率如 "DT(1.25×)", 无 mod = "-"
import type { LazerMod } from "../models/types";
import { KEY_MOD_NAMES, MOD_NAMES } from "../models/types";

export function modsText(mods: number): string {
  // DTNC 归一: stable 对 NC 局同时写 DT+NC 两位, osu 语义为 NC (变速不变调,
  // 优先于 DT) — 显示与 mod= 搜索一致重定向为 NC
  if (mods & 512) mods &= ~64;
  const parts: string[] = [];
  for (const [bit, name] of KEY_MOD_NAMES)
    if (mods & bit) { parts.push(name); mods &= ~bit; }
  for (const [bit, name] of MOD_NAMES) if (mods & bit) parts.push(name);
  return parts.length ? parts.join(" ") : "-";
}

// rate 类 mod 的默认速度不显示 (如 DT 1.5× 为默认, 1.25× 才显示)
const LAZER_RATE_DEFAULTS: Record<string, number> = {
  DT: 1.5, NC: 1.5, HT: 0.75,
};

function fmtSetting(v: unknown): string {
  if (typeof v === "number") {
    return Number.isFinite(v) ? String(Number(v.toFixed(2))) : String(v);
  }
  if (typeof v === "boolean") return v ? "true" : "false";
  if (v == null) return "";
  if (typeof v === "object") {
    try {
      return JSON.stringify(v);
    } catch {
      return "[object]";
    }
  }
  return String(v);
}

export function lazerModText(m: LazerMod): string {
  const acronym = m.acronym || "?";
  const settings = m.settings ?? {};
  const shown = Object.entries(settings).filter(([k, v]) => {
    if (
      (k === "speed_change" || k === "scroll_speed") &&
      typeof v === "number" &&
      LAZER_RATE_DEFAULTS[acronym] === v
    )
      return false;
    return true;
  });
  if (!shown.length) return acronym;
  return (
    acronym +
    "(" +
    shown
      .map(([k, v]) => {
        const isRate = k === "speed_change" || k === "scroll_speed";
        return isRate ? fmtSetting(v) + "×" : k + "=" + fmtSetting(v);
      })
      .join(", ") +
    ")"
  );
}

// 总览用: lazer 局优先尾块 mods 列表 (小数倍率/IN/RD 等透传显示),
// stable 局用 legacy 位串。
export function modsDisplay(
  mods: number | undefined,
  lazerMods: LazerMod[] | undefined,
): string {
  if (lazerMods)
    return lazerMods.length ? lazerMods.map(lazerModText).join(" ") : "-";
  return modsText(mods ?? 0);
}

// ---- 总览 mods 渲染: V2 / CL 标记三态 ----
// 激活=主题蓝 #57c8ff; 原始带但当前关闭=主题灰 #9aa0b8;
// 原始不带、当前派生追加=蓝色 50% 透明。 跨模式重算后保持原 mod 列表, 不追/不变灰。
export interface OverviewModToken {
  text: string;
  className?: string;
}

export interface OverviewModsOptions {
  activeLazer: boolean;
  recalculated: boolean;
  rulesProfile?: "v1" | "v2" | string | null;
  sourceRulesProfile?: "v1" | "v2" | null;
  lazerClassic?: boolean;
}

export function overviewModsTokens(
  mods: number | undefined,
  lazerMods: LazerMod[] | undefined,
  opts: OverviewModsOptions,
): OverviewModToken[] {
  const base: { text: string; acronym: string }[] = [];
  if (lazerMods) {
    for (const m of lazerMods) {
      const acronym = m.acronym || "?";
      base.push({
        text: acronym === "SV2" ? "V2" : lazerModText(m),
        acronym,
      });
    }
  } else {
    const text = modsText(mods ?? 0);
    if (text !== "-")
      for (const token of text.split(" ")) base.push({ text: token, acronym: token });
  }
  const out: OverviewModToken[] = [];
  const push = (text: string, className?: string) =>
    out.push(className ? { text, className } : { text });
  const isV2Token = (acronym: string) => acronym === "V2" || acronym === "SV2";

  // ---- stable 原生来源: 按原始/当前 V1/V2 口径补全 V2 三态 ----
  if (!opts.activeLazer && !opts.recalculated && !lazerMods) {
    const origV2 = opts.sourceRulesProfile === "v2";
    const curV2 = opts.rulesProfile === "v2";
    for (const b of base)
      if (!isV2Token(b.acronym)) push(b.text);
    if (origV2) push("V2", curV2 ? "mods-v2" : "mods-v2-dim");
    else if (curV2) push("V2", "mods-v2-derived");
    return out;
  }

  // ---- lazer 生效: SV2 -> V2 蓝色; CL 按 原始有无/当前 classic 三态 ----
  if (opts.activeLazer) {
    const origCl = base.some((b) => b.acronym === "CL");
    const curCl = opts.lazerClassic === true;
    for (const b of base) {
      if (b.acronym === "CL") {
        push(b.text, curCl ? "mods-cl" : "mods-cl-dim");
      } else if (isV2Token(b.acronym)) {
        push(b.text, "mods-v2");
      } else {
        push(b.text);
      }
    }
    if (!origCl && curCl) push("CL", "mods-cl-derived");
    return out;
  }

  // ---- 跨模式重算后 / active stable 且来源为 lazer: 保留原列表, 仅 SV2 显示为蓝 V2 ----
  for (const b of base) {
    if (isV2Token(b.acronym)) push(b.text, "mods-v2");
    else push(b.text);
  }
  return out;
}
