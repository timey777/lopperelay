#include "identity/identity.h"

#include "crypto/sha256.h"

namespace lopperelay {

bool Identity::CheckPassword(const std::string& password, std::string* reason)
{
    if (password.size() < kMinPasswordLength) {
        if (reason) {
            *reason = "密码至少 " + std::to_string(kMinPasswordLength) + " 位";
        }
        return false;
    }
    if (reason) reason->clear();
    return true;
}

Identity Identity::FromPassword(const std::string& password)
{
    Identity id;
    if (!CheckPassword(password, nullptr)) return id;

    // 两个 salt 分开：拿 tag 反推不出 authKey（虽然代价都很高，但没必要连在一起）
    std::uint8_t tagBytes[10] = {0};
    crypto::Pbkdf2Sha256(password, "lopperelay-tag-v1", kKdfIterations, tagBytes, sizeof(tagBytes));

    id.tag_ = crypto::ToBase32(tagBytes, sizeof(tagBytes));
    if (id.tag_.size() > 10) id.tag_.resize(10);
    id.fingerprint_ = id.tag_.substr(0, 4);

    crypto::Pbkdf2Sha256(password, "lopperelay-auth-v1", kKdfIterations,
                         id.authKey_.data(), id.authKey_.size());

    crypto::Wipe(tagBytes, sizeof(tagBytes));
    id.valid_ = true;
    return id;
}

Identity Identity::FromParts(const std::string& tag,
                             const std::array<std::uint8_t, 32>& authKey)
{
    Identity id;
    if (tag.empty() || tag.size() > 10) return id;
    id.tag_ = tag;
    id.fingerprint_ = tag.substr(0, 4);
    id.authKey_ = authKey;
    id.valid_ = true;
    return id;
}

void Identity::Clear()
{
    valid_ = false;
    tag_.clear();
    fingerprint_.clear();
    crypto::Wipe(authKey_.data(), authKey_.size());
}

}  // namespace lopperelay
