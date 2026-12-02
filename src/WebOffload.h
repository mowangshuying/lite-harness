#pragma once

// web_fetch 交付侧卸载判据单源（header-only 纯函数，纪律同 ContextTrim.h / WebRules.h）：
// 决定「这条即将进历史的 web_fetch 结果该不该换成 落盘路径 + 预览」，以及「落盘失败时
// 交还什么」。
//
// 抽头动机（与 ContextTrim.h 同型）：落盘动作本身要 IO（QSaveFile / mkpath），长在
// CompactManager.cpp，而该 TU include QOpenAi.h、随主程序链 Qt6::Network，进不了只链
// Qt6::Core 的 lite-harness-tests。判据若不抽出来，就和当年「配对逻辑藏在 TeammateRuntime.cpp
// 里零直测」是同一个病：安全关键、却无法在 ctest 里钉住。抽成纯头后 IO 侧一行转发，
// 判据由 tst_weboffload 直测。
//
// 为什么管线自带的阈值不管用（本头存在的另一半理由）：压缩管线 toolResultBudget 的
// large 档是 0.6×T'（T'=会话体预算=全局窗口−overhead，默认窗口下 ≈120k token），而
// web_fetch 满额正文才 kWebMaxCharsDefault=20000 字符（英文 ≈5000 token、中文 ≈20000
// token），差一到两个数量级，**该档对网页正文恒不触发**。于是整段正文自交付起滞留
// history.json，此后每一轮请求都重发一遍——一次抓取的成本按轮数倍乘。管线是全局兜底，
// 管不了「单条工具结果相对对话本身太大」这一层，故交付侧另设一档。
//
// 双向伪装陷阱（两条判据各自的承重墙，勿合并成一条）：
//   ① 失败串绝不落盘：Format A 以 `<persisted-output>` 开头，一旦把 `Error: ...` 落盘
//      换形，RecoveryRules::isToolFailureText 的四前缀判据随即失配 → **一次失败的抓取
//      被伪装成成功**，模型会当正文读、答出页面上不存在的内容。这比不省 token 严重得多。
//   ② 落盘失败不得改判成功：persistedPreview 在 saveOutput 失败时交回
//      `Error: failed to persist tool output: <id>`，交付侧若原样下发，**一次成功的抓取
//      被伪装成失败**（卡片变红、模型重试、白烧一次网络请求）。故失败一律退回原样正文。
//   ①是「别把失败洗白」，②是「别把成功抹黑」，方向相反，必须分别断言。

#include "AgentConstants.h" // estimateTokens / kWebOffload* 阈值单源
#include "AgentRecovery.h"  // RecoveryRules::isToolFailureText 失败前缀判据单源

#include <QString>

namespace WebOffload {

// Format A 的开标签，逐字符与 CompactManager.cpp 的 extractPersistedCandidate 识别式同源
// （那里判 `content.startsWith("<persisted-output>\n")`）。两处各写一份字面量必然漂移，
// 故本头持常量、管线侧改引它——改字形即两侧同时失效，是想要的失败方式。
inline const QString &persistedOpenTag()
{
    static const QString tag = QStringLiteral("<persisted-output>\n");
    return tag;
}

// 这条交付文本该不该卸载。三判据顺序不可调：失败串先挡（否则被 ② 的换形洗白），
// 已卸载形态再挡（幂等，与 persistedOutputPath 的 first-wins 识别同口径），最后才比阈值。
inline bool shouldOffload(const QString &output)
{
    if (RecoveryRules::isToolFailureText(output))
        return false;
    if (output.startsWith(persistedOpenTag()))
        return false;
    return AgentConst::estimateTokens(output) > AgentConst::kWebOffloadTokenThreshold;
}

// 落盘结果的取舍（陷阱 ②）：persisted 是失败串或空串时退回原样正文。
// 空串这条不是防御性冗余：persistedPreview 的返回值经 `.arg()` 组装，一旦上游 id/路径
// 异常交回空串，原实现会把它当成「卸载成功」交还，历史里那条 tool 结果就成了空文本——
// 正文凭空消失且无任何痕迹。空串一律视为「没拿到有效卸载结果」，保留原文。
// 只在 shouldOffload 已放行（即 original 非失败串）之后调用，故此处判出的 Error:
// 只可能来自落盘本身，不会把真失败当落盘失败洗回去。
inline QString keepOriginalOnFailure(const QString &original, const QString &persisted)
{
    if (persisted.isEmpty() || RecoveryRules::isToolFailureText(persisted))
        return original;
    return persisted;
}

} // namespace WebOffload
