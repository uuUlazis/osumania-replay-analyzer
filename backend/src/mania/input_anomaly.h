#pragma once
// 输入异常检索 (0.1.5, 后端部分): 每列有两条比较通道 ——
//   * 同种通道 (连击): 上一次按下 → 本次按下 / 上一次松开 → 本次松开,
//     允许中间隔着反向事件; 间隔 <= 阈值 => Rapid。
//   * 紧邻通道 (断触 / 时间回退): 该列紧挨着的前一个事件 → 本次事件;
//     异种且间隔 <= 阈值 => Disconnect, 间隔 < 0 => Rewind。
// 同一个事件可能同时产出两条行 (一条 Rapid + 一条 Disconnect), 两者独立计数。
//
// 口径 (逐条对应用户定案 v3.1, 只做纯函数, 不碰判定):
//   * 只扫非 seed 帧 (isSeedFrame == true 的帧是 "-12345|x|y|seed" 哨兵,
//     直接跳过: 既不产生事件, 也不推进列内任何状态)。
//   * 每帧产出两类边沿 (bit c = 第 c 列, 只认 c < keyCount):
//       按下 = keyDownMask 的 0→1 位, 松开 = keyUpMask 的 1→0 位。
//     若整份 frames 里没有任何非 seed 帧带绝对掩码 (rawKeys != 0), 说明是手工
//     构造的边沿掩码, 按 mania/hit_matcher.cpp 的兜底口径先用
//     (folded | keyDownMask) & ~keyUpMask 折叠出绝对掩码, 再取它的 0→1 / 1→0
//     边沿。真实解码路径 (decodeReplayFrames) 一定填 rawKeys, 故兜底不影响回放。
//   * 每列状态: lastPressTime / lastReleaseTime (同种通道) +
//     lastEventTime / lastEventIsPress (紧邻通道)。
//   * 同种通道: 间隔 = 本次时间 - 该同种上一次事件时间;
//       0 <= 间隔 <= 阈值 => Rapid (firstEventMs = 该同种上一次事件时间);
//       间隔 < 0 不在这条通道计 (见紧邻通道的 Rewind)。
//   * 紧邻通道: 间隔 = 本次时间 - 紧邻前一个事件时间;
//       间隔 < 0 => Rewind (每个事件最多一条, 负值原样, 与阈值无关);
//       异种 (按下→松开 / 松开→按下) 且 0 <= 间隔 <= 阈值 => Disconnect;
//       同种且非负 => 不在这条通道出结果 (那是同种通道的 Rapid)。
//   * 两条通道的 prev 都无条件推进 (超阈值不入表也推进)。
//   * rows 按 firstEventMs 升序稳定排序; 同一事件产出两条行时 Rapid 先入表,
//     故 firstEventMs 相同时稳定排序保持 "先产生的行在前"。
//   * column 是 0 起始的回放 bit 索引 (前端显示时 +1)。
#include "replay/replay_frames.h"

#include <cstddef>
#include <cstdint>
#include <string>
#include <vector>

namespace mra {

enum class InputAnomalyType { Rapid, Disconnect, Rewind };

struct InputAnomaly {
    int column = 0;           // 0 起始的 replay bit 索引 (前端显示 +1)
    int64_t intervalMs = 0;   // 该通道的两次事件间隔
    int64_t firstEventMs = 0; // 该通道比较的旧事件时间
    InputAnomalyType type = InputAnomalyType::Rapid;
};

struct InputAnomalyScan {
    std::vector<InputAnomaly> rows;
    size_t rapidCount = 0;
    size_t disconnectCount = 0;
    size_t rewindCount = 0;
};

// thresholdMs 由调用方保证落在 0..100 (HTTP 层校验), 两条通道共用同一个阈值。
InputAnomalyScan scanInputAnomalies(const std::vector<ReplayFrame>& frames,
                                    int keyCount, int thresholdMs);

// JSON 用的类型名: "rapid" / "disconnect" / "rewind"。
const char* inputAnomalyTypeName(InputAnomalyType type);

// GET /api/analysis/{sid}/input-anomalies 的 threshold 查询参数:
// 严格十进制整数且 0..100 (含端点) 才返回 true (缺参数由调用方给缺省 20)。
bool parseInputAnomalyThreshold(const std::string& raw, int& out);

}  // namespace mra
