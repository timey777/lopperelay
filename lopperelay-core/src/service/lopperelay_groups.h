#pragma once
// 多组管理：一个进程同时属于多个"密码组"。
//
// 背景：原来的 LoppeRelayService = 一个身份 = 一个密码。现在要"默认共享组 + 自建组
// 同时在线"，所以用一个管理器持有多个 LoppeRelayService，每组一个实例：
//   · 默认共享组（密码 lopperelay-demo-2026）：发文件要先问对方同意；剪贴板同步默认关。
//   · 自建组（用户自己的密码）：发文件/剪贴板都免确认；剪贴板同步默认开。
// 剪贴板开关可以在界面上改，结果写进 groups.cfg（clipboard=0/1）；新建组按上面的默认值。
//
// 每组独立的：身份（tag）、会话、设备列表、线程池、收件子目录。
// 同一个人的同一台设备，在不同组里是不同的 id —— 这是对的，组就是隔离边界。
//
// 线程约定：本类只在 UI 线程调用（增/删组、读快照）；各组 LoppeRelayService 内部的
// 后台线程仍旧通过 UiPost 把结果搬回 UI 线程。析构在 UI 线程上 Stop 所有组。

#include <functional>
#include <memory>
#include <string>
#include <vector>

#include "model/device.h"
#include "service/lopperelay_service.h"
#include "transport/transfer.h"

namespace lopperelay {

// 一个组的公开信息（界面显示用）
struct GroupInfo {
    std::string id;           // 稳定 id = 身份 tag，10 字符
    std::string name;         // 显示名（默认组 "共享"；自建组用户命名）
    std::string fingerprint;  // 身份指纹 4 字符：给人核对用，代替展示密码
    bool        shared = false;        // 默认共享组
    bool        requireConfirm = false;
    bool        clipboardEnabled = false;
    std::string inboxDir;
    std::string deviceName;   // 本设备在这个组里用的名字（默认随机，全组一致）
    int         deviceCount = 0;      // 不含自己
    int         onlineCount = 0;
};

// 一个可选的文件接收目标：把"组"和"设备"绑在一起，界面用它生成下拉项/命中卡。
struct SendTarget {
    std::string groupId;
    std::string groupName;
    std::string peerId;
    std::string peerName;
    std::string ip;                               // 对端最近广播的 IP（界面显示）
    Platform    platform = Platform::Unknown;
    bool        online = false;
};

// 收到文件发送请求（共享组）：界面据此弹"xxx 想发 filname 给你"确认框。
struct IncomingRequest {
    std::string groupId;
    std::string peerId;
    std::string peerName;
    transport::FileOffer offer;
};

class LoppeRelayGroups {
public:
    LoppeRelayGroups();
    ~LoppeRelayGroups();

    LoppeRelayGroups(const LoppeRelayGroups&) = delete;
    LoppeRelayGroups& operator=(const LoppeRelayGroups&) = delete;

    // 组数量上限（含默认共享组）
    static constexpr std::size_t kMaxGroups = 3;

    // ── 生命周期 ──

    // 首次启动（无组配置）默认加一个共享组；已有配置则按配置恢复，不强制复活共享组。
    // deviceName 为空则随机生成。baseInbox 是根收件目录：各组收件落在 baseInbox/<组名>。
    // configDir 是配置（groups.cfg / device.cfg，存 PBKDF2 派生密钥，不是密码）的落盘处，
    // 空 = 与 baseInbox 同层：桌面传 exe 所在目录、安卓传应用私有根 —— 收件目录是给用户
    // 看的，配置文件不该出现在那儿（会被当成收到的文件，也容易被误删）。
    // 老版本把配置写在 baseInbox 里：新位置还没有、旧位置有时一次性搬过去，身份和组不丢。
    bool InitDefault(const std::string& deviceName, const std::string& baseInbox,
                     std::string* error, bool demo = false,
                     const std::string& configDir = std::string());

    // 加组。password 要满足 Identity::CheckPassword；密码等于内置共享密码时
    // 按共享组加（需确认 + 剪贴板同步）。失败时原因写进 error。
    bool AddGroup(const std::string& name, const std::string& password,
                  const std::string& baseInbox, std::string* error);

    // 退出组（共享组也可以退出，退出状态随配置持久化）。
    bool RemoveGroup(const std::string& groupId);

    void SetUiPost(IPeerSource::UiPost post);
    void StartAll();
    void StopAll();
    bool started() const { return started_; }

    // 所有组立刻重新找一遍设备（界面上的"搜索"按钮）。
    // 任意线程可调：各组只往自己的发现层丢一个标志，真正的发包在后台线程。
    void RefreshDiscovery();

    // ── 查询（UI 线程） ──
    std::vector<GroupInfo> groups() const;
    const GroupInfo* findGroup(const std::string& groupId) const;
    std::vector<SendTarget> sendTargets() const;

    // 取某组的服务（发文件 / 答请求 / 读剪贴板都要用它）
    LoppeRelayService* service(const std::string& groupId) const;
    LoppeRelayService* defaultService() const;

    // ── 聚合的界面数据 ──
    // 所有组的任务汇总，每条已带上 groupId / groupName。
    std::vector<transport::TransferJob> allJobs() const;

    bool CancelJob(const std::string& groupId, const std::string& jobId);

    // 剪贴板：默认组那一份（本机历史 + 写系统剪贴板）。没有组时返回 nullptr。
    // 该组参不参与跨设备同步由 clipboardEnabled 决定，与「能不能复制」无关。
    transport::ClipboardSync* clipboard() const;

    // 打开 / 关闭默认组的跨设备剪贴板同步，立刻落盘（groups.cfg 的 clipboard= 行）。
    // 只影响同步（广播 / 接收），历史与本机"复制"不受影响。
    bool SetDefaultClipboardEnabled(bool enabled);

    // ── 事件 ──
    using GroupListChanged = std::function<void()>;
    void SetOnGroupListChanged(GroupListChanged handler);
    // 设备变化（任意组）：界面重画设备带 + 接收方列表
    void SetOnDevicesChanged(GroupListChanged handler);
    // 收到发送请求：界面 post 回 UI 线程弹确认框
    using RequestHandler = std::function<void(const IncomingRequest&)>;
    void SetOnRequest(RequestHandler handler);

    // 某组有设备握手完成（命令行 --send 等第一台设备上线再发）
    using VerifiedHandler = std::function<void(const std::string& groupId,
                                               const link::PeerCard&)>;
    void SetOnPeerVerified(VerifiedHandler handler);

    // 界面弹窗后作答：找到请求所在组的服务，回 Permit。
    bool AnswerRequest(const std::string& groupId, const std::string& peerId,
                       const std::string& jobId, bool ok, const std::string& reason);

    // 本设备在默认组里的名字（昵称：持久化，重启不变），界面可显示/改。
    std::string deviceName() const;
    // 改昵称：广播到所有组，id 不变，昵称落盘。
    void SetDeviceName(const std::string& name);

private:
    struct Entry;
    void NotifyGroupList();
    void WireGroup(LoppeRelayService& service, const std::string& groupId);

    // 组配置持久化：一组四行（id/name/key，可选 shared=1 / clipboard=0|1），字段 hex 编码，
    // 存派生密钥不存密码。
    void SaveConfig();
    void LoadGroups(bool demo);
    // AddGroup 与配置恢复共用的加组路径。authKey 为 32 字节派生密钥。
    // clipboard = 该组是否参与跨设备剪贴板同步（组创建时的默认值，之后可在界面上改并落盘）。
    bool StartGroup(const std::string& tag, const std::string& name,
                    const std::uint8_t* authKey, const std::string& baseInbox,
                    bool demo, bool shared, bool clipboard, std::string* error);

    std::vector<std::unique_ptr<Entry>> groups_;
    IPeerSource::UiPost uiPost_;
    GroupListChanged    onGroupList_;
    GroupListChanged    onDevices_;
    RequestHandler      onRequest_;
    VerifiedHandler     onVerified_;
    std::string         deviceName_;     // 全组共用的昵称（持久化）
    std::string         deviceUid_;      // 本机稳定标识（MAC 派生/随机，落盘）
    std::string         baseInbox_;      // 收件根：配置目录独立之后，恢复组时只能从这儿拿
    std::string         deviceStorePath_;// device.cfg 路径
    std::string         configPath_;     // 组配置文件（configDir/groups.cfg）
    bool                started_ = false;
};

}  // namespace lopperelay
