#pragma once
// 传输层自检：协议编解码、文件名清洗、摘要/偏移校验、端到端收发。
//
// 从 selftest.cpp 里拆出来的原因：这一套要起线程、写临时文件，
// 和"哈希对上标准向量"那类纯函数检查不是一回事，混在一起会让人不敢改。

#include <string>

namespace lopperelay {
namespace transport {

bool RunTransferSelfTest(std::string* report);

}  // namespace transport
}  // namespace lopperelay
