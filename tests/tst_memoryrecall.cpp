// tst_memoryrecall.cpp —— 召回链纯逻辑判据（MemoryRecall.h 抽头批）。
// MemoryManager 本 TU include QOpenAi.h 进不了 QtCore-only 测试目标；召回回落打分
//（lcc keyword_memory_selection :270-291 逐字，LLM 失败时的关键路径）、召回提示词
// 构建与 LLM 回复解析此前零覆盖。文案与解析细节单源在 MemoryRules.h（tst_memoryrules
// 已钉），本套件钉召回链编排层：窗口取数、分词规则、计分排序、索引解析。
// 零夹具恒跑，不发任何真实网络请求。
#include "MemoryRecall.h"
#include "MemoryRules.h"
#include "TestHarness.h"
#include <QJsonObject>
#include <QVector>

namespace {

QJsonObject userMsg(const QString &text)
{
    QJsonObject m;
    m[QStringLiteral("role")] = QStringLiteral("user");
    m[QStringLiteral("content")] = text;
    return m;
}

QJsonObject assistantMsg(const QString &text)
{
    QJsonObject m;
    m[QStringLiteral("role")] = QStringLiteral("assistant");
    m[QStringLiteral("content")] = text;
    return m;
}

MemoryManager::MemoryRecord rec(const QString &filename, const QString &name,
                                const QString &description)
{
    MemoryManager::MemoryRecord r;
    r.filename = filename;
    r.name = name;
    r.description = description;
    return r;
}

} // namespace

int tst_memoryrecall()
{
    const int before = TestHarness::failCount();

    // —— ① recentUserText：倒序取最近 maxTurns 条非空 user，正序拼接 ——
    {
        QVector<QJsonObject> messages;
        messages << userMsg(QStringLiteral("first question")) << assistantMsg(QStringLiteral("answer"))
                 << userMsg(QStringLiteral("second")) << userMsg(QStringLiteral("")) // 空 user 跳过
                 << assistantMsg(QStringLiteral("another answer"))
                 << userMsg(QStringLiteral("third question"));
        const QString text = MemoryRecall::recentUserText(messages, 2);
        TestHarness::check(text == QStringLiteral("second\nthird question"),
                           "recall: recentUserText picks newest 2 non-empty users in order");
    }
    {
        // maxTurns 大于可用数：全部取到
        QVector<QJsonObject> messages;
        messages << userMsg(QStringLiteral("only one"));
        TestHarness::check(MemoryRecall::recentUserText(messages, 3)
                               == QStringLiteral("only one"),
                           "recall: maxTurns larger than available takes all");
    }
    {
        // 截断 kRecentCharLimit=4000：拼接后超长就地截断
        QVector<QJsonObject> messages;
        messages << userMsg(QStringLiteral("u1")) << userMsg(QStringLiteral("u2"));
        const QString longText = MemoryRecall::recentUserText(messages, 2);
        Q_UNUSED(longText)
        QString huge(5000, QLatin1Char('x'));
        messages.clear();
        messages << userMsg(huge);
        TestHarness::check(MemoryRecall::recentUserText(messages, 1).size() == 4000,
                           "recall: recentUserText truncates to kRecentCharLimit");
    }

    // —— ② dialogueText：最近 12 条窗口 + "role: text" 行 + 空 role 落 unknown ——
    {
        QVector<QJsonObject> messages;
        for (int i = 0; i < 14; ++i)
            messages << userMsg(QStringLiteral("msg-%1").arg(i));
        const QString text = MemoryRecall::dialogueText(messages);
        // 14 条消息取最近 12 条 = msg-2..msg-13；首行 msg-2、末行 msg-13
        TestHarness::check(text.startsWith(QStringLiteral("user: msg-2\n")),
                           "recall: dialogueText window drops older messages");
        TestHarness::check(text.endsWith(QStringLiteral("\nuser: msg-13")),
                           "recall: dialogueText keeps newest line last");
    }
    {
        QVector<QJsonObject> messages;
        QJsonObject noRole;
        noRole[QStringLiteral("content")] = QStringLiteral("bare content");
        messages << assistantMsg(QStringLiteral("a")) << noRole;
        const QString text = MemoryRecall::dialogueText(messages);
        TestHarness::check(text.contains(QStringLiteral("assistant: a"))
                           && text.contains(QStringLiteral("unknown: bare content")),
                           "recall: dialogueText formats role:text and defaults missing role");
    }

    // —— ③ keywordMemorySelection：分词规则（lcc 逐字）+ 计分排序 + 封顶 ——
    {
        QVector<MemoryManager::MemoryRecord> records;
        records << rec(QStringLiteral("b-beta.md"), QStringLiteral("Deploy guide"),
                       QStringLiteral("how to deploy"))
                << rec(QStringLiteral("a-alpha.md"), QStringLiteral("Rollback deploy"),
                       QStringLiteral("rollback steps"))
                << rec(QStringLiteral("c-gamma.md"), QStringLiteral("Database"),
                       QStringLiteral("tables"));
        // query 大写归一；deploy+rollback 命中 a-alpha 两分、b-beta 一分、c-gamma 零分排除
        const QStringList picked =
            MemoryRecall::keywordMemorySelection(records, QStringLiteral("Deploy ROLLBACK"), 5);
        TestHarness::check(picked == (QStringList() << QStringLiteral("a-alpha.md")
                                                    << QStringLiteral("b-beta.md")),
                           "recall: keyword scores desc and zero-score excluded");
    }
    {
        // 同分 tie-break：文件名升序
        QVector<MemoryManager::MemoryRecord> records;
        records << rec(QStringLiteral("zz.md"), QStringLiteral("deploy one"), QString())
                << rec(QStringLiteral("aa.md"), QStringLiteral("deploy two"), QString());
        const QStringList picked =
            MemoryRecall::keywordMemorySelection(records, QStringLiteral("deploy"), 5);
        TestHarness::check(picked == (QStringList() << QStringLiteral("aa.md")
                                                    << QStringLiteral("zz.md")),
                           "recall: tie-break by filename ascending");
    }
    {
        // 分词边界：英文 <3 字符不成词、CJK 需 2+ 字（lcc 正则逐字）
        QVector<MemoryManager::MemoryRecord> records;
        records << rec(QStringLiteral("m.md"), QStringLiteral("数据库 schema"), QString());
        TestHarness::check(MemoryRecall::keywordMemorySelection(records, QStringLiteral("ab"), 5)
                               .isEmpty(),
                           "recall: sub-3-char latin does not tokenize");
        TestHarness::check(MemoryRecall::keywordMemorySelection(records, QStringLiteral("数"), 5)
                               .isEmpty(),
                           "recall: single CJK char does not tokenize");
        TestHarness::check(MemoryRecall::keywordMemorySelection(records, QStringLiteral("数据库"), 5)
                               == (QStringList() << QStringLiteral("m.md")),
                           "recall: multi-CJK word tokenizes and matches");
    }
    {
        // maxItems 封顶
        QVector<MemoryManager::MemoryRecord> records;
        records << rec(QStringLiteral("1.md"), QStringLiteral("alpha one"), QString())
                << rec(QStringLiteral("2.md"), QStringLiteral("alpha two"), QString())
                << rec(QStringLiteral("3.md"), QStringLiteral("alpha three"), QString());
        TestHarness::check(MemoryRecall::keywordMemorySelection(records, QStringLiteral("alpha"), 2)
                               .size() == 2,
                           "recall: maxItems caps the result");
    }

    // —— ④ buildRecallPrompt：catalog 行格式（空白折叠不降小写）+ 模板逐字 ——
    {
        QVector<MemoryManager::MemoryRecord> records;
        records << rec(QStringLiteral("m.md"), QStringLiteral("Deploy  Guide"), // 双空格应折叠
                       QStringLiteral("how  to  deploy"));
        const QString prompt = MemoryRecall::buildRecallPrompt(records, QStringLiteral("how to deploy?"));
        TestHarness::check(prompt.contains(QStringLiteral("0: Deploy Guide - how to deploy")),
                           "recall: prompt catalog line collapses whitespace, keeps case");
        TestHarness::check(prompt.startsWith(
                               QStringLiteral("Select memory records that are relevant")),
                           "recall: prompt template prefix verbatim");
        TestHarness::check(prompt.contains(QStringLiteral("Return [] when none are relevant.")),
                           "recall: prompt empty-answer instruction verbatim");
        TestHarness::check(prompt.endsWith(QStringLiteral("Current request:\nhow to deploy?\n\n"
                                                           "Memory catalog:\n0: Deploy Guide - how to deploy")),
                           "recall: prompt request/catalog layout");
    }

    // —— ⑤ parseRecallSelection：索引解析（整数门槛/越界/去重/封顶）——
    {
        QVector<MemoryManager::MemoryRecord> records;
        records << rec(QStringLiteral("r0.md"), QString(), QString())
                << rec(QStringLiteral("r1.md"), QString(), QString())
                << rec(QStringLiteral("r2.md"), QString(), QString());
        TestHarness::check(MemoryRecall::parseRecallSelection(QStringLiteral("[0, 2]"), records)
                               == (QStringList() << QStringLiteral("r0.md")
                                                 << QStringLiteral("r2.md")),
                           "recall: parses index array into filenames");
        TestHarness::check(MemoryRecall::parseRecallSelection(QStringLiteral("[0, 1.5, 2]"), records)
                               == (QStringList() << QStringLiteral("r0.md")
                                                 << QStringLiteral("r2.md")),
                           "recall: non-integer index skipped");
        TestHarness::check(MemoryRecall::parseRecallSelection(QStringLiteral("[-1, 3, 1]"), records)
                               == (QStringList() << QStringLiteral("r1.md")),
                           "recall: negative and out-of-range skipped");
        TestHarness::check(MemoryRecall::parseRecallSelection(QStringLiteral("[true, false, 1]"),
                                                              records)
                               == (QStringList() << QStringLiteral("r1.md")),
                           "recall: bool not treated as index (registered deviation)");
        TestHarness::check(MemoryRecall::parseRecallSelection(QStringLiteral("[0, 0, 1]"), records)
                               == (QStringList() << QStringLiteral("r0.md")
                                                 << QStringLiteral("r1.md")),
                           "recall: duplicate indices deduplicated");
        TestHarness::check(MemoryRecall::parseRecallSelection(QStringLiteral("not json at all"),
                                                             records)
                               .isEmpty(),
                           "recall: non-JSON reply yields empty selection");
    }
    {
        // kRecallMaxItems=5 封顶：6 个索引只取前 5
        QVector<MemoryManager::MemoryRecord> records;
        for (int i = 0; i < 6; ++i)
            records << rec(QStringLiteral("r%1.md").arg(i), QString(), QString());
        TestHarness::check(MemoryRecall::parseRecallSelection(QStringLiteral("[0, 1, 2, 3, 4, 5]"),
                                                              records)
                               .size() == 5,
                           "recall: selection capped at kRecallMaxItems");
    }

    return TestHarness::failCount() - before;
}
