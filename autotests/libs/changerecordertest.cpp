/*
    SPDX-FileCopyrightText: 2007 Volker Krause <vkrause@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "changerecorder.h"
#include "agentmanager.h"
#include "itemcreatejob.h"
#include "itemdeletejob.h"
#include "itemfetchscope.h"
#include "itemmodifyjob.h"
#include "resourceselectjob_p.h"
#include "session.h"
#include "testattribute.h"

#include "qtest_akonadi.h"

#include <QFileInfo>
#include <QObject>
#include <QScopeGuard>
#include <QSettings>
#include <QTemporaryDir>

using namespace Akonadi;

Q_DECLARE_METATYPE(QSet<QByteArray>)

class ChangeRecorderTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        qRegisterMetaType<Akonadi::Item>();
        qRegisterMetaType<QSet<QByteArray>>();
        AkonadiTest::checkTestIsIsolated();
        AkonadiTest::setAllResourcesOffline();

        QVERIFY(settingsDir.isValid());
        settings = std::make_unique<QSettings>(settingsDir.filePath(QStringLiteral("recorder.ini")), QSettings::IniFormat);
    }

    // After each test
    void cleanup()
    {
        QFile::remove(changesFileName());
    }

    void testChangeRecorder_data()
    {
        QTest::addColumn<QStringList>("actions");

        QTest::newRow("nothingToReplay") << (QStringList() << QStringLiteral("rn"));
        QTest::newRow("nothingOneNothing") << (QStringList() << QStringLiteral("rn") << QStringLiteral("c2") << QStringLiteral("r2") << QStringLiteral("rn"));
        QTest::newRow("multipleItems") << (QStringList() << QStringLiteral("c1") << QStringLiteral("c2") << QStringLiteral("c3") << QStringLiteral("r1")
                                                         << QStringLiteral("c4") << QStringLiteral("r2") << QStringLiteral("r3") << QStringLiteral("r4")
                                                         << QStringLiteral("rn"));
        QTest::newRow("reload") << (QStringList() << QStringLiteral("c1") << QStringLiteral("c1") << QStringLiteral("c3") << QStringLiteral("reload")
                                                  << QStringLiteral("r1") << QStringLiteral("r1") << QStringLiteral("r3") << QStringLiteral("rn"));
        QTest::newRow("more") << (QStringList() << QStringLiteral("c1") << QStringLiteral("c2") << QStringLiteral("c3") << QStringLiteral("reload")
                                                << QStringLiteral("r1") << QStringLiteral("reload") << QStringLiteral("c4") << QStringLiteral("reload")
                                                << QStringLiteral("r2") << QStringLiteral("reload") << QStringLiteral("r3") << QStringLiteral("r4")
                                                << QStringLiteral("rn"));
        // FIXME: Due to the event compression in the server we simply expect a removal signal
        // QTest::newRow("modifyThenDelete") << (QStringList() << "c1" << "d1" << "r1" << "rn");
    }

    void testChangeRecorder()
    {
        QFETCH(QStringList, actions);
        QString lastAction;

        auto rec = createChangeRecorder();
        QVERIFY(rec->isEmpty());
        for (const QString &action : std::as_const(actions)) {
            qDebug() << action;
            if (action == QLatin1StringView("rn")) {
                replayNextAndExpectNothing(rec.get());
            } else if (action == QLatin1StringView("reload")) {
                // Check saving and loading from disk
                rec = createChangeRecorder();
            } else if (action.at(0) == QLatin1Char('c')) {
                // c1 = "trigger change on item 1"
                const int id = QStringView(action).mid(1).toInt();
                Q_ASSERT(id);
                triggerChange(id);
                if (action != lastAction) {
                    // enter event loop and wait for change notifications from the server
                    QVERIFY(AkonadiTest::akWaitForSignal(rec.get(), &ChangeRecorder::changesAdded, 1000));
                }
            } else if (action.at(0) == QLatin1Char('d')) {
                // d1 = "delete item 1"
                const int id = QStringView(action).mid(1).toInt();
                Q_ASSERT(id);
                triggerDelete(id);
                QTest::qWait(500);
            } else if (action.at(0) == QLatin1Char('r')) {
                // r1 = "replayNext and expect to get itemChanged(1)"
                const int id = QStringView(action).mid(1).toInt();
                Q_ASSERT(id);
                replayNextAndProcess(rec.get(), id);
            } else {
                QVERIFY2(false, qPrintable(QStringLiteral("Unsupported: ") + action));
            }
            lastAction = action;
        }
        QVERIFY(rec);
        QVERIFY(rec->isEmpty());
    }

    void testRemoteIdStoredAfterChange_data()
    {
        QTest::addColumn<bool>("stored");
        QTest::addColumn<bool>("flagsOnly");

        QTest::newRow("stored") << true << false;
        QTest::newRow("neverStored") << false << false;
        // With fetchChangedOnly() a flag change has no parts to fetch
        QTest::newRow("storedFlagsOnly") << true << true;
    }

    void testRemoteIdStoredAfterChange()
    {
        QFETCH(bool, stored);
        QFETCH(bool, flagsOnly);

        Item item(QStringLiteral("application/octet-stream"));
        item.setPayload(QByteArray("data"));
        auto create = new ItemCreateJob(item, Collection(AkonadiTest::collectionIdFromPath(QStringLiteral("res1/foo"))));
        AKVERIFYEXEC(create);
        const auto id = create->item().id();

        auto rec = createChangeRecorder();
        QVERIFY(rec->isEmpty());
        if (flagsOnly) {
            Item flagged(id);
            flagged.setFlag("\\SEEN");
            auto job = new ItemModifyJob(flagged);
            job->disableRevisionCheck();
            AKVERIFYEXEC(job);
        } else {
            triggerChange(id);
        }
        QTRY_VERIFY(!rec->isEmpty());

        // Without a recorder nothing marks the pending change for retrieval
        rec.reset();
        if (stored) {
            Session resource("akonadi_knut_resource_0");
            auto select = new ResourceSelectJob(QStringLiteral("akonadi_knut_resource_0"), &resource);
            AKVERIFYEXEC(select);
            Item update(id);
            update.setRemoteId(QStringLiteral("stored"));
            auto modify = new ItemModifyJob(update, &resource);
            modify->setIgnorePayload(true);
            AKVERIFYEXEC(modify);
        }

        rec = createChangeRecorder();
        rec->fetchChangedOnly(flagsOnly);
        QVERIFY(!rec->isEmpty());
        QSignalSpy changedSpy(rec.get(), &Monitor::itemChanged);
        rec->replayNext();
        QTRY_COMPARE(changedSpy.count(), 1);
        const auto replayed = changedSpy.at(0).at(0).value<Item>();
        QCOMPARE(replayed.id(), id);
        QCOMPARE(replayed.remoteId(), stored ? QStringLiteral("stored") : QString());
        rec->changeProcessed();
    }

    void testSaveKeepsPreviousFile()
    {
#ifdef Q_OS_WIN
        QSKIP("An open file can't be replaced on Windows");
#endif
        auto rec = createChangeRecorder();
        triggerChange(1);
        QTRY_VERIFY(!rec->isEmpty());

        QFile previous(changesFileName());
        QVERIFY(previous.open(QIODevice::ReadOnly | QIODevice::Unbuffered));
        const auto saved = previous.readAll();
        QVERIFY(!saved.isEmpty());

        triggerChange(2);
        QVERIFY(AkonadiTest::akWaitForSignal(rec.get(), &ChangeRecorder::changesAdded, 1000));

        // A crash while saving must leave the previous changes intact
        QVERIFY(previous.seek(0));
        QCOMPARE(previous.readAll(), saved);

        rec = createChangeRecorder();
        replayNextAndProcess(rec.get(), 1);
        replayNextAndProcess(rec.get(), 2);
        replayNextAndExpectNothing(rec.get());
    }

    void testReplayAfterFailedSave()
    {
        auto rec = createChangeRecorder();
        triggerChange(1);
        QTRY_VERIFY(!rec->isEmpty());

        const auto folder = QFileInfo(changesFileName()).absolutePath();
        const auto permissions = QFile::permissions(folder);
        {
            const auto restore = qScopeGuard([&] {
                QFile::setPermissions(folder, permissions);
            });
            QVERIFY(QFile::setPermissions(folder, QFile::ReadOwner | QFile::ExeOwner));
            if (QFileInfo(folder).isWritable()) {
                QSKIP("Can't make the folder read-only");
            }
            triggerChange(2);
            QVERIFY(AkonadiTest::akWaitForSignal(rec.get(), &ChangeRecorder::changesAdded, 1000));
        }

        // Removing the first change must also save the second one
        replayNextAndProcess(rec.get(), 1);
        rec = createChangeRecorder();
        replayNextAndProcess(rec.get(), 2);
        replayNextAndExpectNothing(rec.get());
    }

private:
    // See ChangeRecorderPrivate::notificationsFileName()
    QString changesFileName() const
    {
        return settings->fileName() + QStringLiteral("_changes.dat");
    }

    void triggerChange(Akonadi::Item::Id uid)
    {
        static int s_num = 0;
        Item item(uid);
        auto attr = item.attribute<TestAttribute>(Item::AddIfMissing);
        attr->data = QByteArray::number(++s_num);
        auto job = new ItemModifyJob(item);
        job->disableRevisionCheck();
        AKVERIFYEXEC(job);
    }

    void triggerDelete(Akonadi::Item::Id uid)
    {
        Item item(uid);
        auto job = new ItemDeleteJob(item);
        AKVERIFYEXEC(job);
    }

    void replayNextAndProcess(ChangeRecorder *rec, Akonadi::Item::Id expectedUid)
    {
        QSignalSpy nothingSpy(rec, &ChangeRecorder::nothingToReplay);
        QVERIFY(nothingSpy.isValid());
        QSignalSpy itemChangedSpy(rec, &Monitor::itemChanged);
        QVERIFY(itemChangedSpy.isValid());

        rec->replayNext();
        if (itemChangedSpy.isEmpty()) {
            QVERIFY(AkonadiTest::akWaitForSignal(rec, &Monitor::itemChanged, 1000));
        }
        QCOMPARE(itemChangedSpy.count(), 1);
        QCOMPARE(itemChangedSpy.at(0).at(0).value<Akonadi::Item>().id(), expectedUid);

        rec->changeProcessed();

        QCOMPARE(nothingSpy.count(), 0);
    }

    void replayNextAndExpectNothing(ChangeRecorder *rec)
    {
        QSignalSpy nothingSpy(rec, &ChangeRecorder::nothingToReplay);
        QVERIFY(nothingSpy.isValid());
        QSignalSpy itemChangedSpy(rec, &Monitor::itemChanged);
        QVERIFY(itemChangedSpy.isValid());

        rec->replayNext(); // emits nothingToReplay immediately

        QCOMPARE(itemChangedSpy.count(), 0);
        QCOMPARE(nothingSpy.count(), 1);
    }

    std::unique_ptr<ChangeRecorder> createChangeRecorder()
    {
        auto rec = std::make_unique<ChangeRecorder>();
        rec->setConfig(settings.get());
        rec->setAllMonitored();
        rec->itemFetchScope().fetchFullPayload();
        rec->itemFetchScope().fetchAllAttributes();
        rec->itemFetchScope().setCacheOnly(true);

        // Ensure we listen to a signal, otherwise MonitorPrivate::isLazilyIgnored will ignore notifications
        spies.push_back(std::make_unique<QSignalSpy>(rec.get(), &Monitor::itemChanged));

        QSignalSpy readySpy(rec.get(), &Monitor::monitorReady);
        if (!readySpy.wait()) {
            QTest::qFail("Failed to wait for Monitor", __FILE__, __LINE__);
            return nullptr;
        }

        return rec;
    }

    QTemporaryDir settingsDir;
    std::unique_ptr<QSettings> settings;
    std::vector<std::unique_ptr<QSignalSpy>> spies;
};

QTEST_AKONADI_CORE_MAIN(ChangeRecorderTest)

#include "changerecordertest.moc"
