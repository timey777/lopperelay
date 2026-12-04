#pragma once
// 握手：证明"我知道这个密码"，并顺手谈出会话密钥。
//
// 四方消息，走的是任意一条 IByteChannel（真的 TCP 或自检用的内存管道）：
//
//   拨号方                                    监听方
//     ── HELLO  tag,id,name,platform,nonceA ──▶   比 tag，不对就**静默挂断**
//     ◀──────────── CHAL  nonceB ─────────────
//     ── PROOF HMAC(authKey,"dialer"... ) ────▶   验不过同样静默挂断
//     ◀──── OK  HMAC(authKey,"listener"...) ──
//
// 三条设计上的硬规定：
//   1. **密码和 authKey 从不上线**，线上只出现 nonce 和 HMAC。抓包也拿不到东西。
//   2. 验不过一律**不回包、直接关**。回一句"密码错误"就等于给攻击者一个
//      在线猜密码的探针，还能顺带确认"这台机器存在"。
//   3. 双向都要验：只验拨号方的话，中间人可以假冒监听方收文件。
//
// 会话密钥由 HKDF(authKey, salt=nonceA||nonceB) 拉出 128 字节，两个方向各 64。
// nonce 每次随机，所以同一个密码、同一对设备，每次的密钥都不一样。

#include <array>
#include <cstdint>
#include <string>

#include "crypto/seal.h"
#include "identity/identity.h"
#include "model/device.h"
#include "net/byte_channel.h"

namespace lopperelay {
namespace link {

enum class HandshakeRole {
    Dialer,    // 主动连过去的一方
    Listener,  // 被连的一方
};

// 名片：局域网里"我是谁"。tag 认身份，id 区分同一身份下的不同设备。
struct PeerCard {
    std::string tag;
    std::string id;
    std::string name;
    Platform    platform = Platform::Unknown;
};

// 握手失败的原因。只给己方日志看，**不发给对端**。
enum class HandshakeFailure {
    None = 0,
    Timeout,        // 对面没回话，或者半路断了
    WrongPassword,  // tag 不同 / HMAC 验不过 —— 对外一律当作"没这个人"
    SelfConnect,    // 连到了自己
    BadProtocol,    // 包格式不对（可能是别的程序占了端口）
    NoEntropy,      // 取不到随机数，宁可不握手
};

const char* HandshakeFailureText(HandshakeFailure failure);

struct SessionKeys {
    std::uint8_t sendKey[crypto::ISeal::kKeyLen] = {0};
    std::uint8_t recvKey[crypto::ISeal::kKeyLen] = {0};
    PeerCard     peer;  // 对面是谁，握手成功后填

    void Clear();
};

class Handshake {
public:
    Handshake(const Identity& identity, PeerCard self);

    // 在 channel 上跑完整流程。失败时 out 不被修改，原因见 failure()。
    bool Run(HandshakeRole role, net::IByteChannel& channel, SessionKeys* out);

    HandshakeFailure failure() const { return failure_; }

    // 单步超时：局域网内 3 秒足够；超过就是在跟一台掉线的机器聊天
    static constexpr int kStepTimeoutMs = 3000;

private:
    // 两个角色共用的部分（模板方法：流程固定，谁先说话由角色决定）
    std::string MakeProof(const char* who, const std::array<std::uint8_t, 16>& nonceA,
                          const std::array<std::uint8_t, 16>& nonceB,
                          const PeerCard& card) const;
    bool DeriveKeys(const std::array<std::uint8_t, 16>& nonceA,
                    const std::array<std::uint8_t, 16>& nonceB,
                    HandshakeRole role, SessionKeys* out) const;
    bool Fail(HandshakeFailure failure) const;

    const Identity& identity_;
    PeerCard        self_;
    mutable HandshakeFailure failure_ = HandshakeFailure::None;
};

}  // namespace link
}  // namespace lopperelay
