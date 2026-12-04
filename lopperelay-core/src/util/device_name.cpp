#include "util/device_name.h"

#include "util/random.h"

namespace lopperelay {
namespace util {
namespace {

// 中性形容词：不带情绪评价，读起来顺口。
const char* const kAdjectives[] = {
    "安静的", "敏捷的", "沉稳的", "明亮的", "从容的", "机警的",
    "温和的", "利落的", "清朗的", "笃定的", "灵动的", "坚韧的",
    "坦然自若的", "心思细密的", "脚步轻快的", "目光锐利的",
};

// 动物：短、好认、不易撞名。
const char* const kAnimals[] = {
    "水獭", "狐狸", "苍鹭", "山猫", "海豚", "松鼠",
    "喜鹊", "羚羊", "企鹅", "穿山甲", "云豹", "信鸽",
    "白鹭", "蝾螈", "猫头鹰", "北极狼",
};

constexpr std::size_t kAdjCount = sizeof(kAdjectives) / sizeof(kAdjectives[0]);
constexpr std::size_t kAnimalCount = sizeof(kAnimals) / sizeof(kAnimals[0]);

}  // namespace

std::string RandomDeviceName()
{
    const std::uint64_t r = RandomU64();
    const std::size_t ai = static_cast<std::size_t>(r % kAdjCount);
    const std::size_t ni = static_cast<std::size_t>((r >> 32) % kAnimalCount);
    return std::string(kAdjectives[ai]) + kAnimals[ni];
}

}  // namespace util
}  // namespace lopperelay
