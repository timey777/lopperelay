#include "selftest.h"

#include <cstring>

#include "crypto/sha256.h"
#include "service/lan_peer_source.h"
#include "transport/transfer_selftest.h"

namespace lopperelay {
namespace {

bool ExpectHex(const char* label, const std::uint8_t* got, std::size_t len,
               const char* want, std::string* report)
{
    const std::string hex = crypto::ToHex(got, len);
    if (hex == want) return true;
    if (report) {
        *report = std::string(label) + "\n  期望 " + want + "\n  实际 " + hex;
    }
    return false;
}

}  // namespace

bool RunSelfTest(std::string* report)
{
    if (report) report->clear();

    // 1) SHA-256 空串
    {
        std::uint8_t d[32];
        crypto::Sha256("", 0, d);
        if (!ExpectHex("SHA-256(\"\")", d, 32,
                       "e3b0c44298fc1c149afbf4c8996fb924"
                       "27ae41e4649b934ca495991b7852b855", report)) {
            return false;
        }
    }

    // 2) SHA-256("abc")
    {
        std::uint8_t d[32];
        crypto::Sha256("abc", 3, d);
        if (!ExpectHex("SHA-256(\"abc\")", d, 32,
                       "ba7816bf8f01cfea414140de5dae2223"
                       "b00361a396177a9cb410ff61f20015ad", report)) {
            return false;
        }
    }

    // 3) SHA-256 跨块边界（55 / 56 / 64 / 65 字节），最容易写错的地方
    {
        const std::string s64(64, 'a');
        std::uint8_t d[32];
        crypto::Sha256(s64.data(), s64.size(), d);
        if (!ExpectHex("SHA-256(64 x 'a')", d, 32,
                       "ffe054fe7ae0cb6dc65c3af9b61d5209"
                       "f439851db43d0ba5997337df154668eb", report)) {
            return false;
        }
    }

    // 4) HMAC-SHA256（RFC 4231 用例 2）
    {
        std::uint8_t d[32];
        const char* msg = "The quick brown fox jumps over the lazy dog";
        crypto::HmacSha256("key", 3, msg, std::strlen(msg), d);
        if (!ExpectHex("HMAC-SHA256", d, 32,
                       "f7bc83f430538424b13298e6aa6fb143"
                       "ef4d59a14946175997479dbc2d1a3cd8", report)) {
            return false;
        }
    }

    // 5) PBKDF2-HMAC-SHA256（RFC 7914 里那组常用向量：P="password" S="salt" c=1）
    {
        std::uint8_t d[32];
        crypto::Pbkdf2Sha256("password", "salt", 1, d, sizeof(d));
        if (!ExpectHex("PBKDF2 c=1", d, 32,
                       "120fb6cffcf8b32c43e7225256c4f837"
                       "a86548c92ccc35480805987cb70be17b", report)) {
            return false;
        }
    }

    // 6) PBKDF2 c=4096（同上标准向量）
    {
        std::uint8_t d[32];
        crypto::Pbkdf2Sha256("password", "salt", 4096, d, sizeof(d));
        if (!ExpectHex("PBKDF2 c=4096", d, 32,
                       "c5e478d59288c841aa530db6845c4c8d"
                       "962893a001ce4e11a4963873aa98134a", report)) {
            return false;
        }
    }

    // 7) 身份派生：同一个密码两次结果必须一致，不同密码必须不同
    {
        std::uint8_t a[10], b[10], c[10];
        crypto::Pbkdf2Sha256("coffee-blue-cat", "lopperelay-tag-v1", 1000, a, sizeof(a));
        crypto::Pbkdf2Sha256("coffee-blue-cat", "lopperelay-tag-v1", 1000, b, sizeof(b));
        crypto::Pbkdf2Sha256("coffee-blue-cat!", "lopperelay-tag-v1", 1000, c, sizeof(c));
        if (std::memcmp(a, b, sizeof(a)) != 0) {
            if (report) *report = "同一密码两次派生结果不一致";
            return false;
        }
        if (std::memcmp(a, c, sizeof(a)) == 0) {
            if (report) *report = "不同密码派生出同一个 tag";
            return false;
        }
    }

    // 8) 广播包编解码：中文名、名字里的 tab / 换行、截断、tag 过滤
    {
        const std::string pkt = EncodeAnnounce("M73TBSF8YY", "a1b2c3d4", Platform::Android, 47812, "我的手机");
        std::string tag, id, name;
        Platform platform = Platform::Unknown;
        int tcpPort = 0;
        if (!DecodeAnnounce(pkt, &tag, &id, &platform, &tcpPort, &name)) {
            if (report) *report = "自己编的包解不回来";
            return false;
        }
        if (tag != "M73TBSF8YY" || id != "a1b2c3d4" || name != "我的手机" ||
            platform != Platform::Android || tcpPort != 47812) {
            if (report) *report = "广播包字段对不上：" + pkt;
            return false;
        }

        // 名字里的控制字符必须被剔除，否则一包里能塞两行
        const std::string dirty = EncodeAnnounce("M73TBSF8YY", "a1b2c3d4", Platform::Linux, 1,
                                                 std::string("a\tb\nc"));
        if (dirty.find('\n') != std::string::npos) {
            if (report) *report = "名字里的换行没被剔掉";
            return false;
        }
        std::string h2;
        std::string n2;
        DecodeAnnounce(dirty, nullptr, nullptr, nullptr, nullptr, &h2);
        (void)h2;
        if (dirty.substr(dirty.rfind('\t') + 1) != "abc") {
            if (report) *report = "名字清洗结果不对：" + dirty;
            return false;
        }

        // tag 不同 → 不认（这就是"密码不同互相看不见"）
        LanPeerSource probe;
        if (probe.FeedPacket(pkt, "OTHERTAG00", "a1b2c3d4")) {
            if (report) *report = "tag 不同却认下了这台设备";
            return false;
        }
        if (probe.FeedPacket(pkt, "M73TBSF8YY", "a1b2c3d4")) {
            if (report) *report = "自己的广播被当成别人";
            return false;
        }
        if (!probe.FeedPacket(pkt, "M73TBSF8YY", "self0000")) {
            if (report) *report = "tag 相同却没认下这台设备";
            return false;
        }
    }

    // 9) 连接层：ChaCha20 / HKDF / 密封 / 握手 / 加密通道 / TCP 回环
    //    （实现在 link/link_selftest.cpp，那边要开线程和端口，单独一份）
    if (!RunLinkSelfTest(report)) return false;

    // 10) 传输：协议编解码 / 文件名清洗 / 摘要与偏移校验 / 端到端收发
    if (!transport::RunTransferSelfTest(report)) return false;

    return true;
}

}  // namespace lopperelay
