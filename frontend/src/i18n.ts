// 前端界面语言 (中文 / English)。
// 以中文文案作为消息 key: 中文直接返回 key, 英文查 en 表. 以 t(key, params)
// 取文案, 以 useT() 在组件里订阅语言切换; 未接入 React 的辅助函数可直接用 t.
import { useSyncExternalStore } from "react";

export type Language = "zh" | "en";

// ---- 文案表 (English). key = 中文原文/模板, {name} 为占位符。----
const en = {
  // 通用
  "分析中…": "Analyzing…",
  "请求失败:": "Request failed:",
  "关闭 (Esc)": "Close (Esc)",
  "关闭": "Close",
  "取消": "Cancel",
  "未选择": "Not selected",
  "无法计算": "Unable to calculate",
  "全局": "Global",
  "选段 {start}–{end}": "Section {start}–{end}",
  "切换中键归属 (写入 last_state)": "Switch center-key assignment (saved to last_state)",
  "中键归左": "Center key → Left",
  "中键归右": "Center key → Right",
  "左手": "Left Hand",
  "右手": "Right Hand",
  "平均偏移": "Avg. Offset",
  "打早平均 ({count})": "Early Avg. ({count})",
  "打晚平均 ({count})": "Late Avg. ({count})",
  "左右手分析": "Hand Analysis",
  "进阶数据分析": "Advanced Analysis",
  "加载分析": "Load Analysis",
  "玩家": "Player",
  "成绩库": "Score Library",
  "上次位置": "Last Locations",

  // 顶栏 / 全局
  "语言": "Language",
  "输出调试日志": "Output debug log",
  "开启后在 exe 同级 debug/debug.log 记录会话/错误/SR 计算等诊断日志": "When enabled, writes session, error, SR calculation, and other diagnostic logs to debug/debug.log next to the executable",
  "数据源模式": "Data source mode",
  "stable 数据通道 (.osr 回放 / scores.db 成绩库)": "stable data channel (.osr replays / scores.db score library)",
  "lazer 数据通道 (lazer 数据目录成绩库)": "lazer data channel (score library from the lazer data folder)",
  "绑定 lazer 数据目录后，从成绩库载入 lazer 成绩开始分析": "Bind the lazer data folder, then load a lazer score from the score library to start analysis",
  "选择 .osr 回放与对应 .osu 谱面开始分析": "Select an .osr replay and its matching .osu beatmap to start analysis",
  "界面出错了": "Something went wrong",
  "服务器返回空响应 (HTTP {status} {statusText})": "The server returned an empty response (HTTP {status} {statusText})",
  "音频解码失败，预览无声音": "Audio decoding failed. The preview will have no sound.",

  // 文件与数据源面板
  "文件": "Files",
  "回放 .osr": "Replay .osr",
  "谱面 .osu": "Beatmap .osu",
  "音乐(可选)": "Music (optional)",
  "音乐已选": "Music selected",
  "皮肤(可选)": "Skin (optional)",
  "皮肤已选": "Skin selected",
  "上次皮肤": "Last Skin",
  "默认皮肤": "Default Skin",
  "恢复上次使用的皮肤: {path}": "Restore last used skin: {path}",
  "暂无上次使用的皮肤": "No previous skin",
  "卸载自定义皮肤, 切回内置默认渲染": "Remove the custom skin and switch back to the built-in default rendering",
  "Data\\r 目录": "Data\\r folder",
  "Data\\r 已选": "Data\\r selected",
  "Data\\r 已自动找到": "Data\\r auto-detected",
  "Songs 目录": "Songs folder",
  "Songs 已选": "Songs selected",
  "Songs 已自动找到": "Songs auto-detected",
  "lazer 目录": "lazer folder",
  "lazer 目录已绑": "lazer folder bound",
  "lazer 数据目录": "lazer data folder",
  "scores.db 已选": "scores.db selected",
  "读取中…": "Reading…",
  "绑定中…": "Binding…",
  "载入中…": "Loading…",
  "回放列表": "Replay List",
  "恢复上次位置": "Restore Last Locations",
  "确认绑定": "Confirm and Bind",
  "确认载入": "Confirm and Load",
  "需要先选择 lazer 数据目录": "Select the lazer data folder first",
  "需要先选择 Songs 目录 (谱面关联)": "Select the Songs folder first (used to match beatmaps)",
  "浏览 lazer 成绩并一键载入分析": "Browse lazer scores and load one into the analysis",
  "恢复上次的位置并绑定: {paths}": "Restore last locations and bind: {paths}",
  "暂无上次的位置记录": "No previous locations",
  "浏览 scores.db 中的成绩并一键载入回放": "Browse scores in scores.db and load a replay with one click",
  "需要先选择 scores.db、Data\\r 与 Songs 目录": "Select scores.db, Data\\r, and the Songs folder first",
  "恢复上次的 scores.db / Data\\r / Songs 位置": "Restore the previous scores.db / Data\\r / Songs locations",
  "检索单列内输入过密的时刻": "Find moments with excessively dense input in a single column",
  "异常输入检索": "Aberrant Input Search",
  "选择回放文件 (.osr)": "Select a replay file (.osr)",
  "选择谱面文件 (.osu)": "Select a beatmap file (.osu)",
  "选择音乐文件 (可选)": "Select a music file (optional)",
  "选择皮肤文件夹 (可选)": "Select a skin folder (optional)",
  "选择 osu! scores.db": "Select osu! scores.db",
  "选择 osu! Data\\r 目录 (只读)": "Select the osu! Data\\r folder (read-only)",
  "选择 Data\\r 回放目录 (只读)": "Select the osu! Data\\r replay folder (read-only)",
  "选择 osu! Songs 目录 (只读)": "Select the osu! Songs folder (read-only)",
  "选择 osu!lazer 数据目录": "Select the osu!lazer data folder",
  "选择 osu!lazer 数据目录 (确认后立即扫描绑定)": "Select the osu!lazer data folder (scans and binds immediately after confirmation)",
  "上次扫描 {date}": "Last scan: {date}",
  "上次扫描耗时 {ms} ms": "Last scan took {ms} ms",
  "回放文件类型不正确（{name}）：请选择 .osr 文件": "Invalid replay file type ({name}): please select an .osr file.",
  "谱面文件类型不正确（{name}）：请选择 .osu 文件": "Invalid beatmap file type ({name}): please select an .osu file.",
  "音乐文件类型不正确（{name}）：请选择 .mp3、.ogg、.wav、.flac、.m4a 文件": "Invalid audio file type ({name}): please select an .mp3, .ogg, .wav, .flac, or .m4a file.",
  "scores.db 文件类型不正确（{name}）：请选择 .db 文件": "Invalid scores.db file type ({name}): please select a .db file.",

  // 总览与选段
  "总览": "Overview",
  // 跨模式重算
  "切换计算口径": "Switch calculation profile",
  "当前已载入一个回放，是否按 {profile} 口径重新计算当前成绩？": "A replay is loaded. Recalculate the current score using the {profile} profile?",
  "lazer 口径：长条头尾分别计，305 权重": "lazer profile: hold heads/tails counted separately, 305 weighting",
  "stable 判定规则": "stable judgement rules",
  "stable V1 — 长条整条一次判定": "stable V1 — whole-hold judgement",
  "stable V2 — 长条头尾分别判定": "stable V2 — hold head/tail judgement",
  "是": "Yes",
  "否": "No",
  "仅切换模式": "Switch mode only",
  "原始来源 {source} · 当前按 {profile} 口径重算": "Source: {source} · Recalculated with the {profile} profile",
  "官方公式 · lazer 移植 SR · 按当前重算 counts": "Official formula · lazer-ported SR · recalculated counts",
  "当前回放含以下无法按 {profile} 口径等价重算的项目：": "This replay contains items that cannot be equivalently recalculated with the {profile} profile:",
  "本轮先支持通用 mod；这些项目的专项重算将在后续提供。你可以仅切换模式（会清空当前分析，保留成绩库与皮肤路径），或取消。": "This version supports common mods only; dedicated recalculation for these items will be added later. You can switch mode only (clears the current analysis, keeps the score library and skin paths), or cancel.",
  "缺少 lazer 尾块 mod 信息": "Missing lazer tail mod information",
  "自定义倍率 ({mod})": "Custom rate ({mod})",
  "由于 stable 的结算界面直接沿用 lazer 回放文件里的判定计数数据并直接按照 v1 口径计算 ACC，这将导致 LN 数较多的回放结算界面的计算结果没有实际意义；转换后以重算出的回放最后成绩为准。": "Because stable's result screen directly reuses the judgement-count data stored in the lazer replay file and directly calculates ACC using the v1 rules, the calculation result shown on the result screen is meaningless for replays with many LNs; after conversion, use the recalculated final replay result as authoritative.",
  "官方公式 · lazer 移植 SR · .osr 标定 counts": "Official formula · lazer-ported SR · counts calibrated from .osr",
  "SV2 压制 CL 窗口分支，判定结果不变": "SV2 suppresses the CL window branch; judgement result unchanged",
  "lazer 无CL": "lazer no CL",
  "按当前口径重算": "Recalculated under the active profile",
  "lazer CL": "lazer CL",
  "无CL": "No CL",
  "判定口径": "Judgement profile",
  "切换 stable V1/V2 判定口径": "Switch stable V1/V2 judgement profile",
  "切换 lazer Classic (CL) 窗口分支": "Switch lazer Classic (CL) window branch",
  "判定计数与 ACC 为 stable 兼容近似 (尾块缺失, ushort 档重建)": "Judgement counts and ACC are a stable-compatible approximation (tail block missing; reconstructed from ushort counts)",
  "判定计数与 ACC 为 lazer 判定 profile 直接计算 (305 权重) · 声明值 (直接读取) 见成绩库": "Judgement counts and ACC are calculated directly using the lazer judgement profile (305 weighting) · declared values (read directly) are shown in the Score Library",
  "分析整局的左右手判定分布": "Analyze the left/right hand judgement distribution for the whole play",
  "查看整局的进阶数据分析": "View advanced analysis for the whole play",
  "选段分析": "Section Analysis",
  "在时间轴上右键拖动选择一个区间": "Right-click and drag on the timeline to select a range",
  "分析选中区间": "Analyze Selection",
  "按当前选段请求左右手判定分布": "Request the left/right hand judgement distribution for the selected section",
  "先点「分析选中区间」, 有选段结果后才可用": 'Click "Analyze Selection" first; available after a section result exists',
  "按当前选段查看进阶数据分析": "View advanced analysis for the selected section",
  "Accuracy (lazer 重建)": "Accuracy (lazer reconstruction)",
  "选段 ACC 为 lazer 判定 profile 重建 (305 权重) · LN 尾档存在 .osr 写盘取整噪声 (±0.5ms 内原则上不可复现，残差 ~0.01-0.05pp 级)": "Section ACC is reconstructed with the lazer judgement profile (305 weighting) · LN tail grades have .osr write-rounding noise (in principle not reproducible within ±0.5 ms; residuals around 0.01–0.05 pp)",

  // 左右手分析
  "平均偏差": "Avg. Offset",
  "偏差": "Early / Late",
  "note数": "Notes",

  // 进阶数据分析
  "面尾平均偏移": "LN Tail Avg. Offset",
  "样本数": "Samples",
  "左手平均偏移": "Left Avg. Offset",
  "右手平均偏移": "Right Avg. Offset",
  "左手 {leftCount} 条 · 右手 {rightCount} 条": "Left hand: {leftCount} · Right hand: {rightCount}",
  "当前范围没有可用的 LN 尾偏移样本": "No valid LN tail offset samples in the current range",
  "多押平均偏移": "Chord Avg. Offset",
  "押数": "Press Count",
  "当前范围没有符合押数门槛的多押样本": "No chords meeting the press-count threshold in the current range",

  // 播放控制与预览
  "播放": "Play",
  "暂停": "Pause",
  "判定显示": "Judgement Display",
  "仅显示判定": "Judgements Only",
  "偏差值显示": "Offset Values",
  "在物件框中心显示偏差值 (ms)": "Show offset values (ms) at the center of each object",
  "需先开启判定显示": "Enable Judgement Display first",
  "音量": "Volume",
  "落速": "Scroll Speed",
  "正在载入皮肤…": "Loading skin…",

  // 异常输入检索
  "异常输入": "Aberrant Input",
  "单列内输入过密 / 时间回退": "Dense input in a single column / time rewinds",
  "拖动标题栏移动 (限制在窗口内)": "Drag the title bar to move (clamped to the window)",
  "阈值": "Threshold",
  "相邻两次输入事件间隔 ≤ 阈值 (ms); 同种事件=连击, 异种事件=断触; 整数 0..100": "Interval between two adjacent input events ≤ threshold (ms); same-type events = Rapid, different-type events = Disconnect; integer 0–100",
  "需要先载入分析": "Load an analysis first",
  "当前会话无回放帧数据": "No replay frame data in the current session",
  "按当前阈值检索 (改阈值后需重新检索)": "Search with the current threshold (search again after changing the threshold)",
  "检索中…": "Searching…",
  "检索": "Search",
  "阈值已修改，请重新检索": "Threshold changed. Search again.",
  "无会话：请先载入分析": "No session: load an analysis first",
  "无回放帧数据，无法检索输入异常": "No replay frame data; cannot search for aberrant input",
  "检索失败: {error}": "Search failed: {error}",
  "点击「检索」开始": 'Click "Search" to start',
  "共 {total} 条（连击 {rapid} · 断触 {disconnect} · 时间回退 {rewind}）": "Total: {total} (Rapid {rapid} · Disconnect {disconnect} · Rewind {rewind})",
  "未发现异常（≤ {threshold} ms）": "No anomalies found (≤ {threshold} ms)",
  "列": "Column",
  "间隔": "Interval",
  "第一次事件": "First Event",
  "类型": "Type",
  "列 {n}": "Col {n}",
  "跳转到 {time} 并暂停预览": "Jump to {time} and pause the preview",
  "连击": "Rapid",
  "断触": "Disconnect",
  "时间回退": "Rewind",

  // 成绩库
  "成绩库 · lazer": "Score Library · lazer",
  "正在扫描 lazer 数据目录…": "Scanning the lazer data folder…",
  "正在检索文件夹（首次可能需要一两分钟）…": "Scanning folders (the first run may take a minute or two)…",
  "强制刷新": "Force Refresh",
  "跳过缓存, 重扫 lazer 数据目录": "Skip the cache and rescan the lazer data folder",
  "跳过缓存, 重扫 Data\\r 与 Songs (读取新 .osr / 新谱面)": "Skip the cache and rescan Data\\r and Songs (to pick up new .osr replays / beatmaps)",
  "搜索 谱面/曲师/难度/玩家/mod 或 key=4 star>5 mod=nc …": "Search beatmap, artist, difficulty, player, mod, or key=4 star>5 mod=nc …",
  "支持 stable 式命令筛选, 空格分割多条件 AND: key/keys/cs=键数, star/stars=stable 星数, sunny=SRR 星数, acc 准度, pp, score, bpm, length(秒或 m:ss), player/artist/creator/title/difficulty 文本, mod/mods=<acronym> (如 mod=nc / mod=v2 / mod=nm 无mod); 操作符 = == != < > <= >=": "Supports stable-style command filters; space-separated conditions are ANDed: key/keys/cs=key count, star/stars=stable star rating, sunny=SRR star rating, acc=accuracy, pp, score, bpm, length (seconds or m:ss), player/artist/creator/title/difficulty text, mod/mods=<acronym> (e.g. mod=nc / mod=v2 / mod=nm for no mod); operators: = == != < > <= >=",
  "查看搜索命令一览": "View search command reference",
  "搜索命令一览": "Search Command Reference",
  "{n} 条": "{n} scores",
  "空格分割多条件 AND, 未知词回退文本匹配": "Space-separated conditions are ANDed; unknown terms fall back to text matching",
  "数值字段": "Numeric Fields",
  "key / keys / cs = 键数": "key / keys / cs = key count",
  "star / stars = stable 星数": "star / stars = stable star rating",
  "sunny = SRR 星数": "sunny = SRR star rating",
  "acc = 准度": "acc = accuracy",
  "score = 分数": "score = score",
  "length = 时长 (秒或 m:ss)": "length = duration (seconds or m:ss)",
  "文本字段": "Text Fields",
  "player = 玩家": "player = player",
  "artist = 曲师": "artist = artist",
  "creator = 谱师": "creator = mapper",
  "title = 标题": "title = title",
  "difficulty / diff = 难度名 (包含匹配)": "difficulty / diff = difficulty name (substring match)",
  "Mod 筛选": "Mod Filters",
  "mod / mods = <mod 组合>, 精确匹配整组 (DTNC ≠ NC)": "mod / mods = <mod combination>, matches the exact set (DTNC ≠ NC)",
  "组合用逗号或加号: mod=dt,nc = DTNC　　mod=nm = 无 mod": "Combine with commas or plus signs: mod=dt,nc = DTNC　　mod=nm = no mod",
  "mod!=nc = 排除纯 NC　　缩写不区分大小写": "mod!=nc = exclude pure NC　　Abbreviations are case-insensitive",
  "nm　v2 (Score V2)　mr (镜像)　kc (KeyCoop)　rd (Random)　fi (FadeIn)": "nm　v2 (Score V2)　mr (Mirror)　kc (KeyCoop)　rd (Random)　fi (FadeIn)",
  "操作符": "Operators",
  "示例": "Examples",
  "日期": "Date",
  "键数": "Keys",
  "歌曲名": "Title",
  "曲师": "Artist",
  "难度名": "Difficulty",
  "分数": "Score",
  "长度": "Length",
  "有回放": "Has Replay",
  "谱面md5": "Beatmap MD5",
  "Mods": "Mods",
  "ACC": "ACC",
  "SR": "SR",
  "Sunny SR": "Sunny SR",
  "pp": "pp",
  "BPM": "BPM",
  "点击切换排序": "Click to change the sort order",
  "拖拽调整列宽, 双击重置": "Drag to resize column; double-click to reset",
  "{total} 条成绩 · 返回 {returned} 条": "{total} scores · {returned} returned",
  "{total} 条成绩 · {replays} 个回放 · {beatmaps} 个谱面": "{total} scores · {replays} replays · {beatmaps} beatmaps",
  "(未找到谱面)": "(Beatmap not found)",
  "近似计数": "Approx. counts",
  "json 尾块缺失, 判定计数为 stable 兼容近似": "JSON tail block missing; judgement counts are a stable-compatible approximation",
  "未找到谱面": "Beatmap not found",
  "Songs 索引未命中谱面, 无法载入分析": "Beatmap not found in the Songs index; cannot load for analysis",
  "lazer 305 公式口径 ACC": "ACC using the lazer 305 formula",
  "stable 星数 (官方 SR, 按行 mods 档位)": "Stable star rating (official SR, using the row's mods)",
  "sunnyxxy rework (SRR) 全局星数": "sunnyxxy rework (SRR) overall star rating",
  "官方公式 pp (lazer 移植 SR × 行判定)": "Official pp formula (lazer-ported SR × row judgements)",
  "BPM (驻留最长段)": "BPM (longest sustained section)",
  "物件跨度长度": "Object span length",
  "已选: {title} · {player}": "Selected: {title} · {player}",
  "(未知谱面)": "(Unknown beatmap)",
  "单击一行选择成绩": "Click a row to select a score",
  "(仅显示前 {n} 条)": "(showing the first {n} scores only)",
  "确认载入分析": "Confirm and Load Analysis",

  // 应用内更新 (仅手动检查)
  "检查更新": "Check for updates",
  "当前应用版本": "Current app version",
  "正在检查更新…": "Checking for updates…",
  "当前已是最新版本": "You are using the latest version",
  "当前版本 v{version}": "Current version v{version}",
  "发现新版本 v{version}": "New version available: v{version}",
  "更新包大小: {size}": "Package size: {size}",
  "更新说明": "Release notes",
  "暂无更新说明": "No release notes",
  "此版本暂不支持应用内更新，请前往 Releases 页面手动下载。": "In-app updates are not available for this release. Please download it manually from the Releases page.",
  "立即更新": "Update now",
  "前往下载": "Open download page",
  "重试": "Retry",
  "确认更新到 v{version}": "Update to v{version}?",
  "更新将关闭当前分析并重启应用；设置、成绩库绑定与皮肤路径会保留。": "Updating will close the current analysis and restart the app. Settings, score library bindings, and skin paths will be preserved.",
  "确认并重启更新": "Confirm and restart to update",
  "正在下载并校验更新…": "Downloading and verifying the update…",
  "请勿关闭应用。": "Do not close the app.",
  "正在重启应用…": "Restarting the app…",
  "检查更新失败，请检查网络连接或稍后重试": "Update check failed. Check your network connection or try again later.",
  "GitHub 接口请求过于频繁，请稍后再试或前往 Releases 页面下载": "GitHub API rate limit reached. Try again later or download from the Releases page.",
  "发现新的版本信息，请重新检查更新": "New version information is available. Please check for updates again.",
  "安装目录不可写，无法自动更新，请前往下载页手动更新": "The installation folder is not writable. Update manually from the download page.",
  "检测到其他正在运行的应用实例，请先关闭后重试": "Another instance of the app is running. Close it and try again.",
  "未找到可用的更新包，请前往 Releases 页面下载": "No update package is available. Please download from the Releases page.",
  "下载更新失败，请检查网络后重试": "Failed to download the update. Check your network connection and try again.",
  "更新包校验失败，已取消本次更新": "Update package verification failed. The update was cancelled.",
  "更新包解压失败，已取消本次更新": "Failed to extract the update package. The update was cancelled.",
  "更新包内容无效，已取消本次更新": "The update package is invalid. The update was cancelled.",
  "未找到已准备好的更新文件，请重试": "Prepared update files were not found. Please try again.",
  "已准备好的更新版本不匹配，请重试": "The prepared update version does not match. Please try again.",
  "启动更新失败，请重试或前往 Releases 页面下载": "Failed to start the update. Try again or download from the Releases page.",
  "更新失败，请稍后重试或前往 Releases 页面下载": "Update failed. Try again later or download from the Releases page.",
} as const;

export type MessageKey = keyof typeof en;

// 中文直接用 key 作为模板; 英文查 en. 结构保证两种语言的 key 集合一致。
const zh = Object.fromEntries(
  (Object.keys(en) as MessageKey[]).map((k) => [k, k]),
) as Record<MessageKey, string>;
const dict: Record<Language, Record<MessageKey, string>> = { zh, en };

let language: Language = "zh";
const listeners = new Set<() => void>();

function applyDocumentLang(lang: Language) {
  if (typeof document !== "undefined")
    document.documentElement.lang = lang === "en" ? "en" : "zh-CN";
}

export function getLanguage(): Language {
  return language;
}

export function subscribeLanguage(fn: () => void): () => void {
  listeners.add(fn);
  return () => listeners.delete(fn);
}

export function setLanguage(lang: Language): void {
  if (lang !== "zh" && lang !== "en") return;
  applyDocumentLang(lang);
  if (lang === language) return;
  language = lang;
  for (const fn of listeners) fn();
}

export function t(
  key: MessageKey,
  params?: Record<string, string | number>,
): string {
  let text: string = dict[language][key] ?? key;
  if (params) {
    text = text.replace(/\{(\w+)\}/g, (m, name: string) => {
      const v = params[name];
      return v === undefined || v === null ? m : String(v);
    });
  }
  return text;
}

// 在 React 组件中调用: 语言切换时自动重渲染, 返回同一 t 函数 (读取当前语言)。
export function useT(): typeof t {
  useSyncExternalStore(subscribeLanguage, getLanguage, getLanguage);
  return t;
}

// 只订阅当前语言 (切换时触发组件重渲染)。
export function useLanguage(): Language {
  return useSyncExternalStore(subscribeLanguage, getLanguage, getLanguage);
}
