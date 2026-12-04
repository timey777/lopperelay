#pragma once
// 设备名：启动随机生成一个可读的名字，不叫"本机 / 我的手机"。
//
// 为什么随机：多组同时在线时，同一个人在不同组、不同设备上会有多个身份，
// "我的电脑"这种名字在列表里分不清。用"形容词+动物"既好认又不重复。
// 名字只用于显示；身份靠密码派生的 tag，不依赖名字。

#include <string>

namespace lopperelay {
namespace util {

// 生成一个随机设备名，如"安静的水獭"。每次调用都不同。
std::string RandomDeviceName();

}  // namespace util
}  // namespace lopperelay
