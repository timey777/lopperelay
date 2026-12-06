#pragma once
// 接收端：把一条会话上流过来的文件落成磁盘上的文件。
//
// 三条硬规矩：
//   1. **先写临时文件，校验通过再改名**。半截文件绝不能以正名出现在收件箱里，
//      否则用户双击打开的就是个坏文件，而且他没法知道。
//   2. **偏移必须严格连续**。收到的偏移不等于已写字节数，说明中间丢了一帧
//      （或者对端在瞎发），立刻中止，不修补、不猜测。
//   3. **文件名只当名字用**。来自网络的字符串不能带路径分隔符，`../` 一律削平。
//
// 线程：一个 FileReceiver 归一条会话的读线程独占，内部没有锁（也就没有竞争）；
// 界面的进度来自 TransferService 维护的任务快照，不直接读这里。

#include <cstdint>
#include <map>
#include <memory>
#include <string>

#include "crypto/sha256.h"
#include "transport/wire.h"

namespace lopperelay {
namespace transport {

class FileReceiver {
public:
    explicit FileReceiver(std::string inboxDir);
    ~FileReceiver();

    const std::string& inboxDir() const { return inboxDir_; }

    // 收到 Offer：开一个临时文件。失败时 reason 说明原因（对端会看到这条）
    bool Begin(const FileOffer& offer, std::string* reason);

    // 收到 Data：追加写入。偏移不连续 / 超出声明大小 → false
    bool Write(const std::string& id, std::uint64_t offset,
               const char* data, std::size_t len, std::string* reason);

    // 收到 End：核对摘要 → 原子改名。成功时 finalPath 是最终路径
    bool Finish(const std::string& id, const std::uint8_t* digest,
                std::string* finalPath, std::string* reason);

    // 对端中止 / 连接断了：删临时文件
    void Abort(const std::string& id);
    void AbortAll();

    struct Progress {
        std::string   name;
        std::uint64_t size = 0;
        std::uint64_t done = 0;
    };
    bool GetProgress(const std::string& id, Progress* out) const;

private:
    struct Incoming {
        std::string      name;
        std::string      tempPath;
        std::string      finalPath;
        void*            file = nullptr;  // std::ofstream*，避免头文件里拖进 <fstream>
        std::unique_ptr<crypto::Sha256Stream> hash;
        std::uint64_t    size = 0;
        std::uint64_t    done = 0;
        bool             sizeKnown = false;
    };

    // 收件箱里不重名的落点：report.pdf → report (1).pdf
    std::string UniqueTarget(const std::string& name) const;
    void        CloseFile(Incoming* incoming, bool removeTemp);

    std::string                  inboxDir_;
    std::map<std::string, std::shared_ptr<Incoming>> incoming_;
};

// 把对端给的名字洗成"只能是文件名"：去路径分隔符、去控制字符、限长
std::string SafeFileName(const std::string& name);

// 相对路径版（传文件夹用）：允许 `/` 分段，但每一段仍走 SafeFileName 的清洗，
// 空段 / `.` / `..` / 绝对路径一律丢掉 —— 结果永远只能落在收件目录内部。
std::string SafeRelativePath(const std::string& name);

}  // namespace transport
}  // namespace lopperelay
