#include "transport/wire.h"

#include <cstdio>
#include <cstring>
#include <utility>

#include "util/random.h"

namespace lopperelay {
namespace transport {
namespace {

void PutU32(std::string* out, std::uint32_t v)
{
    char b[4];
    b[0] = static_cast<char>(v >> 24);
    b[1] = static_cast<char>(v >> 16);
    b[2] = static_cast<char>(v >> 8);
    b[3] = static_cast<char>(v);
    out->append(b, 4);
}

void PutU64(std::string* out, std::uint64_t v)
{
    PutU32(out, static_cast<std::uint32_t>(v >> 32));
    PutU32(out, static_cast<std::uint32_t>(v & 0xFFFFFFFFu));
}

void PutStr(std::string* out, const std::string& s)
{
    PutU32(out, static_cast<std::uint32_t>(s.size()));
    out->append(s);
}

// 顺序读的小游标：任何一步越界就整条失败，绝不"读到一半当成功"。
//
// 注意它**持有字符串的副本**：过去写的是 const std::string&，而调用处是
// `Reader r(message.substr(1));` —— substr 产生的临时量在语句结束就销毁了，
// 引用立刻悬空，读出来的东西是运气。改成值以后，这类调用怎么写都不会错。
class Reader {
public:
    explicit Reader(std::string data) : data_(std::move(data)) {}

    bool U32(std::uint32_t* v)
    {
        if (pos_ + 4 > data_.size()) return false;
        *v = (static_cast<std::uint32_t>(Byte(pos_)) << 24) |
             (static_cast<std::uint32_t>(Byte(pos_ + 1)) << 16) |
             (static_cast<std::uint32_t>(Byte(pos_ + 2)) << 8) |
             static_cast<std::uint32_t>(Byte(pos_ + 3));
        pos_ += 4;
        return true;
    }

    bool U64(std::uint64_t* v)
    {
        std::uint32_t hi = 0, lo = 0;
        if (!U32(&hi) || !U32(&lo)) return false;
        *v = (static_cast<std::uint64_t>(hi) << 32) | lo;
        return true;
    }

    bool Str(std::string* s)
    {
        std::uint32_t len = 0;
        if (!U32(&len)) return false;
        if (pos_ + len > data_.size()) return false;
        s->assign(data_, pos_, len);
        pos_ += len;
        return true;
    }

    bool Bytes(void* dst, std::size_t len)
    {
        if (pos_ + len > data_.size()) return false;
        if (dst != nullptr && len > 0) std::memcpy(dst, data_.data() + pos_, len);
        pos_ += len;
        return true;
    }

    // 还剩多少字节：可选字段靠它判断"对面是不是新版本"
    std::size_t Remaining() const { return data_.size() - pos_; }

    bool Rest(std::string* s) const
    {
        s->assign(data_, pos_, data_.size() - pos_);
        return true;
    }

    std::size_t pos() const { return pos_; }

private:
    unsigned char Byte(std::size_t i) const { return static_cast<unsigned char>(data_[i]); }

    std::string data_;
    std::size_t pos_ = 0;
};

}  // namespace

MsgType PeekType(const std::string& message)
{
    if (message.empty()) return static_cast<MsgType>(0);
    return static_cast<MsgType>(static_cast<unsigned char>(message[0]));
}

// ─────────────────────────── Request / Permit ───────────────────────────

// Request 的负载与 Offer 完全一致，只是类型字节不同：
// 这样接收端可以不重复解析逻辑，也不必担心两者的字段会漂移。
namespace {
bool EncodeOfferLike(MsgType type, const FileOffer& offer, std::string* out)
{
    if (out == nullptr) return false;
    std::string body;
    PutStr(&body, offer.id);
    PutStr(&body, offer.name);
    PutU64(&body, offer.size);
    out->clear();
    out->push_back(static_cast<char>(type));
    out->append(body);
    return true;
}

bool DecodeOfferLike(MsgType type, const std::string& message, FileOffer* out)
{
    if (out == nullptr || PeekType(message) != type) return false;
    Reader r(message.substr(1));
    if (!r.Str(&out->id) || !r.Str(&out->name) || !r.U64(&out->size)) return false;
    return !out->id.empty() && !out->name.empty();
}
}  // namespace

bool EncodeRequest(const FileOffer& offer, std::string* out)
{
    return EncodeOfferLike(MsgType::Request, offer, out);
}

bool DecodeRequest(const std::string& message, FileOffer* out)
{
    return DecodeOfferLike(MsgType::Request, message, out);
}

bool EncodePermit(const std::string& id, bool ok, const std::string& reason, std::string* out)
{
    if (out == nullptr) return false;
    std::string body;
    PutStr(&body, id);
    body.push_back(ok ? 1 : 0);
    PutStr(&body, reason);
    out->clear();
    out->push_back(static_cast<char>(MsgType::Permit));
    out->append(body);
    return true;
}

bool DecodePermit(const std::string& message, std::string* id, bool* ok, std::string* reason)
{
    if (PeekType(message) != MsgType::Permit) return false;
    Reader r(message.substr(1));
    if (!r.Str(id)) return false;
    char flag = 0;
    if (!r.Bytes(&flag, 1)) return false;
    if (ok != nullptr) *ok = (flag != 0);
    std::string why;
    if (!r.Str(&why)) why.clear();
    if (reason != nullptr) *reason = why;
    return true;
}

// ─────────────────────────── Offer ───────────────────────────

bool EncodeOffer(const FileOffer& offer, std::string* out)
{
    return EncodeOfferLike(MsgType::Offer, offer, out);
}

bool DecodeOffer(const std::string& message, FileOffer* out)
{
    return DecodeOfferLike(MsgType::Offer, message, out);
}

// ─────────────────────────── Data ───────────────────────────

bool EncodeData(const std::string& id, std::uint64_t offset,
                const void* data, std::size_t len, std::string* out)
{
    if (out == nullptr) return false;
    if (len > 0 && data == nullptr) return false;

    out->clear();
    out->reserve(1 + 4 + id.size() + 8 + len);
    out->push_back(static_cast<char>(MsgType::Data));
    PutStr(out, id);
    PutU64(out, offset);
    if (len > 0) out->append(static_cast<const char*>(data), len);
    return true;
}

bool DecodeData(const std::string& message, std::string* id, std::uint64_t* offset,
                std::string* chunk)
{
    if (PeekType(message) != MsgType::Data) return false;
    Reader r(message.substr(1));
    if (!r.Str(id) || !r.U64(offset)) return false;
    if (id->empty()) return false;
    return r.Rest(chunk);
}

// ─────────────────────────── End / Ack / Abort ───────────────────────────

bool EncodeEnd(const std::string& id, const std::uint8_t* digest, std::string* out)
{
    std::string body;
    PutStr(&body, id);
    body.push_back(digest != nullptr ? 1 : 0);
    if (digest != nullptr) body.append(reinterpret_cast<const char*>(digest), 32);

    out->clear();
    out->push_back(static_cast<char>(MsgType::End));
    out->append(body);
    return true;
}

bool DecodeEnd(const std::string& message, std::string* id, std::uint8_t* digest)
{
    if (PeekType(message) != MsgType::End) return false;
    Reader r(message.substr(1));
    if (!r.Str(id)) return false;

    char has = 0;
    if (!r.Bytes(&has, 1)) return false;
    if (has == 0) {
        if (digest != nullptr) std::memset(digest, 0, 32);
        return true;
    }

    std::uint8_t tmp[32];
    if (!r.Bytes(tmp, sizeof(tmp))) return false;
    if (digest != nullptr) std::memcpy(digest, tmp, sizeof(tmp));
    return true;
}

bool EncodeAck(const std::string& id, bool ok, const std::string& reason, std::string* out)
{
    std::string body;
    PutStr(&body, id);
    body.push_back(ok ? 1 : 0);
    PutStr(&body, reason);

    out->clear();
    out->push_back(static_cast<char>(MsgType::Ack));
    out->append(body);
    return true;
}

bool DecodeAck(const std::string& message, std::string* id, bool* ok, std::string* reason)
{
    if (PeekType(message) != MsgType::Ack) return false;
    Reader r(message.substr(1));
    if (!r.Str(id)) return false;

    char flag = 0;
    if (!r.Bytes(&flag, 1)) return false;
    if (ok != nullptr) *ok = (flag != 0);

    std::string why;
    if (!r.Str(&why)) why.clear();
    if (reason != nullptr) *reason = why;
    return true;
}

bool EncodeAbort(const std::string& id, const std::string& reason, std::string* out)
{
    std::string body;
    PutStr(&body, id);
    PutStr(&body, reason);

    out->clear();
    out->push_back(static_cast<char>(MsgType::Abort));
    out->append(body);
    return true;
}

bool DecodeAbort(const std::string& message, std::string* id, std::string* reason)
{
    if (PeekType(message) != MsgType::Abort) return false;
    Reader r(message.substr(1));
    if (!r.Str(id)) return false;
    std::string why;
    if (!r.Str(&why)) why.clear();
    if (reason != nullptr) *reason = why;
    return true;
}

// ─────────────────────────── 剪贴板 ───────────────────────────

bool EncodeClip(const ClipMessage& clip, std::string* out)
{
    std::string body;
    body.push_back(static_cast<char>(clip.kind));
    PutStr(&body, clip.text);
    // manual 放在末尾：旧版本 DecodeClip 读完 text 就返回，尾部多一个字节不影响它
    body.push_back(clip.manual ? 1 : 0);

    out->clear();
    out->push_back(static_cast<char>(MsgType::Clip));
    out->append(body);
    return true;
}

bool DecodeClip(const std::string& message, ClipMessage* out)
{
    if (out == nullptr || PeekType(message) != MsgType::Clip) return false;
    const std::string body = message.substr(1);
    if (body.empty()) return false;
    out->kind = static_cast<ClipKind>(static_cast<unsigned char>(body[0]));
    Reader r(body.substr(1));
    out->manual = false;
    if (!r.Str(&out->text)) return false;
    // 老版本发的消息没有这个字节：保持 manual=false（普通自动同步）
    if (r.Remaining() >= 1) {
        std::uint8_t flag = 0;
        if (r.Bytes(&flag, 1)) out->manual = (flag != 0);
    }
    return true;
}

// ─────────────────────────── 麦克风音频流 ───────────────────────────

std::string MakeMicStreamId()
{
    char buf[24];
    std::snprintf(buf, sizeof(buf), "m%016llx",
                  static_cast<unsigned long long>(util::RandomU64()));
    return buf;
}

bool EncodeMicOn(const MicOnMessage& on, std::string* out)
{
    if (out == nullptr || on.id.empty()) return false;
    std::string body;
    PutStr(&body, on.id);
    PutU32(&body, on.sampleRate);
    out->clear();
    out->push_back(static_cast<char>(MsgType::MicOn));
    out->append(body);
    return true;
}

bool DecodeMicOn(const std::string& message, MicOnMessage* out)
{
    if (out == nullptr || PeekType(message) != MsgType::MicOn) return false;
    Reader r(message.substr(1));
    if (!r.Str(&out->id) || out->id.empty()) return false;
    std::uint32_t rate = 0;
    if (!r.U32(&rate)) return false;
    out->sampleRate = rate;
    return true;
}

bool EncodeMicPcm(const MicPcmMessage& pcm, std::string* out)
{
    if (out == nullptr || pcm.id.empty()) return false;
    std::string body;
    PutStr(&body, pcm.id);
    PutU32(&body, pcm.seq);
    PutStr(&body, pcm.ulaw);
    out->clear();
    out->push_back(static_cast<char>(MsgType::MicPcm));
    out->append(body);
    return true;
}

bool DecodeMicPcm(const std::string& message, MicPcmMessage* out)
{
    if (out == nullptr || PeekType(message) != MsgType::MicPcm) return false;
    Reader r(message.substr(1));
    if (!r.Str(&out->id) || out->id.empty()) return false;
    if (!r.U32(&out->seq)) return false;
    if (!r.Str(&out->ulaw)) return false;
    return true;
}

bool EncodeMicOff(const std::string& id, std::string* out)
{
    if (out == nullptr || id.empty()) return false;
    std::string body;
    PutStr(&body, id);
    out->clear();
    out->push_back(static_cast<char>(MsgType::MicOff));
    out->append(body);
    return true;
}

bool DecodeMicOff(const std::string& message, std::string* out)
{
    if (out == nullptr || PeekType(message) != MsgType::MicOff) return false;
    Reader r(message.substr(1));
    if (!r.Str(out) || out->empty()) return false;
    return true;
}

}  // namespace transport
}  // namespace lopperelay
