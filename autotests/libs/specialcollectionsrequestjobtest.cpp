/*
    SPDX-FileCopyrightText: 2026 Till Adam <adam@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "specialcollectionsrequestjob.h"
#include "agentinstance.h"
#include "agentmanager.h"
#include "collectiondeletejob.h"
#include "collectionfetchjob.h"
#include "collectionfetchscope.h"
#include "qtest_akonadi.h"
#include "session.h"
#include "specialcollections.h"
#include "specialcollectionshelperjobs_p.h"

#include <KCoreConfigSkeleton>

#include <QFile>
#include <QSignalSpy>
#include <QTemporaryDir>

using namespace Akonadi;

namespace
{
class TestCollections : public SpecialCollections
{
public:
    explicit TestCollections(KCoreConfigSkeleton *settings)
        : SpecialCollections(settings)
    {
    }
};

class TestRequest : public SpecialCollectionsRequestJob
{
public:
    TestRequest(SpecialCollections *collections, const QVariantMap &options)
        : SpecialCollectionsRequestJob(collections)
    {
        setDefaultResourceType(QStringLiteral("akonadi_knut_resource"));
        setDefaultResourceOptions(options);
        setTypes({"test"});
        setNameForTypeMap({{"test", QStringLiteral("Test folder")}});
        requestDefaultCollection("test");
    }
};
}

class SpecialCollectionsRequestJobTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void initTestCase()
    {
        AkonadiTest::checkTestIsIsolated();
    }

    void recoverMissingRoot()
    {
        const QString resourceId = QStringLiteral("akonadi_knut_resource_2");
        auto agent = AgentManager::self()->instance(resourceId);
        QVERIFY(agent.isValid());
        QVERIFY(agent.isOnline());
        const auto agents = AgentManager::self()->instances().size();

        auto fetch = new CollectionFetchJob(Collection::root(), CollectionFetchJob::FirstLevel);
        fetch->fetchScope().setResource(resourceId);
        AKVERIFYEXEC(fetch);
        QCOMPARE(fetch->collections().size(), 1);
        const auto root = fetch->collections().constFirst();

        // Knut ignores changes from its own session. Remove only the cached
        // collection so that the resource can still rediscover it on sync.
        Session session(resourceId.toUtf8());
        auto remove = new CollectionDeleteJob(root, &session);
        AKVERIFYEXEC(remove);
        fetch = new CollectionFetchJob(Collection::root(), CollectionFetchJob::FirstLevel);
        fetch->fetchScope().setResource(resourceId);
        AKVERIFYEXEC(fetch);
        QVERIFY(fetch->collections().isEmpty());

        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QString id;
        KCoreConfigSkeleton settings(dir.filePath(QStringLiteral("testrc")));
        settings.addItemString(QStringLiteral("DefaultResourceId"), id, resourceId);

        agent.setIsOnline(false);
        QTRY_VERIFY(!AgentManager::self()->instance(resourceId).isOnline());
        auto offline = new DefaultResourceJob(&settings);
        QVERIFY(!offline->exec());
        QCOMPARE(offline->error(), Job::Unknown);
        QCOMPARE(AgentManager::self()->instances().size(), agents);

        agent.setIsOnline(true);
        QTRY_VERIFY(AgentManager::self()->instance(resourceId).isOnline());
        auto recover = new DefaultResourceJob(&settings);
        AKVERIFYEXEC(recover);
        const auto restored = recover->rootResourceCollection();
        QVERIFY(restored.isValid());
        QCOMPARE(restored.resource(), resourceId);
        QCOMPARE(restored.remoteId(), root.remoteId());
        QCOMPARE(AgentManager::self()->instances().size(), agents);

        auto again = new DefaultResourceJob(&settings);
        AKVERIFYEXEC(again);
        QCOMPARE(again->rootResourceCollection(), restored);
    }

    void staleResourceId_data()
    {
        QTest::addColumn<bool>("existingAgent");
        QTest::newRow("matching agent") << true;
        QTest::newRow("no matching agent") << false;
    }

    void staleResourceId()
    {
        QFETCH(bool, existingAgent);
        QTemporaryDir dir;
        QVERIFY(dir.isValid());
        QString id;
        KCoreConfigSkeleton settings(dir.filePath(QStringLiteral("testrc")));
        settings.addItemString(QStringLiteral("DefaultResourceId"), id);
        id = QStringLiteral("missing");
        QVERIFY(settings.save());
        TestCollections collections(&settings);
        auto manager = AgentManager::self();
        const auto count = manager->instances().size();
        auto agent = manager->instance(QStringLiteral("akonadi_knut_resource_0"));
        QVERIFY(agent.isValid());
        QVariantMap options;
        if (existingAgent) {
            const auto name = QStringLiteral("Existing test resource");
            agent.setName(name);
            QTRY_COMPARE(manager->instance(agent.identifier()).name(), name);
            options.insert(QStringLiteral("Name"), name);
        } else {
            options.insert(QStringLiteral("Name"), QStringLiteral("New test resource"));
            const auto path = dir.filePath(QStringLiteral("knut.xml"));
            QVERIFY(QFile::copy(QFINDTESTDATA("unittestenv/xdglocal/testdata-res3.xml"), path));
            options.insert(QStringLiteral("DataFile"), path);
        }

        TestRequest request(&collections, options);
        request.setAutoDelete(false);
        QSignalSpy finished(&request, &KJob::result);
        QTRY_COMPARE_WITH_TIMEOUT(finished.size(), 1, 10000);
        QVERIFY2(!request.error(), qPrintable(request.errorString()));
        QVERIFY(request.collection().isValid());
        settings.load();
        QCOMPARE(request.collection().resource(), id);
        QCOMPARE(manager->instances().size(), count + (existingAgent ? 0 : 1));
        if (existingAgent) {
            QCOMPARE(id, agent.identifier());
        } else {
            manager->removeInstance(manager->instance(id));
            QTRY_COMPARE(manager->instances().size(), count);
        }
    }
};

QTEST_AKONADI_CORE_MAIN(SpecialCollectionsRequestJobTest)

#include "specialcollectionsrequestjobtest.moc"
