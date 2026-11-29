#include "mania/input_anomaly.h"

#include <algorithm>
#include <charconv>

namespace mra {
namespace {

// 单列状态: 同种通道 (按下/松开各记一次) + 紧邻通道 (上一个事件)。
struct ColumnEventState {
    bool hasPrevPress = false;
    int64_t lastPressMs = 0;
    bool hasPrevRelease = false;
    int64_t lastReleaseMs = 0;
    bool hasPrevEvent = false;
    int64_t lastEventMs = 0;
    bool lastEventWasPress = false;
};

// keyCount 位以内的合法掩码 (keyCount >= 32 时不再裁剪)。
uint32_t validBitMask(int keyCount) {
    if (keyCount >= 32) return 0xFFFFFFFFu;
    if (keyCount <= 0) return 0u;
    return (1u << keyCount) - 1u;
}

// 整份 frames 是否有任何非 seed 帧携带绝对掩码 (rawKeys != 0):
// 与 hit_matcher.cpp 的 hasAbsoluteMask 同口径。
bool hasAnyAbsoluteMask(const std::vector<ReplayFrame>& frames) {
    for (const ReplayFrame& frame : frames) {
        if (!frame.isSeedFrame && frame.rawKeys != 0) return true;
    }
    return false;
}

}  // namespace

InputAnomalyScan scanInputAnomalies(const std::vector<ReplayFrame>& frames,
                                    int keyCount, int thresholdMs) {
    InputAnomalyScan scan;
    if (keyCount <= 0) return scan;  // 没有列 => 没有事件

    const uint32_t validMask = validBitMask(keyCount);
    const bool useAbsoluteMask = hasAnyAbsoluteMask(frames);

    std::vector<ColumnEventState> columns(static_cast<size_t>(keyCount));
    uint32_t foldedMask = 0;   // 兜底模式: 折叠出的绝对掩码 (hit_matcher 口径)
    uint32_t prevRawKeys = 0;  // 绝对模式: 仅用于边沿掩码缺失时的求差兜底

    // 两条通道各自比较, 同一事件可同时产出一条 Rapid 与一条 Disconnect/Rewind。
    auto handleEvent = [&](int column, int64_t timeMs, bool isRelease) {
        ColumnEventState& state = columns[static_cast<size_t>(column)];

        // ---- 1. 同种通道: 上一次同类事件 -> Rapid (负间隔在这里不计) ----
        bool& hasSame = isRelease ? state.hasPrevRelease : state.hasPrevPress;
        int64_t& lastSameMs = isRelease ? state.lastReleaseMs : state.lastPressMs;
        if (hasSame) {
            const int64_t intervalMs = timeMs - lastSameMs;
            if (intervalMs >= 0 && intervalMs <= thresholdMs) {
                scan.rows.push_back(InputAnomaly{column, intervalMs, lastSameMs,
                                                 InputAnomalyType::Rapid});
                ++scan.rapidCount;
            }
        }
        hasSame = true;
        lastSameMs = timeMs;

        // ---- 2. 紧邻通道: 紧挨着的前一个事件 -> Rewind / Disconnect ----
        if (state.hasPrevEvent) {
            const int64_t intervalMs = timeMs - state.lastEventMs;
            if (intervalMs < 0) {
                // 时间回退: 每个事件最多一条 rewind, 负值原样, 与阈值无关。
                scan.rows.push_back(InputAnomaly{column, intervalMs,
                                                 state.lastEventMs,
                                                 InputAnomalyType::Rewind});
                ++scan.rewindCount;
            } else if (intervalMs <= thresholdMs &&
                       state.lastEventWasPress == isRelease) {
                // 异种: 前一个是按下且本次松开, 或前一个是松开且本次按下。
                scan.rows.push_back(InputAnomaly{column, intervalMs,
                                                 state.lastEventMs,
                                                 InputAnomalyType::Disconnect});
                ++scan.disconnectCount;
            }
            // 同种且非负: 由同种通道负责 (不在这条通道出结果)。
            // 超阈值: 不入结果, 但 prev 照常推进。
        }
        state.hasPrevEvent = true;
        state.lastEventMs = timeMs;
        state.lastEventWasPress = !isRelease;
    };

    for (const ReplayFrame& frame : frames) {
        if (frame.isSeedFrame) continue;  // 种子帧不是帧: 不产生事件, 不动状态

        uint32_t pressMask = 0;
        uint32_t releaseMask = 0;
        if (useAbsoluteMask) {
            // 生产路径: .osr 的 X 字段就是绝对掩码, decodeReplayFrames 已经算好
            // keyDownMask / keyUpMask。手工构造的帧可能只填 rawKeys, 这时用相邻帧
            // 求差补上 (两者一致时不会重复: 已有边沿掩码时不再取差)。
            pressMask = frame.keyDownMask & validMask;
            releaseMask = frame.keyUpMask & validMask;
            if (pressMask == 0)
                pressMask = frame.rawKeys & ~prevRawKeys & validMask;
            if (releaseMask == 0)
                releaseMask = prevRawKeys & ~frame.rawKeys & validMask;
            prevRawKeys = frame.rawKeys;
        } else {
            const uint32_t prevFolded = foldedMask;
            foldedMask =
                (foldedMask | frame.keyDownMask) & ~frame.keyUpMask;
            pressMask = foldedMask & ~prevFolded & validMask;    // 0→1
            releaseMask = prevFolded & ~foldedMask & validMask;  // 1→0
        }
        if ((pressMask | releaseMask) == 0) continue;

        // 同一列不可能同帧既按下又松开, 两类边沿按列各自推进事件流。
        for (int column = 0; column < keyCount; ++column) {
            const uint32_t bit = 1u << column;
            if ((pressMask & bit) != 0) handleEvent(column, frame.timeMs, false);
            if ((releaseMask & bit) != 0) handleEvent(column, frame.timeMs, true);
        }
    }

    // firstEventMs 升序; stable 保证同值行保持产生顺序。
    std::stable_sort(scan.rows.begin(), scan.rows.end(),
                     [](const InputAnomaly& a, const InputAnomaly& b) {
                         return a.firstEventMs < b.firstEventMs;
                     });
    return scan;
}

const char* inputAnomalyTypeName(InputAnomalyType type) {
    switch (type) {
        case InputAnomalyType::Rapid: return "rapid";
        case InputAnomalyType::Disconnect: return "disconnect";
        case InputAnomalyType::Rewind: return "rewind";
    }
    return "rapid";
}

bool parseInputAnomalyThreshold(const std::string& raw, int& out) {
    if (raw.empty()) return false;
    const char* first = raw.data();
    const char* last = raw.data() + raw.size();
    int value = 0;
    // from_chars 不接受前导空白/加号, 也不接受尾随字符 => 严格整数。
    const std::from_chars_result parsed = std::from_chars(first, last, value);
    if (parsed.ec != std::errc() || parsed.ptr != last) return false;
    if (value < 0 || value > 100) return false;
    out = value;
    return true;
}

}  // namespace mra
