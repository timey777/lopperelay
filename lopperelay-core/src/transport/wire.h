#pragma once
// 传输协议：一条已认证会话上跑的几种消息。
//
// 为什么是二进制而不是 JSON：数据块要占绝对多数，base64 会白白多 33% 流量，
// 也多的是一次编码一次解码。头部字段仍然简单到能手工解析。
//
// 消息 = [1 字节类型][负载]，各类型的负载见下面的 Encode/Decode。
// 一条消息必须能塞进 net::kMaxFrameSize（1 MiB），所以数据块固定 64 KiB。
//
//   Q Request 请求发送（id / 名字 / 大小）—— 共享组要先问过对方，同意了才真的发
//   P Permit  同意/拒绝（id / 同意与否 / 原因）
//   O Offer   我要给你一个文件（id / 名字 / 大小）
//   D Data    一块内容（id / 偏移 / 字节）—— 偏移必须等于已收字节数，否则直接中止
//   E End     发完了（id / 整个文件的 SHA-256），接收端比对后才算收到
//   A Ack     回执（id / 成功与否 / 原因）
//   X Abort   不发了（id / 原因）
//   C Clip    剪贴板（种类 / 文本）
//   M MicOn   手机开始推麦克风流（流 id / 采样率）
//   N MicPcm  一段 μ-law 音频（流 id / 序号 / 字节）
//   F MicOff  麦克风流结束（流 id）
//
// Request/Permit 是 Offer 之前的一层"握手"：只有 requireConfirm 的会话才走。
// 免确认的会话（自建组）直接发 Offer，行为与加这两条消息之前完全一样。

#include <cstddef>
#include <cstdint>
#include <string>

namespace lopperelay {
namespace transport {

constexpr std::size_t kDataChunk = 64u * 1024;  // 单块大小，加密后会涨一点，仍在帧上限内

enum class MsgType : std::uint8_t {
    Request = 'Q',
    Permit  = 'P',
    Offer   = 'O',
    Data    = 'D',
    End     = 'E',
    Ack     = 'A',
    Abort   = 'X',
    Clip    = 'C',
    MicOn   = 'M',
    MicPcm  = 'N',
    MicOff  = 'F',
};

enum class ClipKind : std::uint8_t {
    Text = 1,
    Link = 2,
};

// 一条消息只看类型，不做完整解析（接收端先判类型再决定怎么解）
MsgType PeekType(const std::string& message);

// ── 文件 ──
struct FileOffer {
    std::string id;
    std::string name;
    std::uint64_t size = 0;
};

// Request 和 Offer 负载相同（id/名字/大小），但类型不同：Request 是"能不能发"，
// Offer 是"开始发了"。分开编码，接收端按类型分派，不会把请求当成数据。
bool EncodeRequest(const FileOffer& offer, std::string* out);
bool DecodeRequest(const std::string& message, FileOffer* out);

bool EncodePermit(const std::string& id, bool ok, const std::string& reason, std::string* out);
bool DecodePermit(const std::string& message, std::string* id, bool* ok, std::string* reason);

bool EncodeOffer(const FileOffer& offer, std::string* out);
bool DecodeOffer(const std::string& message, FileOffer* out);

bool EncodeData(const std::string& id, std::uint64_t offset,
                const void* data, std::size_t len, std::string* out);
bool DecodeData(const std::string& message, std::string* id, std::uint64_t* offset,
                std::string* chunk);

// digest 是 32 字节 SHA-256；传 nullptr 表示对端不校验
bool EncodeEnd(const std::string& id, const std::uint8_t* digest, std::string* out);
bool DecodeEnd(const std::string& message, std::string* id, std::uint8_t* digest /*32B*/);

bool EncodeAck(const std::string& id, bool ok, const std::string& reason, std::string* out);
bool DecodeAck(const std::string& message, std::string* id, bool* ok, std::string* reason);

bool EncodeAbort(const std::string& id, const std::string& reason, std::string* out);
bool DecodeAbort(const std::string& message, std::string* id, std::string* reason);

// ── 剪贴板 ──
struct ClipMessage {
    ClipKind    kind = ClipKind::Text;
    std::string text;
    // 界面输入框里手动发的一条（不是剪贴板自动同步）。
    // 接收端据此决定「同步开关关着也收」：用户明确点了发送，不能因为开关被静默丢掉。
    // 编码在正文之后追加一个字节，旧版本读到 text 就收尾、会忽略它。
    bool        manual = false;
};

bool EncodeClip(const ClipMessage& clip, std::string* out);
bool DecodeClip(const std::string& message, ClipMessage* out);

// ── 麦克风音频流 ──
struct MicOnMessage {
    std::string id;          // 一次推流的唯一标识，关流时带回同一个
    std::uint32_t sampleRate = 8000;
};
bool EncodeMicOn(const MicOnMessage& on, std::string* out);
bool DecodeMicOn(const std::string& message, MicOnMessage* out);

struct MicPcmMessage {
    std::string   id;
    std::uint32_t seq = 0;   // 单调递增，接收端据此丢重复/乱序
    std::string   ulaw;      // G.711 μ-law 字节，一个字节一个采样点
};
bool EncodeMicPcm(const MicPcmMessage& pcm, std::string* out);
bool DecodeMicPcm(const std::string& message, MicPcmMessage* out);

bool EncodeMicOff(const std::string& id, std::string* out);
bool DecodeMicOff(const std::string& message, std::string* out);

std::string MakeMicStreamId();

}  // namespace transport
}  // namespace lopperelay
