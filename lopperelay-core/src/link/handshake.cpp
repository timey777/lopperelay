#include "link/handshake.h"

#include <cstdlib>
#include <cstring>
#include <vector>

#include "crypto/hkdf.h"
#include "crypto/sha256.h"
#include "util/random.h"
#include "util/text.h"

namespace lopperelay {
namespace link {
namespace {

constexpr const char* kMagic = "RHS1";
constexpr const char* kProofContext = "lopperelay-handshake-v1";
constexpr const char* kSessionInfo = "lopperelay-session-v1";
constexpr std::size_t kNonceLen = 16;

int HexNibble(char c)
{
    if (c >= '0' && c <= '9') return c - '0';
    if (c >= 'a' && c <= 'f') return c - 'a' + 10;
    if (c >= 'A' && c <= 'F') return c - 'A' + 10;
    return -1;
}

bool ParseHex(const std::string& text, std::uint8_t* out, std::size_t len)
{
    if (out == nullptr || text.size() != len * 2) return false;
    for (std::size_t i = 0; i < len; ++i) {
        const int hi = HexNibble(text[i * 2]);
        const int lo = HexNibble(text[i * 2 + 1]);
        if (hi < 0 || lo < 0) return false;
        out[i] = static_cast<std::uint8_t>((hi << 4) | lo);
    }
    return true;
}

bool ConstantTimeEqual(const std::uint8_t* a, const std::uint8_t* b, std::size_t len)
{
    std::uint8_t diff = 0;
    for (std::size_t i = 0; i < len; ++i) diff |= static_cast<std::uint8_t>(a[i] ^ b[i]);
    return diff == 0;
}

// 拆帧：必须是 "RHS1\t<步骤>\t<剩余>"，步骤不对就当协议错
bool TakeStep(const std::string& frame, const char* step, std::string* rest)
{
    std::string prefix(kMagic);
    prefix += '\t';
    prefix += step;
    if (frame.size() < prefix.size() || frame.compare(0, prefix.size(), prefix) != 0) {
        return false;
    }
    if (frame.size() == prefix.size()) {
        rest->clear();
        return true;
    }
    if (frame[prefix.size()] != '\t') return false;
    *rest = frame.substr(prefix.size() + 1);
    return true;
}

// 按 tab 切指定个数的字段。tab 数量对不上就是格式不对（多一个 tab 也不认）。
bool SplitExact(const std::string& text, std::size_t expect, std::vector<std::string>* out)
{
    out->clear();
    std::size_t tabs = 0;
    for (std::size_t i = 0; i < text.size(); ++i) {
        if (text[i] == '\t') ++tabs;
    }
    if (tabs + 1 != expect) return false;

    std::size_t start = 0;
    for (std::size_t i = 0; i <= text.size(); ++i) {
        if (i == text.size() || text[i] == '\t') {
            out->push_back(text.substr(start, i - start));
            start = i + 1;
        }
    }
    return true;
}

// 只切一刀：head 是第一段，tail 是剩下的全部（用于 "mac\t名片" 这种尾段可含 tab 的帧）
bool SplitFirst(const std::string& text, std::string* head, std::string* tail)
{
    const std::size_t tab = text.find('\t');
    if (tab == std::string::npos) return false;
    *head = text.substr(0, tab);
    *tail = text.substr(tab + 1);
    return true;
}

// 名片在线上/在签名里的统一写法：tag \t id \t platform \t name
std::string CardString(const PeerCard& card)
{
    std::string text = card.tag;
    text += '\t';
    text += card.id;
    text += '\t';
    text += std::to_string(static_cast<int>(card.platform));
    text += '\t';
    text += util::SanitizeField(card.name, 48);
    return text;
}

bool ParseCard(const std::string& text, PeerCard* card)
{
    std::vector<std::string> fields;
    if (!SplitExact(text, 4, &fields)) return false;
    card->tag = fields[0];
    card->id = fields[1];
    card->platform = static_cast<Platform>(std::atoi(fields[2].c_str()));
    card->name = fields[3];
    return true;
}

}  // namespace

const char* HandshakeFailureText(HandshakeFailure failure)
{
    switch (failure) {
        case HandshakeFailure::None:          return "ok";
        case HandshakeFailure::Timeout:       return "对方没响应";
        case HandshakeFailure::WrongPassword: return "密码不同";
        case HandshakeFailure::SelfConnect:   return "连到了自己";
        case HandshakeFailure::BadProtocol:   return "对方不是 LoppeRelay（包格式不符）";
        case HandshakeFailure::NoEntropy:     return "取不到随机数";
    }
    return "未知";
}

void SessionKeys::Clear()
{
    crypto::Wipe(sendKey, sizeof(sendKey));
    crypto::Wipe(recvKey, sizeof(recvKey));
    peer = PeerCard();
}

Handshake::Handshake(const Identity& identity, PeerCard self)
    : identity_(identity)
    , self_(std::move(self))
{
}

bool Handshake::Fail(HandshakeFailure failure) const
{
    failure_ = failure;
    return false;
}

std::string Handshake::MakeProof(const char* who,
                                 const std::array<std::uint8_t, 16>& nonceA,
                                 const std::array<std::uint8_t, 16>& nonceB,
                                 const PeerCard& card) const
{
    // 签名内容 = 上下文 + 角色 + 两段 nonce + 名片。
    // 把角色和名片都签进去，中间人就不能把拨号方的证明挪去冒充监听方。
    std::string message = kProofContext;
    message += '\t';
    message += who;
    message += '\t';
    message += crypto::ToHex(nonceA.data(), nonceA.size());
    message += '\t';
    message += crypto::ToHex(nonceB.data(), nonceB.size());
    message += '\t';
    message += CardString(card);

    const std::array<std::uint8_t, 32>& key = identity_.authKey();
    std::uint8_t mac[32];
    crypto::HmacSha256(key.data(), key.size(), message.data(), message.size(), mac);
    const std::string hex = crypto::ToHex(mac, sizeof(mac));
    crypto::Wipe(mac, sizeof(mac));
    return hex;
}

bool Handshake::DeriveKeys(const std::array<std::uint8_t, 16>& nonceA,
                           const std::array<std::uint8_t, 16>& nonceB,
                           HandshakeRole role, SessionKeys* out) const
{
    if (out == nullptr) return false;

    std::uint8_t salt[32];
    std::memcpy(salt, nonceA.data(), nonceA.size());
    std::memcpy(salt + nonceA.size(), nonceB.data(), nonceB.size());

    std::uint8_t okm[128];
    const std::array<std::uint8_t, 32>& key = identity_.authKey();
    crypto::HkdfSha256(key.data(), key.size(), salt, sizeof(salt), kSessionInfo,
                       std::strlen(kSessionInfo), okm, sizeof(okm));

    // 两个方向各 64 字节，拨号方和监听方取法是镜像的
    const std::size_t sendOffset = (role == HandshakeRole::Dialer) ? 0 : 64;
    std::memcpy(out->sendKey, okm + sendOffset, crypto::ISeal::kKeyLen);
    std::memcpy(out->recvKey, okm + (64 - sendOffset), crypto::ISeal::kKeyLen);

    crypto::Wipe(okm, sizeof(okm));
    crypto::Wipe(salt, sizeof(salt));
    return true;
}

bool Handshake::Run(HandshakeRole role, net::IByteChannel& channel, SessionKeys* out)
{
    failure_ = HandshakeFailure::None;
    if (out == nullptr) return Fail(HandshakeFailure::BadProtocol);
    if (!identity_.valid()) return Fail(HandshakeFailure::WrongPassword);

    std::array<std::uint8_t, kNonceLen> nonceA{};
    std::array<std::uint8_t, kNonceLen> nonceB{};
    if (!util::FillRandom(nonceA.data(), nonceA.size())) {
        return Fail(HandshakeFailure::NoEntropy);
    }

    std::string frame;
    SessionKeys keys;

    if (role == HandshakeRole::Dialer) {
        std::string hello = kMagic;
        hello += "\tHELLO\t";
        hello += CardString(self_);
        hello += '\t';
        hello += crypto::ToHex(nonceA.data(), nonceA.size());
        if (!net::WriteFrame(channel, hello)) return Fail(HandshakeFailure::Timeout);

        if (!net::ReadFrame(channel, &frame, kStepTimeoutMs)) return Fail(HandshakeFailure::Timeout);
        std::string rest;
        if (!TakeStep(frame, "CHAL", &rest)) return Fail(HandshakeFailure::BadProtocol);
        if (!ParseHex(rest, nonceB.data(), nonceB.size())) return Fail(HandshakeFailure::BadProtocol);

        std::string proof = kMagic;
        proof += "\tPROOF\t";
        proof += MakeProof("dialer", nonceA, nonceB, self_);
        if (!net::WriteFrame(channel, proof)) return Fail(HandshakeFailure::Timeout);

        if (!net::ReadFrame(channel, &frame, kStepTimeoutMs)) return Fail(HandshakeFailure::Timeout);
        if (!TakeStep(frame, "OK", &rest)) return Fail(HandshakeFailure::BadProtocol);

        // OK 的格式：<mac>\t<对面名片>。名片也在签名里，改一个字就验不过。
        std::string macHex;
        std::string cardText;
        if (!SplitFirst(rest, &macHex, &cardText)) return Fail(HandshakeFailure::BadProtocol);

        PeerCard peer;
        if (!ParseCard(cardText, &peer)) return Fail(HandshakeFailure::BadProtocol);

        std::uint8_t received[32];
        std::uint8_t expected[32];
        if (!ParseHex(macHex, received, sizeof(received))) return Fail(HandshakeFailure::BadProtocol);
        if (!ParseHex(MakeProof("listener", nonceA, nonceB, peer), expected, sizeof(expected))) {
            return Fail(HandshakeFailure::BadProtocol);
        }
        if (!ConstantTimeEqual(received, expected, sizeof(expected))) {
            return Fail(HandshakeFailure::WrongPassword);
        }

        if (!DeriveKeys(nonceA, nonceB, role, &keys)) return Fail(HandshakeFailure::BadProtocol);
        keys.peer = peer;
    } else {
        if (!net::ReadFrame(channel, &frame, kStepTimeoutMs)) return Fail(HandshakeFailure::Timeout);
        std::string rest;
        if (!TakeStep(frame, "HELLO", &rest)) return Fail(HandshakeFailure::BadProtocol);

        std::vector<std::string> fields;
        if (!SplitExact(rest, 5, &fields)) return Fail(HandshakeFailure::BadProtocol);

        PeerCard peer;
        peer.tag = fields[0];
        peer.id = fields[1];
        peer.platform = static_cast<Platform>(std::atoi(fields[2].c_str()));
        peer.name = fields[3];
        if (!ParseHex(fields[4], nonceA.data(), nonceA.size())) {
            return Fail(HandshakeFailure::BadProtocol);
        }

        // tag 不对 = 不是同一个身份 = 当没收到。不回包，直接让对方超时。
        if (peer.tag != self_.tag) return Fail(HandshakeFailure::WrongPassword);
        if (peer.id == self_.id) return Fail(HandshakeFailure::SelfConnect);

        if (!util::FillRandom(nonceB.data(), nonceB.size())) {
            return Fail(HandshakeFailure::NoEntropy);
        }
        std::string challenge = kMagic;
        challenge += "\tCHAL\t";
        challenge += crypto::ToHex(nonceB.data(), nonceB.size());
        if (!net::WriteFrame(channel, challenge)) return Fail(HandshakeFailure::Timeout);

        if (!net::ReadFrame(channel, &frame, kStepTimeoutMs)) return Fail(HandshakeFailure::Timeout);
        if (!TakeStep(frame, "PROOF", &rest)) return Fail(HandshakeFailure::BadProtocol);

        std::uint8_t received[32];
        std::uint8_t expected[32];
        if (!ParseHex(rest, received, sizeof(received))) return Fail(HandshakeFailure::BadProtocol);
        if (!ParseHex(MakeProof("dialer", nonceA, nonceB, peer), expected, sizeof(expected))) {
            return Fail(HandshakeFailure::BadProtocol);
        }
        // 验不过：静默挂断，不发"认证失败"——
        // 那等于给猜密码的人一个探针，也等于确认"这台机器在线"。
        if (!ConstantTimeEqual(received, expected, sizeof(expected))) {
            return Fail(HandshakeFailure::WrongPassword);
        }

        std::string ok = kMagic;
        ok += "\tOK\t";
        ok += MakeProof("listener", nonceA, nonceB, self_);
        ok += '\t';
        ok += CardString(self_);
        if (!net::WriteFrame(channel, ok)) return Fail(HandshakeFailure::Timeout);

        if (!DeriveKeys(nonceA, nonceB, role, &keys)) return Fail(HandshakeFailure::BadProtocol);
        keys.peer = peer;
    }

    *out = keys;
    keys.Clear();  // 临时件用完就抹，密钥只留一份在 out 里
    return true;
}

}  // namespace link
}  // namespace lopperelay
