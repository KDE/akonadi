/*
    SPDX-FileCopyrightText: 2026-2027 Laurent Montel <montel@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "entityorderproxymodel.h"
#include "entitytreemodel.h"
#include "fakemonitor.h"
#include "fakeserverdata.h"
#include "fakesession.h"

#include <KConfig>
#include <KConfigGroup>

#include <QIdentityProxyModel>
#include <QMimeData>
#include <QTest>

using namespace Akonadi;
using namespace Qt::Literals::StringLiterals;

static const char serverContent[] =
    "- C (inode/directory)   'Root'    1"
    "- - C (text/directory)  'Target'  1"
    "- - - C (text/directory) 'A'      1"
    "- - - C (text/directory) 'B'      1"
    "- - - C (text/directory) 'C'      1"
    "- - - C (text/directory) 'D'      1"
    "- - C (text/directory)  'Other'   1"
    "- - - C (text/directory) 'X'      1";

// Accepts drops without starting the akonadi jobs that would move the collections
class DropSinkProxyModel : public QIdentityProxyModel
{
    Q_OBJECT
public:
    using QIdentityProxyModel::QIdentityProxyModel;

    bool dropMimeData(const QMimeData *, Qt::DropAction, int, int, const QModelIndex &) override
    {
        ++dropCount;
        return true;
    }

    int dropCount = 0;
};

class EntityOrderProxyModelTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase();
    void cleanupTestCase();
    void testDropOrder_data();
    void testDropOrder();

private:
    FakeSession *m_fakeSession = nullptr;
};

void EntityOrderProxyModelTest::initTestCase()
{
    m_fakeSession = new FakeSession("EntityOrderProxyModelTest fake session", FakeSession::EndJobsImmediately);
    m_fakeSession->setAsDefaultSession();
}

void EntityOrderProxyModelTest::cleanupTestCase()
{
    delete m_fakeSession;
}

void EntityOrderProxyModelTest::testDropOrder_data()
{
    QTest::addColumn<QStringList>("savedOrder");
    QTest::addColumn<QStringList>("dropped");
    QTest::addColumn<int>("row");
    QTest::addColumn<QStringList>("expectedOrder");
    QTest::addColumn<int>("expectedMoves");

    const QStringList none;
    QTest::newRow("move-up") << none << QStringList{u"D"_s} << 1 << QStringList{u"A"_s, u"D"_s, u"B"_s, u"C"_s} << 0;
    QTest::newRow("move-down") << none << QStringList{u"A"_s} << 3 << QStringList{u"B"_s, u"C"_s, u"A"_s, u"D"_s} << 0;
    QTest::newRow("move-to-end") << none << QStringList{u"A"_s} << 4 << QStringList{u"B"_s, u"C"_s, u"D"_s, u"A"_s} << 0;
    QTest::newRow("first-onto-itself") << none << QStringList{u"A"_s} << 0 << QStringList{u"A"_s, u"B"_s, u"C"_s, u"D"_s} << 0;
    QTest::newRow("before-itself") << none << QStringList{u"C"_s} << 2 << QStringList{u"A"_s, u"B"_s, u"C"_s, u"D"_s} << 0;
    QTest::newRow("several-down") << none << QStringList{u"A"_s, u"B"_s} << 3 << QStringList{u"C"_s, u"A"_s, u"B"_s, u"D"_s} << 0;
    QTest::newRow("several-around-row") << none << QStringList{u"A"_s, u"D"_s} << 2 << QStringList{u"B"_s, u"A"_s, u"D"_s, u"C"_s} << 0;
    QTest::newRow("from-other-parent") << none << QStringList{u"X"_s} << 2 << QStringList{u"A"_s, u"B"_s, u"X"_s, u"C"_s, u"D"_s} << 1;
    QTest::newRow("saved-order-shorter-than-model") << QStringList{u"B"_s, u"A"_s} << QStringList{u"D"_s} << 4 << QStringList{u"B"_s, u"A"_s, u"D"_s} << 0;
}

void EntityOrderProxyModelTest::testDropOrder()
{
    QFETCH(const QStringList, savedOrder);
    QFETCH(const QStringList, dropped);
    QFETCH(const int, row);
    QFETCH(const QStringList, expectedOrder);
    QFETCH(const int, expectedMoves);

    // GIVEN
    auto monitor = new FakeMonitor(this);
    monitor->setSession(m_fakeSession);
    monitor->setCollectionMonitored(Collection::root());
    EntityTreeModel etm(monitor);
    FakeServerData serverData(&etm, m_fakeSession, monitor);
    serverData.setCommands(FakeJobResponse::interpret(&serverData, QString::fromLatin1(serverContent)));

    DropSinkProxyModel dropSink;
    dropSink.setSourceModel(&etm);
    EntityOrderProxyModel model;
    model.setSourceModel(&dropSink);
    model.sort(0);

    const auto indexOf = [&model](const QString &name) {
        return model.match(model.index(0, 0), Qt::DisplayRole, name, 1, Qt::MatchExactly | Qt::MatchCaseSensitive | Qt::MatchRecursive).value(0);
    };
    const auto collectionOf = [&indexOf](const QString &name) {
        return indexOf(name).data(EntityTreeModel::CollectionRole).value<Collection>();
    };
    const auto toConfig = [&collectionOf](const QStringList &names) {
        QStringList result;
        for (const QString &name : names) {
            result << u'c' + QString::number(collectionOf(name).id());
        }
        return result;
    };
    QTRY_COMPARE(model.rowCount(indexOf(u"Target"_s)), 4);
    QTRY_VERIFY(indexOf(u"X"_s).isValid());

    KConfig config(QString(), KConfig::SimpleConfig);
    KConfigGroup group(&config, u"Order"_s);
    const QString key = QString::number(collectionOf(u"Target"_s).id());
    if (!savedOrder.isEmpty()) {
        group.writeEntry(key, toConfig(savedOrder));
    }
    model.setOrderConfig(group);

    QList<QUrl> urls;
    for (const QString &name : dropped) {
        urls << collectionOf(name).url();
    }
    QMimeData mimeData;
    mimeData.setUrls(urls);

    // WHEN
    QVERIFY(model.dropMimeData(&mimeData, Qt::MoveAction, row, 0, indexOf(u"Target"_s)));

    // THEN
    QCOMPARE(group.readEntry(key, QStringList()), toConfig(expectedOrder));
    QCOMPARE(dropSink.dropCount, expectedMoves);
}

QTEST_MAIN(EntityOrderProxyModelTest)

#include "entityorderproxymodeltest.moc"
