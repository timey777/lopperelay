/* @loppe-copyright v3
 * Copyright (c) 2026 liguodong. All rights reserved.
 * Author: liguodong | GitHub: timey777
 * Unauthorized use, reproduction, or distribution is prohibited.
 */

#pragma once

#include <cstdint>
#include <string>
#include <unordered_map>
#include <unordered_set>
#include <vector>

#include "misc/stable_id.h"

namespace loppe {

class ResolvedNode;
class ResolvedTree;

// 节点 uid → 解析节点 的全局查找表（uid 是整数）。
class ResolvedRuntime {
public:
    ResolvedNode* findNodeByUid(loppe::NodeUid uid) const;
    void registerNode(loppe::NodeUid uid, ResolvedNode* node);
    void unregisterNode(loppe::NodeUid uid);
    void clear();

    // 请求移除节点（延迟执行，executePendingRemovals 时落地）。eraseFromAst：true = 同步摘掉该节点的 AST 兄弟项。
    void scheduleRemoval(ResolvedNode* node, bool eraseFromAst);
    void scheduleRemovalByUid(loppe::NodeUid uid, bool eraseFromAst = true);
    void executePendingRemovals();

    // 节点内存即将归还时调用（销毁/重建树的路径）：把这个节点还留在延迟移除队列里的项剔掉。
    // 不剔的话队列会在树销毁后继续握着已释放的 ResolvedNode*，下一次 executePendingRemovals
    // 就读野指针 —— 崩溃点落在别的文档/别的用例上，极难定位。
    void dropPendingRemoval(ResolvedNode* node);

    // 整棵树销毁/重建时一次性清掉属于它的全部待移除项（比逐个 drop 少一遍 O(队列) 扫描）。
    void dropPendingRemovalsOwnedBy(const ResolvedTree* tree);

    // 队列长度（诊断/测试用）：树销毁后应回到 0，非 0 说明有已释放节点还挂在队列里。
    std::size_t pendingRemovalCount() const { return pendingRemovalNodes_.size(); }

private:
    struct PendingRemoval {
        ResolvedNode* node = nullptr;
        ResolvedNode* parent = nullptr;
        bool eraseFromAst = true;
    };

    std::unordered_map<loppe::NodeUid, ResolvedNode*> uidMap_;
    std::unordered_set<ResolvedNode*> pendingRemovalSet_;
    std::vector<PendingRemoval> pendingRemovalNodes_;
};

} // namespace loppe