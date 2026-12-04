#pragma once
// 启动自检：确认 SHA-256 / HMAC / PBKDF2 的实现和标准向量一致。
//
// 为什么要它：这四百行是自己写的，一旦有 bug，表现是"两台机器密码一样却连不上"，
// 而且极难查。用标准测试向量对一遍，5 毫秒就能排除这一类问题。

#include <string>

namespace lopperelay {

// 通过返回 true；失败时把第一处不一致写进 report
bool RunSelfTest(std::string* report);

// 连接层自检（ChaCha20 / HKDF / 密封 / 握手 / 加密通道），实现在 link/link_selftest.cpp。
// 单独一份的原因：那部分要开线程、开端口，和纯函数自检不是一类东西。
bool RunLinkSelfTest(std::string* report);

}  // namespace lopperelay
