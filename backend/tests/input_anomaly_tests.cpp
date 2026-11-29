// 输入异常检索 (0.1.5, 口径 v3.1) 的单元测试。
//
// 单独一个 console target (mra_tests_input_anomalies): test_mania_core.cpp 持有
// mra_tests 的 main, 沿用 mra_tests_replay_lanes / mra_tests_star_rating 的既有
// 做法, 不去改公共测试文件。
//
// 被测口径见 mania/input_anomaly.h 的注释块 (用户定案 v3.1): 每列两条比较通道 ——
//   同种通道: 上一次按下 -> 本次按下 / 上一次松开 -> 本次松开 (可跨过反向事件),
//             0 <= 间隔 <= 阈值 => rapid;
//   紧邻通道: 紧挨着的上一个事件 -> 本次事件, 异种且 0 <= 间隔 <= 阈值 => disconnect,
//             间隔 < 0 => rewind (每个事件最多一条, 与阈值无关);
//   同一个事件可同时产出 rapid + disconnect (独立计数);
//   seed 帧整帧跳过; 只认 c < keyCount; rows 按 firstEventMs 稳定升序。
#include "mania/input_anomaly.h"

#include <cstdio>
#include <cstring>
#include <string>
#include <vector>

static int g_failures = 0;
#define CHECK(cond)                                                          \
    do {                                                                     \
        if (!(cond)) {                                                       \
            std::printf("FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond);      \
            ++g_failures;                                                    \
        }                                                                    \
    } while (0)

#define CHECK_EQ(a, b)                                                       \
    do {                                                                     \
        const long long _va = (long long)(a);                                \
        const long long _vb = (long long)(b);                                \
        if (_va != _vb) {                                                    \
            std::printf("FAIL %s:%d: %s == %s (%lld vs %lld)\n", __FILE__,   \
                        __LINE__, #a, #b, _va, _vb);                         \
            ++g_failures;                                                    \
        }                                                                    \
    } while (0)

using namespace mra;

namespace {

// 帧序列构造器。
struct FrameSeq {
    std::vector<ReplayFrame> frames;
    uint32_t prev = 0;

    // 与 decodeReplayFrames 同口径: 由相邻绝对掩码求边沿 (生产路径形态)。
    void push(int64_t timeMs, uint32_t keys) {
        ReplayFrame f;
        f.timeMs = timeMs;
        f.rawKeys = keys;
        f.keyDownMask = keys & ~prev;
        f.keyUpMask = ~keys & prev;
        prev = keys;
        frames.push_back(f);
    }

    // 手工帧: 三套掩码显式给出, 用于构造"同一列连续两个边沿"的病态序列。
    void raw(int64_t timeMs, uint32_t keys, uint32_t down, uint32_t up) {
        ReplayFrame f;
        f.timeMs = timeMs;
        f.rawKeys = keys;
        f.keyDownMask = down;
        f.keyUpMask = up;
        frames.push_back(f);
    }

    // seed 帧 ("-12345|x|y|seed" 哨兵): 故意也填上边沿位, 扫描器必须完全忽略。
    void seed(int64_t timeMs, uint32_t keys, uint32_t seedValue) {
        ReplayFrame f;
        f.timeMs = timeMs;
        f.rawKeys = keys;
        f.keyDownMask = keys & ~prev;
        f.keyUpMask = ~keys & prev;
        f.isSeedFrame = true;
        f.seed = seedValue;
        frames.push_back(f);
    }

    // 只有边沿掩码、rawKeys 全 0 的手工帧 (走 hit_matcher 的折叠兜底)。
    void edges(int64_t timeMs, uint32_t down, uint32_t up) {
        ReplayFrame f;
        f.timeMs = timeMs;
        f.rawKeys = 0;
        f.keyDownMask = down;
        f.keyUpMask = up;
        frames.push_back(f);
    }
};

struct ExpectRow {
    int column;
    long long intervalMs;
    long long firstEventMs;
    InputAnomalyType type;
};

const char* typeText(InputAnomalyType type) {
    return inputAnomalyTypeName(type);
}

// rows 逐行逐字段比对 (顺序敏感: 已验证稳定排序后的期望顺序)。
void expectRows(const char* label, const InputAnomalyScan& scan,
                std::initializer_list<ExpectRow> expected) {
    const std::vector<ExpectRow> want(expected);
    bool ok = scan.rows.size() == want.size();
    if (ok) {
        for (size_t i = 0; i < want.size(); ++i) {
            const InputAnomaly& got = scan.rows[i];
            if (got.column != want[i].column ||
                got.intervalMs != want[i].intervalMs ||
                got.firstEventMs != want[i].firstEventMs ||
                got.type != want[i].type) {
                ok = false;
                break;
            }
        }
    }
    if (ok) return;
    std::printf("FAIL %s: rows mismatch (got %zu, want %zu)\n", label,
                scan.rows.size(), want.size());
    for (const InputAnomaly& r : scan.rows)
        std::printf("  got  col=%d int=%lld fe=%lld type=%s\n", r.column,
                    (long long)r.intervalMs, (long long)r.firstEventMs,
                    typeText(r.type));
    for (const ExpectRow& r : want)
        std::printf("  want col=%d int=%lld fe=%lld type=%s\n", r.column,
                    r.intervalMs, r.firstEventMs, typeText(r.type));
    ++g_failures;
}

void expectCounts(const char* label, const InputAnomalyScan& scan,
                  size_t rapid, size_t disconnect, size_t rewind) {
    const bool ok = scan.rapidCount == rapid &&
                    scan.disconnectCount == disconnect &&
                    scan.rewindCount == rewind &&
                    scan.rows.size() == rapid + disconnect + rewind;
    if (ok) return;
    std::printf("FAIL %s: counts rapid=%zu discard=%zu rewind=%zu rows=%zu "
                "(want %zu/%zu/%zu)\n",
                label, scan.rapidCount, scan.disconnectCount, scan.rewindCount,
                scan.rows.size(), rapid, disconnect, rewind);
    ++g_failures;
}

}  // namespace

// ── 1. 断触: 紧邻的 按下→松开 且间隔 <= 阈值 ────────────────────────────
static void testPressToReleaseDisconnect() {
    FrameSeq s;
    s.push(100, 0x1);  // 按下 @100
    s.push(110, 0x0);  // 松开 @110 (间隔 10)
    const InputAnomalyScan hit = scanInputAnomalies(s.frames, 4, 10);
    expectRows("p->r == threshold", hit,
               {{0, 10, 100, InputAnomalyType::Disconnect}});
    expectCounts("p->r == threshold", hit, 0, 1, 0);
    const InputAnomalyScan miss = scanInputAnomalies(s.frames, 4, 9);
    expectRows("p->r > threshold", miss, {});
    expectCounts("p->r > threshold", miss, 0, 0, 0);
}

// ── 2. 断触: 紧邻的 松开→按下 且间隔 <= 阈值 ────────────────────────────
static void testReleaseToPressDisconnect() {
    FrameSeq s;
    s.push(100, 0x1);  // 按下 @100
    s.push(105, 0x0);  // 松开 @105 (p->r 间隔 5)
    s.push(115, 0x1);  // 按下 @115 (r->p 间隔 10; p->p 同种间隔 15)
    const InputAnomalyScan scan = scanInputAnomalies(s.frames, 4, 10);
    expectRows("r->p", scan,
               {{0, 5, 100, InputAnomalyType::Disconnect},
                {0, 10, 105, InputAnomalyType::Disconnect}});
    expectCounts("r->p", scan, 0, 2, 0);
}

// ── 3. 连击: 同种相邻 (按下→按下, 中间没有反向事件) ────────────────────
static void testSameKindPressRapid() {
    FrameSeq s;
    s.raw(100, 0x1, 0x1, 0x0);  // 按下 @100
    s.raw(105, 0x1, 0x1, 0x0);  // 再次按下 @105 (没有中间的松开边沿)
    const InputAnomalyScan hit = scanInputAnomalies(s.frames, 4, 10);
    expectRows("p->p", hit, {{0, 5, 100, InputAnomalyType::Rapid}});
    expectCounts("p->p", hit, 1, 0, 0);
    // 同种通道的阈值边界 (紧邻通道同种不出结果, 故整体为空)。
    expectRows("p->p 5 > threshold 4",
               scanInputAnomalies(s.frames, 4, 4), {});
}

// ── 4. 连击: 同种相邻 (松开→松开) ───────────────────────────────────────
static void testSameKindReleaseRapid() {
    FrameSeq s;
    s.raw(100, 0x1, 0x1, 0x0);  // 按下 @100
    s.raw(110, 0x0, 0x0, 0x1);  // 松开 @110 (p->r 异种间隔 10)
    s.raw(115, 0x0, 0x0, 0x1);  // 再次松开 @115 (r->r 同种间隔 5)
    const InputAnomalyScan scan = scanInputAnomalies(s.frames, 4, 10);
    expectRows("r->r", scan,
               {{0, 10, 100, InputAnomalyType::Disconnect},
                {0, 5, 110, InputAnomalyType::Rapid}});
    expectCounts("r->r", scan, 1, 1, 0);
}

// ── 5. 连击允许跨过反向事件: p1 -> r1 -> p2, p1->p2 <= 阈值 ─────────────
static void testRapidAcrossOppositeEvent() {
    FrameSeq s;
    s.push(100, 0x1);  // p1 @100
    s.push(150, 0x0);  // r1 @150
    s.push(180, 0x1);  // p2 @180 (p1->p2 = 80, r1->p2 = 30)
    const InputAnomalyScan scan = scanInputAnomalies(s.frames, 4, 100);
    // p1->r1 = 50 断触; p1->p2 = 80 连击 (该同种比较只出 rapid, 不出 disconnect);
    // r1->p2 = 30 断触。
    expectRows("rapid across opposite", scan,
               {{0, 50, 100, InputAnomalyType::Disconnect},
                {0, 80, 100, InputAnomalyType::Rapid},
                {0, 30, 150, InputAnomalyType::Disconnect}});
    expectCounts("rapid across opposite", scan, 1, 2, 0);
}

// ── 6. 同一事件同时产出 连击 + 断触 ────────────────────────────────────
static void testOneEventTwoRows() {
    FrameSeq s;
    s.push(0, 0x1);   // p1 @0
    s.push(50, 0x0);  // r1 @50
    s.push(80, 0x1);  // p2 @80: 同种 p1->p2 = 80 (rapid) + 紧邻 r1->p2 = 30 (disconnect)
    const InputAnomalyScan scan = scanInputAnomalies(s.frames, 4, 100);
    expectRows("one event two rows", scan,
               {{0, 50, 0, InputAnomalyType::Disconnect},
                {0, 80, 0, InputAnomalyType::Rapid},
                {0, 30, 50, InputAnomalyType::Disconnect}});
    expectCounts("one event two rows", scan, 1, 2, 0);
}

// ── 7. 同种通道阈值边界: == 命中 / +1 不命中 ───────────────────────────
static void testThresholdBoundaryRapid() {
    FrameSeq at;
    at.raw(100, 0x1, 0x1, 0x0);
    at.raw(110, 0x1, 0x1, 0x0);  // 间隔 == 10
    expectRows("rapid == threshold", scanInputAnomalies(at.frames, 4, 10),
               {{0, 10, 100, InputAnomalyType::Rapid}});
    expectRows("rapid > threshold", scanInputAnomalies(at.frames, 4, 9), {});

    FrameSeq over;
    over.raw(100, 0x1, 0x1, 0x0);
    over.raw(111, 0x1, 0x1, 0x0);  // 间隔 == 11 == 阈值 + 1
    expectRows("rapid +1 miss", scanInputAnomalies(over.frames, 4, 10), {});
    expectRows("rapid +1 hit", scanInputAnomalies(over.frames, 4, 11),
               {{0, 11, 100, InputAnomalyType::Rapid}});
}

// ── 8. 紧邻通道阈值边界: == 命中 / +1 不命中 ───────────────────────────
static void testThresholdBoundaryDisconnect() {
    FrameSeq at;
    at.push(100, 0x1);
    at.push(110, 0x0);  // 间隔 == 10
    expectRows("disconnect == threshold", scanInputAnomalies(at.frames, 4, 10),
               {{0, 10, 100, InputAnomalyType::Disconnect}});
    expectRows("disconnect > threshold", scanInputAnomalies(at.frames, 4, 9), {});

    FrameSeq over;
    over.push(100, 0x1);
    over.push(111, 0x0);  // 间隔 == 11 == 阈值 + 1
    expectRows("disconnect +1 miss", scanInputAnomalies(over.frames, 4, 10), {});
    expectRows("disconnect +1 hit", scanInputAnomalies(over.frames, 4, 11),
               {{0, 11, 100, InputAnomalyType::Disconnect}});
}

// ── 9. 0 间隔: 同种 → rapid ────────────────────────────────────────────
static void testZeroIntervalSameKind() {
    FrameSeq s;
    s.raw(300, 0x4, 0x4, 0x0);  // 按下 @300 (col 2)
    s.raw(300, 0x4, 0x4, 0x0);  // 同一毫秒再次按下
    const InputAnomalyScan scan = scanInputAnomalies(s.frames, 4, 0);
    expectRows("zero interval same kind", scan,
               {{2, 0, 300, InputAnomalyType::Rapid}});
    expectCounts("zero interval same kind", scan, 1, 0, 0);
}

// ── 10. 0 间隔: 异种 → disconnect ───────────────────────────────────────
static void testZeroIntervalOppositeKind() {
    FrameSeq s;
    s.push(300, 0x4);  // 按下 @300
    s.push(300, 0x0);  // 同一毫秒松开
    const InputAnomalyScan scan = scanInputAnomalies(s.frames, 4, 0);
    expectRows("zero interval opposite kind", scan,
               {{2, 0, 300, InputAnomalyType::Disconnect}});
    expectCounts("zero interval opposite kind", scan, 0, 1, 0);
}

// ── 11. 四个事件: 同种 2 对 + 紧邻 3 对 (不重复配对) ────────────────────
static void testEventPairingCount() {
    FrameSeq s;
    s.push(0, 0x1);   // p @0
    s.push(10, 0x0);  // r @10
    s.push(20, 0x1);  // p @20
    s.push(30, 0x0);  // r @30
    const InputAnomalyScan scan = scanInputAnomalies(s.frames, 4, 100);
    // 同种: p(0,20) / r(10,30); 紧邻: (0,10) (10,20) (20,30)。
    expectRows("4 events pairing", scan,
               {{0, 10, 0, InputAnomalyType::Disconnect},
                {0, 20, 0, InputAnomalyType::Rapid},
                {0, 10, 10, InputAnomalyType::Disconnect},
                {0, 20, 10, InputAnomalyType::Rapid},
                {0, 10, 20, InputAnomalyType::Disconnect}});
    expectCounts("4 events pairing", scan, 2, 3, 0);
}

// ── 12. 负间隔只出 rewind (不重复), 与阈值无关 ─────────────────────────
static void testRewindOnlyOnce() {
    FrameSeq s;
    s.push(200, 0x1);  // 按下 @200
    s.push(250, 0x0);  // 松开 @250
    s.push(150, 0x1);  // 按下 @150 (时间回退)
    const InputAnomalyScan scan = scanInputAnomalies(s.frames, 4, 100);
    expectRows("rewind", scan,
               {{0, 50, 200, InputAnomalyType::Disconnect},
                {0, -100, 250, InputAnomalyType::Rewind}});
    expectCounts("rewind", scan, 0, 1, 1);
    // 阈值 0 时 rewind 仍然入表, 且同种通道不另出一条。
    const InputAnomalyScan tight = scanInputAnomalies(s.frames, 4, 0);
    expectRows("rewind at threshold 0", tight,
               {{0, -100, 250, InputAnomalyType::Rewind}});
    expectCounts("rewind at threshold 0", tight, 0, 0, 1);
    // 同种通道上的负间隔同样只由紧邻通道出一条 rewind。
    FrameSeq same;
    same.raw(0, 0x1, 0x1, 0x0);
    same.raw(500, 0x1, 0x1, 0x0);
    same.raw(100, 0x1, 0x1, 0x0);
    const InputAnomalyScan s2 = scanInputAnomalies(same.frames, 4, 100);
    expectRows("same-kind rewind", s2,
               {{0, -400, 500, InputAnomalyType::Rewind}});
    expectCounts("same-kind rewind", s2, 0, 0, 1);
}

// ── 13. seed 帧整帧跳过 (不产生事件, 也不推进任何状态) ──────────────────
static void testSeedFrameSkipped() {
    FrameSeq s;
    s.push(100, 0x1);       // 按下 @100
    s.push(150, 0x0);       // 松开 @150
    s.seed(175, 0x1, 777);  // seed 帧, 恶劣地带了边沿位 → 必须被跳过
    s.push(200, 0x1);       // 按下 @200
    const InputAnomalyScan scan = scanInputAnomalies(s.frames, 4, 100);
    expectRows("seed skipped", scan,
               {{0, 50, 100, InputAnomalyType::Disconnect},
                {0, 100, 100, InputAnomalyType::Rapid},
                {0, 50, 150, InputAnomalyType::Disconnect}});
    expectCounts("seed skipped", scan, 1, 2, 0);
    // 只有 seed 帧的会话: 一行都没有。
    FrameSeq onlySeed;
    onlySeed.seed(100, 0x1, 42);
    onlySeed.seed(200, 0x1, 43);
    expectRows("only seed", scanInputAnomalies(onlySeed.frames, 4, 100), {});
}

// ── 14. keyCount 之外的位被忽略 (按下与松开都一样) ──────────────────────
static void testBitsOutsideKeyCountIgnored() {
    FrameSeq s;  // keyCount = 2: bit 2/3 越界
    s.push(100, 0xC);
    s.push(110, 0x5);  // col 0 按下 @110
    s.push(120, 0x4);  // col 0 松开 @120
    const InputAnomalyScan scan = scanInputAnomalies(s.frames, 2, 20);
    expectRows("bits outside keyCount", scan,
               {{0, 10, 110, InputAnomalyType::Disconnect}});
    for (const InputAnomaly& row : scan.rows) {
        CHECK(row.column >= 0);
        CHECK(row.column < 2);
    }
    // 只有越界位的按下/松开: 一行都没有。
    FrameSeq high;
    high.push(100, 0x4);
    high.push(105, 0x0);
    high.push(110, 0x4);
    expectRows("only out-of-range bits", scanInputAnomalies(high.frames, 2, 20),
               {});
    // 7K 边界: bit 6 有效, bit 7 越界。
    FrameSeq edge;
    edge.push(100, 0x40);
    edge.push(110, 0x0);
    expectRows("7K bit 6 valid", scanInputAnomalies(edge.frames, 7, 20),
               {{6, 10, 100, InputAnomalyType::Disconnect}});
    FrameSeq beyond;
    beyond.push(100, 0x80);
    beyond.push(110, 0x0);
    expectRows("7K bit 7 ignored", scanInputAnomalies(beyond.frames, 7, 20), {});
}

// ── 15. rows 按 firstEventMs 稳定升序 ──────────────────────────────────
static void testRowsSortedByFirstEventMs() {
    FrameSeq s;  // 回放顺序里 col 0 的行在前, 但它的 firstEventMs 更晚
    s.push(300, 0x1);
    s.push(310, 0x0);  // col 0: 断触 firstEventMs 300
    s.push(100, 0x2);  // 时间回跳段的 col 1
    s.push(110, 0x0);  // col 1: 断触 firstEventMs 100
    expectRows("sorted by firstEventMs", scanInputAnomalies(s.frames, 4, 20),
               {{1, 10, 100, InputAnomalyType::Disconnect},
                {0, 10, 300, InputAnomalyType::Disconnect}});

    // 同 firstEventMs: 保持产生顺序 (同一帧内按列号)。
    FrameSeq same;
    same.push(500, 0x3);  // col 0 + col 1 同帧按下
    same.push(510, 0x0);  // 同帧松开
    expectRows("stable order", scanInputAnomalies(same.frames, 4, 20),
               {{0, 10, 500, InputAnomalyType::Disconnect},
                {1, 10, 500, InputAnomalyType::Disconnect}});
}

// ── 16. 兜底: 只有边沿掩码时折叠出绝对掩码再取两类边沿 ─────────────────
static void testEdgeOnlyFallback() {
    FrameSeq s;
    s.edges(100, 0x1, 0x0);  // 按下 @100
    s.edges(150, 0x0, 0x1);  // 松开 @150
    s.edges(200, 0x1, 0x0);  // 按下 @200
    s.edges(260, 0x0, 0x1);  // 松开 @260
    expectRows("folded alternating", scanInputAnomalies(s.frames, 4, 60),
               {{0, 50, 100, InputAnomalyType::Disconnect},
                {0, 50, 150, InputAnomalyType::Disconnect},
                {0, 60, 200, InputAnomalyType::Disconnect}});
    expectRows("folded alternating tight", scanInputAnomalies(s.frames, 4, 40),
               {});

    // 折叠路径同样跨列不配对。
    FrameSeq cross;
    cross.edges(100, 0x1, 0x0);
    cross.edges(110, 0x2, 0x0);
    cross.edges(120, 0x0, 0x3);
    expectRows("folded cross column", scanInputAnomalies(cross.frames, 4, 25),
               {{0, 20, 100, InputAnomalyType::Disconnect},
                {1, 10, 110, InputAnomalyType::Disconnect}});

    // 折叠路径的时间回退 → rewind。
    FrameSeq rewind;
    rewind.edges(200, 0x1, 0x0);
    rewind.edges(210, 0x0, 0x1);
    rewind.edges(100, 0x1, 0x0);
    expectRows("folded rewind", scanInputAnomalies(rewind.frames, 4, 10),
               {{0, 10, 200, InputAnomalyType::Disconnect},
                {0, -110, 210, InputAnomalyType::Rewind}});
    expectRows("folded rewind tight", scanInputAnomalies(rewind.frames, 4, 5),
               {{0, -110, 210, InputAnomalyType::Rewind}});
}

// ── 17. 空输入 / 非法 keyCount ─────────────────────────────────────────
static void testEmptyAndInvalidKeyCount() {
    std::vector<ReplayFrame> empty;
    const InputAnomalyScan emptyScan = scanInputAnomalies(empty, 4, 10);
    expectRows("empty", emptyScan, {});
    expectCounts("empty", emptyScan, 0, 0, 0);

    FrameSeq one;
    one.push(100, 0x1);
    expectRows("keyCount 0", scanInputAnomalies(one.frames, 0, 10), {});
    expectRows("keyCount -1", scanInputAnomalies(one.frames, -1, 10), {});
    // 单个事件没有可配对的旧事件。
    expectRows("single event", scanInputAnomalies(one.frames, 4, 100), {});
}

// ── 18. 三类同现 + counts 与 rows 自洽 ────────────────────────────────
static void testThreeTypesTogether() {
    FrameSeq s;
    s.raw(1000, 0x1, 0x1, 0x0);  // col 0 按下 @1000
    s.raw(1010, 0x1, 0x1, 0x0);  // col 0 再次按下 @1010 → rapid 10
    s.raw(1020, 0x0, 0x0, 0x1);  // col 0 松开 @1020 → disconnect 10
    s.raw(2000, 0x2, 0x2, 0x0);  // col 1 按下 @2000
    s.raw(2050, 0x0, 0x0, 0x2);  // col 1 松开 @2050 → disconnect 50
    s.raw(3000, 0x4, 0x4, 0x0);  // col 2 按下 @3000
    s.raw(2900, 0x4, 0x4, 0x0);  // col 2 再次按下 @2900 → 负间隔 rewind
    const InputAnomalyScan scan = scanInputAnomalies(s.frames, 4, 100);
    expectRows("three types", scan,
               {{0, 10, 1000, InputAnomalyType::Rapid},
                {0, 10, 1010, InputAnomalyType::Disconnect},
                {1, 50, 2000, InputAnomalyType::Disconnect},
                {2, -100, 3000, InputAnomalyType::Rewind}});
    expectCounts("three types", scan, 1, 2, 1);
    CHECK_EQ(scan.rows.size(),
             scan.rapidCount + scan.disconnectCount + scan.rewindCount);
}

// ── 19. threshold 查询参数解析 (HTTP 层 400 INVALID_THRESHOLD 的依据) ────
static void testThresholdParsing() {
    int value = -1;
    CHECK(parseInputAnomalyThreshold("10", value));
    CHECK_EQ(value, 10);
    CHECK(parseInputAnomalyThreshold("0", value));
    CHECK_EQ(value, 0);
    CHECK(parseInputAnomalyThreshold("100", value));
    CHECK_EQ(value, 100);
    CHECK(parseInputAnomalyThreshold("007", value));
    CHECK_EQ(value, 7);
    CHECK(!parseInputAnomalyThreshold("101", value));
    CHECK(!parseInputAnomalyThreshold("-1", value));
    CHECK(!parseInputAnomalyThreshold("", value));
    CHECK(!parseInputAnomalyThreshold("abc", value));
    CHECK(!parseInputAnomalyThreshold("10x", value));
    CHECK(!parseInputAnomalyThreshold(" 10", value));
    CHECK(!parseInputAnomalyThreshold("1.5", value));
    CHECK(!parseInputAnomalyThreshold("+5", value));
    CHECK(!parseInputAnomalyThreshold("99999999999999999999", value));
    // 解析失败不得改写 out: 调用方仍保留缺省 10。
    value = 10;
    CHECK(!parseInputAnomalyThreshold("nope", value));
    CHECK_EQ(value, 10);
}

// ── 20. JSON 类型名 (前端对接口径) ─────────────────────────────────────
static void testTypeName() {
    CHECK_EQ(std::strcmp(inputAnomalyTypeName(InputAnomalyType::Rapid), "rapid"),
             0);
    CHECK_EQ(std::strcmp(inputAnomalyTypeName(InputAnomalyType::Disconnect),
                         "disconnect"),
             0);
    CHECK_EQ(std::strcmp(inputAnomalyTypeName(InputAnomalyType::Rewind), "rewind"),
             0);
}

int main() {
    struct Case {
        const char* name;
        void (*fn)();
    } cases[] = {
        {"pressToReleaseDisconnect", testPressToReleaseDisconnect},
        {"releaseToPressDisconnect", testReleaseToPressDisconnect},
        {"sameKindPressRapid", testSameKindPressRapid},
        {"sameKindReleaseRapid", testSameKindReleaseRapid},
        {"rapidAcrossOppositeEvent", testRapidAcrossOppositeEvent},
        {"oneEventTwoRows", testOneEventTwoRows},
        {"thresholdBoundaryRapid", testThresholdBoundaryRapid},
        {"thresholdBoundaryDisconnect", testThresholdBoundaryDisconnect},
        {"zeroIntervalSameKind", testZeroIntervalSameKind},
        {"zeroIntervalOppositeKind", testZeroIntervalOppositeKind},
        {"eventPairingCount", testEventPairingCount},
        {"rewindOnlyOnce", testRewindOnlyOnce},
        {"seedFrameSkipped", testSeedFrameSkipped},
        {"bitsOutsideKeyCountIgnored", testBitsOutsideKeyCountIgnored},
        {"rowsSortedByFirstEventMs", testRowsSortedByFirstEventMs},
        {"edgeOnlyFallback", testEdgeOnlyFallback},
        {"emptyAndInvalidKeyCount", testEmptyAndInvalidKeyCount},
        {"threeTypesTogether", testThreeTypesTogether},
        {"thresholdParsing", testThresholdParsing},
        {"typeName", testTypeName},
    };
    for (const Case& c : cases) {
        const int before = g_failures;
        c.fn();
        std::printf("[%s] %s\n", g_failures == before ? "ok  " : "FAIL", c.name);
    }
    if (g_failures == 0) {
        std::printf("ALL TESTS PASSED (input anomalies)\n");
        return 0;
    }
    std::printf("%d FAILURES\n", g_failures);
    return 1;
}
