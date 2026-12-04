// 连接层自检：加密原语 → 密封 → 握手 → 加密通道 → 真实 TCP 回环。
//
// 顺序就是依赖顺序：下面的测试用上面的东西，出错时第一个失败的地方就是病灶。
// 单独成文件的原因：这一层要开线程、开端口，和 selftest.cpp 里的纯函数向量不是一类。

#include <atomic>
#include <cstring>
#include <memory>
#include <string>
#include <thread>

#include "crypto/chacha20.h"
#include "crypto/hkdf.h"
#include "crypto/seal.h"
#include "crypto/sha256.h"
#include "identity/identity.h"
#include "link/handshake.h"
#include "link/peer_link.h"
#include "link/secure_channel.h"
#include "net/byte_channel.h"
#include "net/tcp_channel.h"
#include "util/random.h"
#include "selftest.h"

namespace lopperelay {
namespace {

using crypto::ToHex;
using link::Handshake;
using link::HandshakeFailure;
using link::HandshakeRole;
using link::PeerCard;
using link::SessionKeys;

// 身份派生要跑 12 万次 PBKDF2（约 0.1 秒），所以整个自检只算两次，大家共用
const Identity& Alice()
{
    static const Identity identity = Identity::FromPassword("coffee-blue-cat");
    return identity;
}

const Identity& Bob()  // 另一个密码 = 另一个身份
{
    static const Identity identity = Identity::FromPassword("coffee-blue-cat-but-other");
    return identity;
}

PeerCard Card(const Identity& identity, const std::string& id, const std::string& name)
{
    PeerCard card;
    card.tag = identity.tag();
    card.id = id;
    card.name = name;
    card.platform = Platform::Windows;
    return card;
}

struct ChannelPair {
    std::unique_ptr<net::MemoryChannel> a;
    std::unique_ptr<net::MemoryChannel> b;
};

ChannelPair MakePair()
{
    net::MemoryChannel* a = nullptr;
    net::MemoryChannel* b = nullptr;
    net::MemoryChannel::MakePair(&a, &b);
    ChannelPair pair;
    pair.a.reset(a);
    pair.b.reset(b);
    return pair;
}

bool Fail(std::string* report, const std::string& text)
{
    if (report) *report = text;
    return false;
}

// ───────────────────────── 1. ChaCha20（RFC 8439 §2.4.2）─────────────────────────
bool TestChaCha20(std::string* report)
{
    std::uint8_t key[32];
    for (int i = 0; i < 32; ++i) key[i] = static_cast<std::uint8_t>(i);
    const std::uint8_t nonce[12] = {0, 0, 0, 0, 0, 0, 0, 0x4a, 0, 0, 0, 0};

    const char* plain =
        "Ladies and Gentlemen of the class of '99: If I could offer you only one tip "
        "for the future, sunscreen would be it.";
    const std::size_t len = std::strlen(plain);
    std::uint8_t out[200];

    crypto::ChaCha20Xor(key, nonce, 1, reinterpret_cast<const std::uint8_t*>(plain), out, len);

    const std::string head = ToHex(out, 32);
    const std::string want = "6e2e359a2568f98041ba0728dd0d6981e97e7aec1d4360c20a27afccfd9fae0b";
    if (head != want) return Fail(report, "ChaCha20 密文对不上标准向量：" + head);

    // 异或两次应当回到明文
    std::uint8_t back[200];
    crypto::ChaCha20Xor(key, nonce, 1, out, back, len);
    if (std::memcmp(back, plain, len) != 0) return Fail(report, "ChaCha20 解密回不到明文");
    return true;
}

// ───────────────────────── 2. HKDF（RFC 5869 用例 1）─────────────────────────
bool TestHkdf(std::string* report)
{
    std::uint8_t ikm[22];
    std::memset(ikm, 0x0b, sizeof(ikm));
    const std::uint8_t salt[13] = {0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06,
                                   0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c};
    const std::uint8_t info[10] = {0xf0, 0xf1, 0xf2, 0xf3, 0xf4,
                                   0xf5, 0xf6, 0xf7, 0xf8, 0xf9};

    std::uint8_t okm[42];
    crypto::HkdfSha256(ikm, sizeof(ikm), salt, sizeof(salt), info, sizeof(info),
                       okm, sizeof(okm));

    const std::string got = ToHex(okm, sizeof(okm));
    const std::string want =
        "3cb25f25faacd57a90434f64d0362f2a"
        "2d2d0a90cf1a5a4c5db02d56ecc4c5bf"
        "34007208d5b887185865";
    if (got != want) return Fail(report, "HKDF 输出对不上标准向量：" + got);
    return true;
}

// ───────────────────── 3. 密封：往返、改一个字节、序号错位 ─────────────────────
bool TestSeal(std::string* report)
{
    std::uint8_t key[crypto::ISeal::kKeyLen];
    for (std::size_t i = 0; i < sizeof(key); ++i) key[i] = static_cast<std::uint8_t>(i * 7 + 1);

    crypto::ChaCha20HmacSeal seal;
    const std::string plain = "发件箱里有一个 2.4 MB 的 PDF";

    std::string sealed;
    if (!seal.Seal(key, 7, plain.data(), plain.size(), &sealed)) {
        return Fail(report, "密封失败");
    }
    std::string opened;
    if (!seal.Open(key, 7, sealed, &opened) || opened != plain) {
        return Fail(report, "开封后内容不一致");
    }

    // 改一个字节 → 必须验不过
    std::string tampered = sealed;
    tampered[12] = static_cast<char>(tampered[12] ^ 0x01);
    if (seal.Open(key, 7, tampered, &opened)) {
        return Fail(report, "密文被改动却仍然通过校验");
    }

    // 序号错位（重放）→ 必须验不过
    if (seal.Open(key, 8, sealed, &opened)) {
        return Fail(report, "重放的帧被接受了");
    }

    // 换一把钥匙 → 必须验不过
    std::uint8_t other[crypto::ISeal::kKeyLen];
    std::memcpy(other, key, sizeof(other));
    other[40] ^= 0xFF;  // 改校验半把
    if (seal.Open(other, 7, sealed, &opened)) {
        return Fail(report, "换钥匙后仍然通过了校验");
    }
    return true;
}

// ───────────────────── 4. 握手成功：同密码、双向认人、密钥镜像 ─────────────────────
bool TestHandshakeSuccess(std::string* report)
{
    ChannelPair pair = MakePair();

    Handshake dialer(Alice(), Card(Alice(), "id-laptop", "笔记本"));
    Handshake listener(Alice(), Card(Alice(), "id-phone", "我的手机"));

    SessionKeys dialerKeys;
    SessionKeys listenerKeys;
    std::atomic<bool> listenerOk{false};

    std::thread server([&] {
        listenerOk = listener.Run(HandshakeRole::Listener, *pair.b, &listenerKeys);
        if (!listenerOk) pair.b->Close();
    });
    const bool dialerOk = dialer.Run(HandshakeRole::Dialer, *pair.a, &dialerKeys);
    server.join();

    if (!dialerOk) {
        return Fail(report, std::string("拨号方握手失败：") +
                               HandshakeFailureText(dialer.failure()));
    }
    if (!listenerOk) {
        return Fail(report, std::string("监听方握手失败：") +
                               HandshakeFailureText(listener.failure()));
    }

    // 各自看到的是对方的名片
    if (dialerKeys.peer.id != "id-phone" || dialerKeys.peer.name != "我的手机") {
        return Fail(report, "拨号方拿到的对方名片不对：" + dialerKeys.peer.name);
    }
    if (listenerKeys.peer.id != "id-laptop" || listenerKeys.peer.name != "笔记本") {
        return Fail(report, "监听方拿到的对方名片不对：" + listenerKeys.peer.name);
    }

    // 密钥必须镜像：一方发的，正好是另一方收的
    if (std::memcmp(dialerKeys.sendKey, listenerKeys.recvKey, crypto::ISeal::kKeyLen) != 0) {
        return Fail(report, "拨号方发送密钥与监听方接收密钥不一致");
    }
    if (std::memcmp(dialerKeys.recvKey, listenerKeys.sendKey, crypto::ISeal::kKeyLen) != 0) {
        return Fail(report, "拨号方接收密钥与监听方发送密钥不一致");
    }

    // 同一对设备再握一次，密钥应当不同（nonce 每次随机）
    SessionKeys again;
    {
        ChannelPair second = MakePair();
        Handshake d2(Alice(), Card(Alice(), "id-laptop", "笔记本"));
        Handshake l2(Alice(), Card(Alice(), "id-phone", "我的手机"));
        SessionKeys lk2;
        std::thread t([&] { l2.Run(HandshakeRole::Listener, *second.b, &lk2); });
        const bool ok = d2.Run(HandshakeRole::Dialer, *second.a, &again);
        t.join();
        if (!ok) return Fail(report, "第二次握手失败");
    }
    if (std::memcmp(again.sendKey, dialerKeys.sendKey, crypto::ISeal::kKeyLen) == 0) {
        return Fail(report, "两次会话用了同一把密钥（nonce 没起作用）");
    }

    dialerKeys.Clear();
    listenerKeys.Clear();
    again.Clear();
    return true;
}

// ───────────────────── 5. 握手失败：不同密码、冒充自己 ─────────────────────
bool TestHandshakeReject(std::string* report)
{
    {   // 不同密码：监听方判定"密码不同"，拨号方只能等到超时
        ChannelPair pair = MakePair();
        Handshake dialer(Bob(), Card(Bob(), "id-stranger", "陌生人"));
        Handshake listener(Alice(), Card(Alice(), "id-phone", "我的手机"));

        SessionKeys keys;
        HandshakeFailure listenerReason = HandshakeFailure::None;
        std::thread server([&] {
            SessionKeys local;
            listener.Run(HandshakeRole::Listener, *pair.b, &local);
            listenerReason = listener.failure();
            pair.b->Close();  // 静默挂断
        });
        const bool dialerOk = dialer.Run(HandshakeRole::Dialer, *pair.a, &keys);
        server.join();

        if (dialerOk) return Fail(report, "密码不同的两台机器竟然握手成功了");
        if (listenerReason != HandshakeFailure::WrongPassword) {
            return Fail(report, std::string("监听方拒绝原因不对：") +
                                   HandshakeFailureText(listenerReason));
        }
    }

    {   // 自己连自己：id 相同要认出来
        ChannelPair pair = MakePair();
        Handshake dialer(Alice(), Card(Alice(), "id-same", "本机"));
        Handshake listener(Alice(), Card(Alice(), "id-same", "本机"));

        std::thread server([&] {
            SessionKeys local;
            listener.Run(HandshakeRole::Listener, *pair.b, &local);
            pair.b->Close();
        });
        SessionKeys keys;
        const bool dialerOk = dialer.Run(HandshakeRole::Dialer, *pair.a, &keys);
        server.join();
        if (dialerOk) return Fail(report, "自己连自己也握手成功了");
        if (listener.failure() != HandshakeFailure::SelfConnect) {
            return Fail(report, "自己连自己没有被识别出来");
        }
    }
    return true;
}

// ───────────────────── 6. 加密通道：双向收发 ─────────────────────
bool TestSecureChannel(std::string* report)
{
    ChannelPair pair = MakePair();

    std::uint8_t aKey[crypto::ISeal::kKeyLen];
    std::uint8_t bKey[crypto::ISeal::kKeyLen];
    for (std::size_t i = 0; i < crypto::ISeal::kKeyLen; ++i) {
        aKey[i] = static_cast<std::uint8_t>(i);
        bKey[i] = static_cast<std::uint8_t>(255 - i);
    }

    link::SecureChannel alice(std::move(pair.a), aKey, bKey);
    link::SecureChannel bob(std::move(pair.b), bKey, aKey);

    const std::string question = "文件到了吗";
    std::string answer;
    std::atomic<bool> bobOk{false};
    std::thread server([&] {
        std::string incoming;
        if (!net::ReadFrame(bob, &incoming, 2000)) return;
        if (incoming != question) return;
        bobOk = net::WriteFrame(bob, "到了");
    });

    const bool sent = net::WriteFrame(alice, question);
    const bool received = net::ReadFrame(alice, &answer, 2000);
    server.join();

    if (!sent) return Fail(report, "加密发送失败");
    if (!bobOk) return Fail(report, "对端没收到或收到的内容不对");
    if (!received || answer != "到了") return Fail(report, "回包不对：" + answer);

    // 明文不进线上：直接把内层通道的字节读出来，不该包含"文件到了吗"
    // （这里用新的一对，避免打乱上面的序号）
    ChannelPair raw = MakePair();
    link::SecureChannel only(std::move(raw.a), aKey, bKey);
    const std::string secret = "文件到了吗";
    if (!net::WriteFrame(only, secret)) return Fail(report, "加密写入失败");
    std::string onWire;
    if (!net::ReadFrame(*raw.b, &onWire, 2000)) return Fail(report, "线上读不到帧");
    if (onWire.find("文件") != std::string::npos) {
        return Fail(report, "明文直接出现在线上了");
    }
    return true;
}

// ───────────────────── 7. 真实 TCP 回环：握手 + 加密收发 ─────────────────────
bool TestTcpLoopback(std::string* report)
{
    net::TcpAcceptor acceptor;
    if (!acceptor.Listen(0, "127.0.0.1")) return Fail(report, "监听 127.0.0.1 失败");
    if (acceptor.port() <= 0) return Fail(report, "监听成功但没拿到端口");

    std::atomic<bool> serverOk{false};
    std::string serverError;

    std::thread server([&] {
        std::unique_ptr<net::IByteChannel> channel = acceptor.Accept(5000);
        if (!channel) {
            serverError = "没有连接进来";
            return;
        }
        Handshake handshake(Alice(), Card(Alice(), "id-phone", "我的手机"));
        SessionKeys keys;
        if (!handshake.Run(HandshakeRole::Listener, *channel, &keys)) {
            serverError = std::string("监听方握手失败：") + HandshakeFailureText(handshake.failure());
            return;
        }
        link::SecureChannel secure(std::move(channel), keys.sendKey, keys.recvKey);
        std::string incoming;
        if (!net::ReadFrame(secure, &incoming, 3000)) {
            serverError = "监听方没读到数据";
            return;
        }
        serverOk = net::WriteFrame(secure, "收到：" + incoming);
        keys.Clear();
    });

    std::unique_ptr<net::IByteChannel> channel =
        net::TcpConnect("127.0.0.1", acceptor.port(), 5000);
    if (!channel) {
        acceptor.Close();
        server.join();
        return Fail(report, "连 127.0.0.1 失败");
    }

    Handshake handshake(Alice(), Card(Alice(), "id-laptop", "笔记本"));
    SessionKeys keys;
    const bool ok = handshake.Run(HandshakeRole::Dialer, *channel, &keys);
    if (!ok) {
        acceptor.Close();
        server.join();
        return Fail(report, std::string("TCP 上握手失败：") +
                               HandshakeFailureText(handshake.failure()));
    }

    link::SecureChannel secure(std::move(channel), keys.sendKey, keys.recvKey);
    std::string reply;
    const bool sent = net::WriteFrame(secure, "一个 PDF");
    const bool got = net::ReadFrame(secure, &reply, 3000);
    acceptor.Close();
    server.join();

    if (!serverOk) return Fail(report, "回环服务端出错：" + serverError);
    if (!sent || !got) return Fail(report, "回环上加密收发失败");
    if (reply != "收到：一个 PDF") return Fail(report, "回环回包不对：" + reply);
    keys.Clear();
    return true;
}

// ───────────────── 8. 会话管理：两个 PeerLink 互相拨号、各自认证成功 ─────────────────
bool TestPeerLinkPair(std::string* report)
{
    link::PeerLinkConfig config;
    config.port = 0;            // 端口交给系统挑，两个实例不会打架
    config.dialTimeoutMs = 800;
    config.retryMs = 200;

    link::PeerLink laptop(&Alice(), Card(Alice(), "id-laptop", "笔记本"), config);
    link::PeerLink phone(&Alice(), Card(Alice(), "id-phone", "我的手机"), config);

    if (!laptop.Start()) return Fail(report, "笔记本的会话管理器没起来");
    if (!phone.Start()) return Fail(report, "手机的会话管理器没起来");

    // 两边同时拨：真实网络里也是这样，谁先连上谁赢，多出来的那条会被替换掉
    laptop.EnqueueForTest(Card(Alice(), "id-phone", "我的手机"), "127.0.0.1", phone.port());
    phone.EnqueueForTest(Card(Alice(), "id-laptop", "笔记本"), "127.0.0.1", laptop.port());

    const long long deadline = util::NowMs() + 5000;
    while (util::NowMs() < deadline) {
        if (laptop.HasSession("id-phone") && phone.HasSession("id-laptop")) break;
        std::this_thread::sleep_for(std::chrono::milliseconds(50));
    }

    const bool both = laptop.HasSession("id-phone") && phone.HasSession("id-laptop");
    const std::size_t laptopSees = laptop.Sessions().size();
    const std::size_t phoneSees = phone.Sessions().size();
    laptop.Stop();
    phone.Stop();

    if (!both) {
        return Fail(report, "两边没有互相认证成功（笔记本看到 " +
                                std::to_string(laptopSees) + " 条，手机看到 " +
                                std::to_string(phoneSees) + " 条）");
    }
    if (laptopSees != 1 || phoneSees != 1) {
        return Fail(report, "同一台设备在会话表里出现了多条");
    }
    return true;
}

}  // namespace

bool RunLinkSelfTest(std::string* report)
{
    if (report) report->clear();

    if (!TestChaCha20(report)) return false;
    if (!TestHkdf(report)) return false;
    if (!TestSeal(report)) return false;
    if (!TestHandshakeSuccess(report)) return false;
    if (!TestHandshakeReject(report)) return false;
    if (!TestSecureChannel(report)) return false;
    if (!TestTcpLoopback(report)) return false;
    if (!TestPeerLinkPair(report)) return false;
    return true;
}

}  // namespace lopperelay
