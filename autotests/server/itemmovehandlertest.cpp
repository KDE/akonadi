/*
    SPDX-FileCopyrightText: 2016 Daniel Vrátil <dvratil@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/
#include <QObject>

#include "storage/entity.h"

#include "aktest.h"
#include "entities.h"
#include "fakeakonadiserver.h"
#include "fakeitemretrievalmanager.h"

#include "private/scope_p.h"

#include <QTest>

using namespace Akonadi;
using namespace Akonadi::Server;

class ItemMoveHandlerTest : public QObject
{
    Q_OBJECT

    FakeAkonadiServer mAkonadi;

public:
    ItemMoveHandlerTest()
    {
        mAkonadi.init();
    }

    Protocol::FetchItemsResponse fetchResponse(quint64 id, const QString &rid, const QString &rrev, const QString &mt)
    {
        Protocol::FetchItemsResponse item;
        item.setId(id);
        item.setRemoteId(rid);
        item.setRemoteRevision(rrev);
        item.setMimeType(mt);
        return item;
    }

private Q_SLOTS:
    void testMove_data()
    {
        const Collection srcCol = Collection::retrieveByName(QStringLiteral("Collection B"));
        const Collection destCol = Collection::retrieveByName(QStringLiteral("Collection A"));

        QTest::addColumn<TestScenario::List>("scenarios");
        QTest::addColumn<Protocol::ChangeNotificationList>("expectedNotifications");
        QTest::addColumn<QVariant>("newValue");

        auto notificationTemplate = Protocol::ItemChangeNotificationPtr::create();
        notificationTemplate->setOperation(Protocol::ItemChangeNotification::Move);
        notificationTemplate->setResource("akonadi_fake_resource_0");
        notificationTemplate->setDestinationResource("akonadi_fake_resource_0");
        notificationTemplate->setSessionId(FakeAkonadiServer::instanceName().toLatin1());
        notificationTemplate->setParentCollection(srcCol.id());
        notificationTemplate->setParentDestCollection(destCol.id());

        {
            auto cmd = Protocol::MoveItemsCommandPtr::create(1, destCol.id());

            TestScenario::List scenarios;
            scenarios << FakeAkonadiServer::loginScenario() << TestScenario::create(5, TestScenario::ClientCmd, cmd)
                      << TestScenario::create(5, TestScenario::ServerCmd, Protocol::MoveItemsResponsePtr::create());

            auto notification = Protocol::ItemChangeNotificationPtr::create(*notificationTemplate);
            notification->setItems({fetchResponse(1, QStringLiteral("A"), QString(), QStringLiteral("application/octet-stream"))});

            QTest::newRow("move item") << scenarios << Protocol::ChangeNotificationList{notification} << QVariant::fromValue(destCol.id());
        }

        {
            auto cmd = Protocol::MoveItemsCommandPtr::create(QList<qint64>{2, 3}, destCol.id());

            TestScenario::List scenarios;
            scenarios << FakeAkonadiServer::loginScenario() << TestScenario::create(5, TestScenario::ClientCmd, cmd)
                      << TestScenario::create(5, TestScenario::ServerCmd, Protocol::MoveItemsResponsePtr::create());

            auto notification = Protocol::ItemChangeNotificationPtr::create(*notificationTemplate);
            notification->setItems({fetchResponse(3, QStringLiteral("C"), QString(), QStringLiteral("application/octet-stream")),
                                    fetchResponse(2, QStringLiteral("B"), QString(), QStringLiteral("application/octet-stream"))});

            QTest::newRow("move items") << scenarios << Protocol::ChangeNotificationList{notification} << QVariant::fromValue(destCol.id());
        }
    }

    void testMove()
    {
        QFETCH(TestScenario::List, scenarios);
        QFETCH(Protocol::ChangeNotificationList, expectedNotifications);
        QFETCH(QVariant, newValue);

        mAkonadi.setScenarios(scenarios);
        mAkonadi.runTest();

        auto notificationSpy = mAkonadi.notificationSpy();
        if (expectedNotifications.isEmpty()) {
            QVERIFY(notificationSpy->isEmpty() || notificationSpy->takeFirst().first().value<Protocol::ChangeNotificationList>().isEmpty());
            return;
        }
        QTRY_COMPARE(notificationSpy->count(), 1);
        // Only one notify call
        QCOMPARE(notificationSpy->first().count(), 1);
        const auto receivedNotifications = notificationSpy->first().first().value<Protocol::ChangeNotificationList>();
        QCOMPARE(receivedNotifications.size(), expectedNotifications.count());

        for (int i = 0; i < expectedNotifications.size(); i++) {
            QCOMPARE(*receivedNotifications.at(i).staticCast<Protocol::ItemChangeNotification>(),
                     *expectedNotifications.at(i).staticCast<Protocol::ItemChangeNotification>());
            const auto notification = receivedNotifications.at(i).staticCast<Protocol::ItemChangeNotification>();
            QCOMPARE(notification->parentDestCollection(), newValue.toInt());

            const auto ntfItems = notification->items();
            for (const auto &ntfItem : ntfItems) {
                const PimItem item = PimItem::retrieveById(ntfItem.id());
                QCOMPARE(item.collectionId(), newValue.toInt());
            }
        }
    }

    void testScopedMove_data()
    {
        QTest::addColumn<bool>("owner");
        QTest::addColumn<bool>("duplicate");
        QTest::addColumn<bool>("sameCollection");

        QTest::newRow("uncached owner") << true << false << false;
        QTest::newRow("other session") << false << false << false;
        QTest::newRow("duplicate id") << true << true << false;
        QTest::newRow("same collection") << true << false << true;
    }

    void testScopedMove()
    {
        QFETCH(bool, owner);
        QFETCH(bool, duplicate);
        QFETCH(bool, sameCollection);

        const auto source = Collection::retrieveByName(QStringLiteral("Collection B"));
        const auto destination = sameCollection ? source : Collection::retrieveByName(QStringLiteral("Collection A"));
        const auto resource = source.resource().name();

        PimItem item;
        item.setCollection(source);
        item.setMimeTypeId(MimeType::retrieveByName(QStringLiteral("application/octet-stream")).id());
        item.setRemoteId(QString::fromLatin1(QTest::currentDataTag()));
        QVERIFY(item.insert());

        auto &retriever = static_cast<FakeItemRetrievalManager &>(mAkonadi.itemRetrievalManager());
        QSignalSpy requests(&retriever, &FakeItemRetrievalManager::deliveryRequested);
        Protocol::ScopeContext context;
        context.setContext(Protocol::ScopeContext::Collection, source.id());
        QList<qint64> ids{item.id()};
        if (duplicate) {
            ids.append(item.id());
        }
        auto move = Protocol::MoveItemsCommandPtr::create(ids, context, destination.id());
        TestScenario::List scenarios;
        scenarios << FakeAkonadiServer::loginScenario(owner ? resource.toUtf8() : QByteArray()) << FakeAkonadiServer::selectResourceScenario(resource)
                  << TestScenario::create(5, TestScenario::ClientCmd, move)
                  << TestScenario::create(5, TestScenario::ServerCmd, Protocol::MoveItemsResponsePtr::create());
        mAkonadi.setScenarios(scenarios);
        mAkonadi.runTest();

        QCOMPARE(requests.size(), owner ? 0 : 1);
        auto moved = PimItem::retrieveById(item.id());
        QCOMPARE(moved.collectionId(), destination.id());
        QVERIFY(!moved.dirty());
        if (sameCollection) {
            QCOMPARE(moved.remoteId(), item.remoteId());
            QVERIFY(mAkonadi.notificationSpy()->isEmpty());
        } else {
            QVERIFY(moved.remoteId().isEmpty());
            const auto spy = mAkonadi.notificationSpy();
            QCOMPARE(spy->size(), 1);
            const auto notifications = spy->first().first().value<Protocol::ChangeNotificationList>();
            QCOMPARE(notifications.size(), 1);
            QCOMPARE(notifications.first()->type(), Protocol::Command::ItemChangeNotification);
            const auto moveNotification = notifications.first().staticCast<Protocol::ItemChangeNotification>();
            QCOMPARE(moveNotification->items().size(), 1);
            QCOMPARE(moveNotification->items().first().id(), item.id());
        }
        QVERIFY(moved.remove());
    }

    void testOwnerMoveWrongSource_data()
    {
        QTest::addColumn<bool>("sameCollection");
        QTest::newRow("stale batch") << false;
        QTest::newRow("stale no-op") << true;
    }

    void testOwnerMoveWrongSource()
    {
        QFETCH(bool, sameCollection);
        const auto source = Collection::retrieveByName(QStringLiteral("Collection B"));
        const auto destination = sameCollection ? source : Collection::retrieveByName(QStringLiteral("Collection A"));
        const auto resource = source.resource().name();
        const auto other = Collection::retrieveByName(QStringLiteral("Collection C"));
        PimItem stale;
        stale.setCollection(other);
        stale.setMimeTypeId(MimeType::retrieveByName(QStringLiteral("application/octet-stream")).id());
        stale.setRemoteId(QStringLiteral("stale"));
        QVERIFY(stale.insert());

        Protocol::ScopeContext context;
        context.setContext(Protocol::ScopeContext::Collection, source.id());
        auto move = Protocol::MoveItemsCommandPtr::create(QList<qint64>{6, stale.id()}, context, destination.id());
        auto error = Protocol::MoveItemsResponsePtr::create();
        error->setError(1, QStringLiteral("Not all items are in the source collection"));
        TestScenario::List scenarios;
        scenarios << FakeAkonadiServer::loginScenario(resource.toUtf8()) << FakeAkonadiServer::selectResourceScenario(resource)
                  << TestScenario::create(5, TestScenario::ClientCmd, Protocol::TransactionCommandPtr::create(Protocol::TransactionCommand::Begin))
                  << TestScenario::create(5, TestScenario::ServerCmd, Protocol::TransactionResponsePtr::create())
                  << TestScenario::create(6, TestScenario::ClientCmd, move) << TestScenario::create(6, TestScenario::ServerCmd, error)
                  << TestScenario::create(7, TestScenario::ClientCmd, Protocol::TransactionCommandPtr::create(Protocol::TransactionCommand::Rollback))
                  << TestScenario::create(7, TestScenario::ServerCmd, Protocol::TransactionResponsePtr::create());
        mAkonadi.setScenarios(scenarios);
        mAkonadi.runTest();

        QCOMPARE(PimItem::retrieveById(6).collectionId(), source.id());
        QCOMPARE(PimItem::retrieveById(6).remoteId(), QStringLiteral("F"));
        QCOMPARE(PimItem::retrieveById(stale.id()).collectionId(), other.id());
        QCOMPARE(PimItem::retrieveById(stale.id()).remoteId(), stale.remoteId());
        QVERIFY(stale.remove());
        QVERIFY(mAkonadi.notificationSpy()->isEmpty());
    }

    void testUndoMove_data()
    {
        QTest::addColumn<qint64>("itemId");
        QTest::addColumn<bool>("checkRevision");
        QTest::newRow("commit") << 5LL << false;
        QTest::newRow("rollback on dirty conflict") << 8LL << true;
    }

    void testUndoMove()
    {
        QFETCH(qint64, itemId);
        QFETCH(bool, checkRevision);
        const auto item = PimItem::retrieveById(itemId);
        const auto source = item.collection();
        const auto destination = Collection::retrieveByName(QStringLiteral("Collection A"));
        const auto resource = source.resource().name();

        TestScenario::List forward;
        forward << FakeAkonadiServer::loginScenario()
                << TestScenario::create(5, TestScenario::ClientCmd, Protocol::MoveItemsCommandPtr::create(item.id(), destination.id()))
                << TestScenario::create(5, TestScenario::ServerCmd, Protocol::MoveItemsResponsePtr::create());
        mAkonadi.setScenarios(forward);
        mAkonadi.runTest();
        const auto moved = PimItem::retrieveById(item.id());
        QCOMPARE(moved.collectionId(), destination.id());
        QVERIFY(moved.remoteId().isEmpty());
        QVERIFY(moved.dirty());

        Protocol::ScopeContext context;
        context.setContext(Protocol::ScopeContext::Collection, destination.id());
        auto undo = Protocol::MoveItemsCommandPtr::create(item.id(), context, source.id());
        auto restore = Protocol::ModifyItemsCommandPtr::create(item.id());
        restore->setRemoteId(item.remoteId());
        if (checkRevision) {
            restore->setOldRevision(moved.rev());
        }
        TestScenario::List reverse;
        reverse << FakeAkonadiServer::loginScenario(resource.toUtf8()) << FakeAkonadiServer::selectResourceScenario(resource)
                << TestScenario::create(5, TestScenario::ClientCmd, Protocol::TransactionCommandPtr::create(Protocol::TransactionCommand::Begin))
                << TestScenario::create(5, TestScenario::ServerCmd, Protocol::TransactionResponsePtr::create())
                << TestScenario::create(6, TestScenario::ClientCmd, undo)
                << TestScenario::create(6, TestScenario::ServerCmd, Protocol::MoveItemsResponsePtr::create())
                << TestScenario::create(7, TestScenario::ClientCmd, restore);
        if (checkRevision) {
            // The conflict must refer to the original collection, proving MOVE ran before STORE failed.
            auto error = Protocol::ModifyItemsResponsePtr::create();
            const auto message = QStringLiteral("[LRCONFLICT] Resource %1 tries to modify item %2 () (in collection %3)");
            error->setError(1, message.arg(resource).arg(item.id()).arg(source.id()));
            reverse << TestScenario::create(7, TestScenario::ServerCmd, error)
                    << TestScenario::create(8, TestScenario::ClientCmd, Protocol::TransactionCommandPtr::create(Protocol::TransactionCommand::Rollback));
        } else {
            reverse << TestScenario::create(7, TestScenario::ServerCmd, Protocol::ModifyItemsResponsePtr::create(item.id(), item.rev()))
                    << TestScenario::ignore(1) // The final STORE response contains the modification time.
                    << TestScenario::create(8, TestScenario::ClientCmd, Protocol::TransactionCommandPtr::create(Protocol::TransactionCommand::Commit));
        }
        reverse << TestScenario::create(8, TestScenario::ServerCmd, Protocol::TransactionResponsePtr::create());
        mAkonadi.setScenarios(reverse);
        mAkonadi.runTest();

        const auto restored = PimItem::retrieveById(item.id());
        if (checkRevision) {
            QCOMPARE(restored.collectionId(), destination.id());
            QVERIFY(restored.remoteId().isEmpty());
            QVERIFY(restored.dirty());
            QVERIFY(mAkonadi.notificationSpy()->isEmpty());
            return;
        }
        QCOMPARE(restored.collectionId(), source.id());
        QCOMPARE(restored.remoteId(), item.remoteId());
        QVERIFY(restored.dirty());
        const auto spy = mAkonadi.notificationSpy();
        QCOMPARE(spy->size(), 1);
        const auto notifications = spy->first().first().value<Protocol::ChangeNotificationList>();
        QVERIFY(!notifications.isEmpty());
        QCOMPARE(notifications.first()->type(), Protocol::Command::ItemChangeNotification);
        const auto move = notifications.first().staticCast<Protocol::ItemChangeNotification>();
        QCOMPARE(move->operation(), Protocol::ItemChangeNotification::Move);
        QCOMPARE(move->sessionId(), resource.toUtf8());
        QCOMPARE(move->parentCollection(), destination.id());
        QCOMPARE(move->parentDestCollection(), source.id());
    }
};

AKTEST_FAKESERVER_MAIN(ItemMoveHandlerTest)

#include "itemmovehandlertest.moc"
