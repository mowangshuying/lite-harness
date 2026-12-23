#pragma once

#include "ProviderSpec.h"

#include <QList>
#include <QString>
#include <QStringList>

// 模型下拉定位判据的唯一落点（侧栏/下拉同源批）。
//
// 为什么抽这个头：侧栏模型名与聊天框下拉必须显示同一个模型，而两侧都依赖「给定 model 串
// （可能是 ref、也可能是盘上遗留的 legacy 裸名）→ 下拉清单里该选中哪一条」这同一个判据。
// 曾有的缺陷形态：宿主把 `m_agentLoop->model()` 原始值直接喂给侧栏 `setSessionMeta`，
// 原始值是清单外的裸名时 `modelDisplayFor` 走 legacy 回落原样显示，而下拉经
// `setCurrentModel` 兜底选中了另一条——「侧栏显 qwen3.7-max、下拉显 local/qwen4-35b-a3b-ultra」
// 的口径分叉（细节见台账）。分叉的根因是「兜底到哪一条」这个判据只活在 ChatMsgEdit.cpp
// 文件内 static 里，宿主侧无法复用、只能各喂各的。本头把它升格为可测单源。
//
// 判据本体（与 ChatMsgEdit 下拉、AgentLoop 路由三方共用同一张 providers 表，勿另起炉灶）：
//   ① 空 model → -1（无选中项）；
//   ② 精确匹配 ref → 下标；
//   ③ 裸名兜底**必须走 routeRef 取 providers 表序首个命中**：候选清单按 display 排过序，
//      排序首条 ≠ 表序首条——同名模型挂两家时若取排序首条，会出现「下拉显示选中甲家、
//      请求实际打到乙家」（用乙的 key/端点）。routeRef 命中后按该家 id 反推 want ref；
//      非规范 id（旧三键合成行 id 是字面量 "legacy"）那侧 allModelRefs 给的是裸名形态，
//      这里同口径反推为裸名；
//   ④ want 不在清单里（被显隐过滤等）才退回「裸名匹配的首条」；
//   ⑤ 全落空 → -1。
//
// 纯 QtCore + ProviderSpec 纯头，零 IO、零夹具，任何环境全跑（tst_sidebarmodel 直测）。
namespace SidebarModel {

inline int findModelOptionIndex(const QStringList &refs,
                                const QList<ProviderSpec::Provider> &providers,
                                const QString &model)
{
    if (model.isEmpty())
        return -1;
    for (int i = 0; i < refs.size(); ++i)
    {
        if (refs.at(i) == model)
            return i;
    }
    const QString bare = ProviderSpec::bareNameOfRef(model);
    if (bare.isEmpty())
        return -1;
    const int at = ProviderSpec::routeRef(providers, bare);
    if (at >= 0 && at < providers.size())
    {
        // 非规范 id 那侧 allModelRefs 给的是裸名（形态闸门），这里同口径反推
        const QString want = ProviderSpec::isProviderIdConforming(providers.at(at).id)
            ? ProviderSpec::makeModelRef(providers.at(at).id, bare)
            : bare;
        for (int i = 0; i < refs.size(); ++i)
        {
            if (refs.at(i) == want)
                return i;
        }
    }
    for (int i = 0; i < refs.size(); ++i)
    {
        if (ProviderSpec::bareNameOfRef(refs.at(i)) == bare)
            return i;
    }
    return -1;
}

} // namespace SidebarModel
