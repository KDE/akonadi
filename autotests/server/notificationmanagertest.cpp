/*
    SPDX-FileCopyrightText: 2019 David Faure <faure@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "aktest.h"

#include "aggregatedfetchscope.h"
#include "entities.h"
#include "notificationmanager.h"
#include "notificationsubscriber.h"

#include <QObject>
#include <QTest>
#include <QThreadPool>

using namespace Akonadi;
using namespace Akonadi::Server;

class TestableNotificationSubscriber : public NotificationSubscriber
{
public:
    explicit TestableNotificationSubscriber(NotificationManager *manager)
        : NotificationSubscriber(manager)
    {
        mSubscriber = "TestSubscriber";
    }

    using NotificationSubscriber::disconnectSubscriber;
    using NotificationSubscriber::modifySubscription;
    using NotificationSubscriber::registerSubscriber;
};

class AcceptingNotificationSubscriber : public NotificationSubscriber
{
public:
    explicit AcceptingNotificationSubscriber(NotificationManager *manager)
        : NotificationSubscriber(manager)
    {
        mAllMonitored = true;
    }

    using NotificationSubscriber::disconnectSubscriber;
    using NotificationSubscriber::registerSubscriber;

    void writeNotification(const Protocol::ChangeNotificationPtr & /*notification*/) override
    {
    }
};

class NotificationManagerTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void testAggregatedFetchScope()
    {
        NotificationManager manager(AkThread::NoThread);
        QMetaObject::invokeMethod(&manager, &NotificationManager::init, Qt::DirectConnection);

        // first subscriber, A
        TestableNotificationSubscriber subscriberA(&manager);
        Protocol::CreateSubscriptionCommand createCmd;
        createCmd.setSession("session1");
        subscriberA.registerSubscriber(createCmd);
        QVERIFY(!manager.tagFetchScope()->fetchIdOnly());
        QVERIFY(manager.tagFetchScope()->fetchAllAttributes()); // default is true
        QVERIFY(!manager.collectionFetchScope()->fetchIdOnly());
        QVERIFY(!manager.collectionFetchScope()->fetchStatistics());

        // set A's subscription settings
        Protocol::ModifySubscriptionCommand modifyCmd;
        {
            Protocol::TagFetchScope tagFetchScope;
            tagFetchScope.setFetchIdOnly(true);
            tagFetchScope.setFetchAllAttributes(false);
            modifyCmd.setTagFetchScope(tagFetchScope);

            Protocol::CollectionFetchScope collectionFetchScope;
            collectionFetchScope.setFetchIdOnly(true);
            collectionFetchScope.setIncludeStatistics(true);
            modifyCmd.setCollectionFetchScope(collectionFetchScope);

            Protocol::ItemFetchScope itemFetchScope;
            itemFetchScope.setFetch(Protocol::ItemFetchScope::FullPayload);
            itemFetchScope.setFetch(Protocol::ItemFetchScope::AllAttributes);
            itemFetchScope.setFetch(Protocol::ItemFetchScope::Size);
            itemFetchScope.setFetch(Protocol::ItemFetchScope::MTime);
            itemFetchScope.setFetch(Protocol::ItemFetchScope::RemoteRevision);
            itemFetchScope.setFetch(Protocol::ItemFetchScope::Flags);
            itemFetchScope.setFetch(Protocol::ItemFetchScope::RemoteID);
            itemFetchScope.setFetch(Protocol::ItemFetchScope::GID);
            itemFetchScope.setFetch(Protocol::ItemFetchScope::Tags);
            itemFetchScope.setFetch(Protocol::ItemFetchScope::VirtReferences);
            modifyCmd.setItemFetchScope(itemFetchScope);
        }
        subscriberA.modifySubscription(modifyCmd);
        QVERIFY(manager.tagFetchScope()->fetchIdOnly());
        QVERIFY(!manager.tagFetchScope()->fetchAllAttributes());
        QVERIFY(manager.collectionFetchScope()->fetchIdOnly());
        QVERIFY(manager.collectionFetchScope()->fetchStatistics());
        QVERIFY(manager.itemFetchScope()->fullPayload());
        QVERIFY(manager.itemFetchScope()->allAttributes());

        // second subscriber, B
        TestableNotificationSubscriber subscriberB(&manager);
        subscriberB.registerSubscriber(createCmd);
        QVERIFY(!manager.tagFetchScope()->fetchIdOnly()); // A and B don't agree, so: false
        QVERIFY(manager.tagFetchScope()->fetchAllAttributes());
        QVERIFY(!manager.collectionFetchScope()->fetchIdOnly());
        QVERIFY(manager.collectionFetchScope()->fetchStatistics()); // at least one - so still true
        QVERIFY(manager.itemFetchScope()->fullPayload());
        QVERIFY(manager.itemFetchScope()->allAttributes());
        QVERIFY(manager.itemFetchScope()->fetchSize());
        QVERIFY(manager.itemFetchScope()->fetchMTime());
        QVERIFY(manager.itemFetchScope()->fetchRemoteRevision());
        QVERIFY(manager.itemFetchScope()->fetchFlags());
        QVERIFY(manager.itemFetchScope()->fetchRemoteId());
        QVERIFY(manager.itemFetchScope()->fetchGID());
        QVERIFY(manager.itemFetchScope()->fetchTags());
        QVERIFY(manager.itemFetchScope()->fetchVirtualReferences());

        // give it the same settings
        subscriberB.modifySubscription(modifyCmd);
        QVERIFY(manager.tagFetchScope()->fetchIdOnly()); // now they agree
        QVERIFY(!manager.tagFetchScope()->fetchAllAttributes());
        QVERIFY(manager.collectionFetchScope()->fetchIdOnly());
        QVERIFY(manager.collectionFetchScope()->fetchStatistics()); // no change for the "at least one" settings

        // revert B's settings, so we can check what happens when disconnecting
        modifyCmd.setTagFetchScope(Protocol::TagFetchScope());
        modifyCmd.setCollectionFetchScope(Protocol::CollectionFetchScope());
        subscriberB.modifySubscription(modifyCmd);
        QVERIFY(!manager.tagFetchScope()->fetchIdOnly());
        QVERIFY(manager.tagFetchScope()->fetchAllAttributes());
        QVERIFY(!manager.collectionFetchScope()->fetchIdOnly());
        QVERIFY(manager.collectionFetchScope()->fetchStatistics());

        // B goes away
        subscriberB.disconnectSubscriber();
        QVERIFY(manager.tagFetchScope()->fetchIdOnly()); // B cleaned up after itself, so A can have id-only again
        QVERIFY(!manager.tagFetchScope()->fetchAllAttributes());
        QVERIFY(manager.collectionFetchScope()->fetchIdOnly());
        QVERIFY(manager.collectionFetchScope()->fetchStatistics());

        // A goes away
        subscriberA.disconnectSubscriber();
        QVERIFY(!manager.collectionFetchScope()->fetchStatistics());
        QVERIFY(!manager.itemFetchScope()->fullPayload());
        QVERIFY(!manager.itemFetchScope()->allAttributes());
        QVERIFY(!manager.itemFetchScope()->fetchSize());
        QVERIFY(!manager.itemFetchScope()->fetchMTime());
        QVERIFY(!manager.itemFetchScope()->fetchRemoteRevision());
        QVERIFY(!manager.itemFetchScope()->fetchFlags());
        QVERIFY(!manager.itemFetchScope()->fetchRemoteId());
        QVERIFY(!manager.itemFetchScope()->fetchGID());
        QVERIFY(!manager.itemFetchScope()->fetchTags());
        QVERIFY(!manager.itemFetchScope()->fetchVirtualReferences());
    }

    // The notify threads must not use a subscriber that is being deleted
    void testDisconnectDuringDispatch()
    {
        NotificationManager manager(AkThread::NoThread);
        QMetaObject::invokeMethod(&manager, &NotificationManager::init, Qt::DirectConnection);

        Protocol::ChangeNotificationList notifications;
        for (int i = 0; i < 100; ++i) {
            Protocol::FetchItemsResponse item;
            item.setId(i + 1);
            auto msg = Protocol::ItemChangeNotificationPtr::create();
            msg->setOperation(Protocol::ItemChangeNotification::Add);
            msg->setItems({item});
            notifications << msg;
        }
        Protocol::CreateSubscriptionCommand createCmd;
        createCmd.setSubscriberName("subscriber");
        createCmd.setSession("session");

        for (int round = 0; round < 500; ++round) {
            QList<AcceptingNotificationSubscriber *> subscribers;
            for (int i = 0; i < 5; ++i) {
                auto subscriber = new AcceptingNotificationSubscriber(&manager);
                subscriber->registerSubscriber(createCmd);
                manager.mSubscribers.push_back(subscriber);
                subscribers << subscriber;
            }
            manager.slotNotify(notifications);
            manager.emitPendingNotifications();

            for (auto subscriber : std::as_const(subscribers)) {
                subscriber->disconnectSubscriber();
            }
            QCoreApplication::sendPostedEvents(nullptr, QEvent::DeferredDelete);
            manager.mNotifyThreadPool->waitForDone();

            // Drop the notifications about the subscribers themselves
            manager.emitPendingNotifications();
            QVERIFY(manager.mSubscribers.isEmpty());
        }
    }
};

AKTEST_MAIN(NotificationManagerTest)

#include "notificationmanagertest.moc"
