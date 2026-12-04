#pragma once
// 身份：由一个密码定义。密码相同 = 同一个身份。
//
// 派生两个东西，都用 PBKDF2 慢慢算：
//   tag      —— 10 个字符，广播出去用来「找同类」，不含密码信息
//   authKey  —— 32 字节，握手时用来证明「我知道这个密码」，以及派生会话密钥
//
// 密码本身不存、不传、不落盘。进程退出就没了。

#include <array>
#include <cstdint>
#include <string>

namespace lopperelay {

class Identity {
public:
    // 密码最短长度。低于这个值不让继续：tag 会在局域网上广播，可以离线猜。
    static constexpr std::size_t kMinPasswordLength = 10;

    // PBKDF2 迭代次数：约 0.1 秒（桌面）。够挡住按常见密码字典穷举，
    // 但明确不是企业级强度——这是「不用注册账号」换来的代价。
    static constexpr int kKdfIterations = 120000;

    // 空身份（还没设密码）
    Identity() = default;

    // 由密码派生。密码为空或不合法时返回的 valid() == false。
    static Identity FromPassword(const std::string& password);

    // 由已持久化的派生凭据恢复（tag + authKey）：不经密码。
    // 组配置落盘存的就是这两样——authKey 是 PBKDF2 派生密钥，从它反推不出密码。
    static Identity FromParts(const std::string& tag,
                              const std::array<std::uint8_t, 32>& authKey);

    // 校验密码长度，不合格时把原因写进 reason（给界面直接显示）
    static bool CheckPassword(const std::string& password, std::string* reason);

    bool valid() const { return valid_; }

    // 10 字符，广播用。两台机器 tag 相同 = 同一个身份。
    const std::string& tag() const { return tag_; }

    // 4 字符，给人看。两台机器对一眼就知道是不是同一个身份，不用把密码念出来。
    const std::string& fingerprint() const { return fingerprint_; }

    const std::array<std::uint8_t, 32>& authKey() const { return authKey_; }

    // 抹掉密钥（换密码 / 退出身份时调用）
    void Clear();

private:
    bool valid_ = false;
    std::string tag_;
    std::string fingerprint_;
    std::array<std::uint8_t, 32> authKey_{};
};

}  // namespace lopperelay
