#pragma once
// 吞吐基准：量一下"自己的实现"每样东西到底多快。
//
// 为什么要它：传输慢了（局域网里只有几 MB/s）时要能分清是三件事里的哪一件——
// 加密、哈希、还是字节流本身。靠猜会改错地方（曾经怀疑是 Debug 没优化，
// 结果 Release 一样慢）。这个模式只打印数字，不做断言，跑一次几秒钟。

#include <string>

namespace lopperelay {

// 把各项吞吐写进 report（每行一项，单位 MB/s）。总有内容返回。
std::string RunBenchmark();

}  // namespace lopperelay
