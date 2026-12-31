#pragma once

// 协作式请求取消（LSP $/cancelRequest）
//
// 服务器在单个工作线程上顺序处理请求；I/O 线程读到 $/cancelRequest 时直接
// 调用 CancelRequest()：若目标请求正在处理，则置位取消标志；否则记入待取消集合，
// 等该请求开始处理时再置位。各处理循环通过 IsCanceled() 检查并尽早退出。

#include <atomic>
#include <mutex>
#include <string>
#include <unordered_set>

namespace infrastructure::common {

inline std::atomic<bool>               g_CurrentRequestCancelled{false};
inline std::string                     g_CurrentRequestKey;  // 受 g_CancelMutex 保护
inline std::mutex                      g_CancelMutex;
inline std::unordered_set<std::string> g_CancelledRequestKeys;  // 受 g_CancelMutex 保护

inline void BeginRequest(const std::string &key) {
    bool cancelled = false;
    {
        std::lock_guard lk(g_CancelMutex);
        g_CurrentRequestKey = key;
        cancelled           = g_CancelledRequestKeys.erase(key) > 0;
    }
    g_CurrentRequestCancelled.store(cancelled, std::memory_order_relaxed);
}

inline void EndRequest() {
    {
        std::lock_guard lk(g_CancelMutex);
        g_CurrentRequestKey.clear();
    }
    g_CurrentRequestCancelled.store(false, std::memory_order_relaxed);
}

inline void CancelRequest(const std::string &key) {
    if (key.empty())
        return;
    std::lock_guard lk(g_CancelMutex);
    if (g_CurrentRequestKey == key) {
        g_CurrentRequestCancelled.store(true, std::memory_order_relaxed);
        return;
    }
    g_CancelledRequestKeys.insert(key);
}

inline bool IsCanceled() {
    return g_CurrentRequestCancelled.load(std::memory_order_relaxed);
}

}  // namespace infrastructure::common
