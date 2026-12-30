/*
    SPDX-FileCopyrightText: 2026 Malte Zilinski
    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "collectionfetchjob.h"
#include "collectionfetchscope.h"
#include "qtest_akonadi.h"
#include "resourcebase.h"
#include "servermanager.h"

#include <QDBusInterface>
#include <algorithm>
#include <memory>

using namespace Akonadi;

class ProbeResource : public ResourceBase
{
    Q_OBJECT
public:
    explicit ProbeResource(const QString &id)
        : ResourceBase(id)
    {
    }
    using ResourceBase::scheduleCustomTask;
    using ResourceBase::setOnline;
    using ResourceBase::synchronizeCollection;
    using ResourceBase::synchronizeCollectionAttributes;
    using ResourceBase::synchronizeCollectionTree;
    using ResourceBase::synchronizeTags;
    using ResourceBase::taskDone;

    enum Mode {
        Full,
        Incremental,
        Streaming,
        Tags,
        CancelTags,
        Incomplete
    };
    Mode mode = Full;
    int calls = 0;
    bool holding = false;
    bool finished = false;

    void scheduleHeldTask()
    {
        scheduleCustomTask(this, "holdTask", {});
        scheduleCustomTask(this, "finishTask", {});
    }

private Q_SLOTS:
    void holdTask(const QVariant &)
    {
        holding = true;
    }

    void finishTask(const QVariant &)
    {
        finished = true;
        taskDone();
    }

private:
    void afterDelivery()
    {
        if (calls > 1) {
            scheduleCustomTask(this, "finishTask", {}, Append);
            return;
        }
        if (mode == CancelTags) {
            cancelTask();
            return;
        }
        setOnline(false);
        scheduleCustomTask(this, "holdTask", {}, Prepend);
        setOnline(true);
    }

    void retrieveCollections() override
    {
        ++calls;
        Collection folder;
        folder.setParentCollection(Collection::root());
        folder.setRemoteId(QString::number(mode));
        folder.setName(QString::number(mode));
        folder.setContentMimeTypes({Collection::mimeType()});
        if (mode == Incremental) {
            collectionsRetrievedIncremental({folder}, {});
        } else {
            if (mode == Streaming || mode == Incomplete) {
                setCollectionStreamingEnabled(true);
            }
            collectionsRetrieved({folder});
            if (mode == Streaming || (mode == Incomplete && calls > 1)) {
                collectionsRetrievalDone();
            }
        }
        afterDelivery();
    }

    void retrieveTags() override
    {
        ++calls;
        tagsRetrieved({}, {});
        afterDelivery();
    }

    void retrieveItems(const Collection &) override
    {
    }
    bool retrieveItems(const Item::List &, const QSet<QByteArray> &) override
    {
        return false;
    }
};

class OfflineSyncTest : public QObject
{
    Q_OBJECT
    std::unique_ptr<ProbeResource> resource;

private Q_SLOTS:
    void initTestCase()
    {
        AkonadiTest::checkTestIsIsolated();
        AkonadiTest::setAllResourcesOffline();
        const QString id = QStringLiteral("akonadi_probe_resource_0");
        QDBusInterface manager(ServerManager::serviceName(ServerManager::Server),
                               QStringLiteral("/ResourceManager"),
                               QStringLiteral("org.freedesktop.Akonadi.ResourceManager"));
        const auto reply = manager.call(QStringLiteral("addResourceInstance"), id, QStringList{QStringLiteral("Resource")});
        QVERIFY2(reply.type() != QDBusMessage::ErrorMessage, qPrintable(reply.errorMessage()));
        resource = std::make_unique<ProbeResource>(id);
        QSignalSpy initialized(resource.get(), &AgentBase::onlineChanged);
        QTRY_VERIFY(!initialized.isEmpty());
        resource->setOnline(true);
    }

    void testFailedLookup_data()
    {
        QTest::addColumn<bool>("attributes");
        QTest::newRow("collection") << false;
        QTest::newRow("attributes") << true;
    }

    void testFailedLookup()
    {
        // Given a running task and another one waiting behind it
        QFETCH(bool, attributes);
        resource->holding = false;
        resource->finished = false;
        resource->scheduleHeldTask();
        QTRY_VERIFY(resource->holding);

        // When looking up a collection to sync fails
        QSignalSpy errors(resource.get(), &AgentBase::error);
        if (attributes) {
            resource->synchronizeCollectionAttributes(999999999);
        } else {
            resource->synchronizeCollection(999999999);
        }
        QTRY_COMPARE(errors.size(), 1);

        // Then the running task should not be affected
        auto fetch = new CollectionFetchJob(Collection::root(), CollectionFetchJob::Base);
        AKVERIFYEXEC(fetch);
        QVERIFY(!resource->finished);
        resource->taskDone();
        QTRY_VERIFY(resource->finished);
    }

    void testInterruptedSync_data()
    {
        QTest::addColumn<ProbeResource::Mode>("mode");
        QTest::newRow("full") << ProbeResource::Full;
        QTest::newRow("incremental") << ProbeResource::Incremental;
        QTest::newRow("streaming") << ProbeResource::Streaming;
        QTest::newRow("tags") << ProbeResource::Tags;
        QTest::newRow("cancel-tags") << ProbeResource::CancelTags;
        QTest::newRow("incomplete") << ProbeResource::Incomplete;
    }

    void testInterruptedSync()
    {
        QFETCH(ProbeResource::Mode, mode);
        resource->mode = mode;
        resource->calls = 0;
        resource->holding = false;
        resource->finished = false;
        const bool tags = mode == ProbeResource::Tags || mode == ProbeResource::CancelTags;
        if (tags) {
            resource->synchronizeTags();
        } else {
            resource->synchronizeCollectionTree();
        }
        if (mode == ProbeResource::CancelTags) {
            QTRY_COMPARE(resource->calls, 1);
        } else {
            QTRY_VERIFY(resource->holding);
        }

        // A fetch on the same session waits for the interrupted sync to finish.
        auto *fetch = new CollectionFetchJob(Collection::root(), CollectionFetchJob::FirstLevel);
        fetch->fetchScope().setResource(resource->identifier());
        fetch->setAutoDelete(false);
        QScopedPointer<CollectionFetchJob, QScopedPointerDeleteLater> guard(fetch);
        QSignalSpy fetched(fetch, &KJob::result);
        QTRY_COMPARE(fetched.size(), 1);
        QVERIFY2(!fetch->error(), qPrintable(fetch->errorString()));
        QCOMPARE(resource->calls, 1);
        if (!tags) {
            const auto folders = fetch->collections();
            QCOMPARE(std::ranges::any_of(folders,
                                         [mode](const Collection &c) {
                                             return c.remoteId() == QString::number(mode);
                                         }),
                     mode != ProbeResource::Incomplete);
        }
        if (mode == ProbeResource::CancelTags) {
            resource->synchronizeTags();
        } else {
            resource->taskDone();
        }
        // The follow-up task can only start once the second sync has finished.
        QTRY_VERIFY(resource->finished);
        QCOMPARE(resource->calls, 2);
    }

    void testClearWhenIdle()
    {
        // Given a scheduler without a current task
        resource->setOnline(false);
        resource->finished = false;

        // When clearing it
        QDBusInterface debug(ServerManager::agentServiceName(ServerManager::Resource, resource->identifier()),
                             QStringLiteral("/Debug"),
                             QStringLiteral("org.kde.dfaure"));
        const auto reply = debug.call(QStringLiteral("clear"));
        QVERIFY2(reply.type() != QDBusMessage::ErrorMessage, qPrintable(reply.errorMessage()));

        // Then it should still run new tasks
        resource->setOnline(true);
        resource->scheduleCustomTask(resource.get(), "finishTask", {});
        QTRY_VERIFY(resource->finished);
    }
};

QTEST_AKONADI_CORE_MAIN(OfflineSyncTest)
#include "offlinesynctest.moc"
