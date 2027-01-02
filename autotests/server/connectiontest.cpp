/*
    SPDX-FileCopyrightText: 2026-2027 Laurent Montel <montel@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "aklocalserver.h"
#include "aktest.h"
#include "entities.h"
#include "fakeakonadiserver.h"
#include "notificationmanager.h"
#include "storage/datastore.h"
#include "storage/dbconfig.h"
#include "storage/querybuilder.h"

#include "private/datastream_p_p.h"
#include "private/protocol_p.h"

#include <QDir>
#include <QFile>
#include <QLocalSocket>
#include <QScopeGuard>
#include <QSqlDatabase>
#include <QTest>
#include <QThread>

#include <algorithm>

using namespace Akonadi;
using namespace Akonadi::Server;

class TestableDataStore : public DataStore
{
public:
    TestableDataStore()
        : DataStore(DbConfig::configuredDatabase())
    {
    }
};

// The service threads open their own connections at any time, DataStore ends the names with the thread's address
static qsizetype currentThreadConnectionCount()
{
    const QString suffix = QString::number(reinterpret_cast<qulonglong>(QThread::currentThread()));
    const QStringList names = QSqlDatabase::connectionNames();
    return std::ranges::count_if(names, [&suffix](const QString &name) {
        return name.endsWith(suffix);
    });
}

class ConnectionTest : public QObject
{
    Q_OBJECT

    FakeAkonadiServer mAkonadi;

public:
    ConnectionTest()
    {
        mAkonadi.setPopulateDb(false);
        mAkonadi.init();
    }

private Q_SLOTS:
    void init()
    {
        QueryBuilder qb(SchemaVersion::tableName(), QueryBuilder::Delete);
        QVERIFY(qb.exec());
        QVERIFY(SchemaVersion::retrieveAll().isEmpty());
    }

    void shouldSendErrorWhenSchemaVersionIsUnavailable()
    {
        // GIVEN
        auto hello = Protocol::HelloResponsePtr::create();
        hello->setError(1, QStringLiteral("Database is not available. Failed to read the scheme version"));
        mAkonadi.setScenarios({TestScenario::create(0, TestScenario::ServerCmd, hello)});

        // WHEN / THEN
        mAkonadi.runTest();
    }

    void shouldAcceptSubscriberWhenSchemaVersionIsUnavailable()
    {
        // GIVEN
        auto manager = AkThread::create<NotificationManager>();
        manager->waitForInitialized();
        AkLocalServer server;
        connect(&server, qOverload<quintptr>(&AkLocalServer::newConnection), manager.get(), &NotificationManager::registerConnection);
        QVERIFY(server.listen(FakeAkonadiServer::basePath() + QStringLiteral("/ntf.socket")));

        // WHEN
        QLocalSocket client;
        client.connectToServer(server.fullServerName());
        QVERIFY(client.waitForConnected());

        // THEN
        QTRY_VERIFY(client.bytesAvailable() > 0);
        Protocol::DataStream stream(&client);
        qint64 tag = -1;
        stream >> tag;
        QCOMPARE(tag, 0);
        const auto cmd = Protocol::deserialize(&client);
        QCOMPARE(cmd->type(), Protocol::Command::Hello);
        const auto &hello = Protocol::cmdCast<Protocol::HelloResponse>(cmd);
        QVERIFY(!hello.isError());
        QCOMPARE(hello.protocolVersion(), Protocol::version());
        QCOMPARE(hello.generation(), 0u);
        QCOMPARE(client.state(), QLocalSocket::ConnectedState);
    }

    void shouldNotLeakConnectionsWhenDatabaseCannotBeOpened()
    {
        // GIVEN
        const QString dbPath = DbConfig::configuredDatabase()->databaseName();
        const QString movedPath = dbPath + QStringLiteral(".moved");
        QVERIFY(QFile::rename(dbPath, movedPath));
        const auto restoreDb = qScopeGuard([&]() {
            QDir().rmdir(dbPath);
            QFile::rename(movedPath, dbPath);
        });
        // SQLite can't open a directory
        QVERIFY(QDir().mkdir(dbPath));
        const auto initialCount = currentThreadConnectionCount();
        TestableDataStore store;

        for (int i = 0; i < 3; ++i) {
            // WHEN
            QVERIFY(!store.database().isOpen());

            // THEN
            QCOMPARE(currentThreadConnectionCount(), initialCount + 1);
        }

        // WHEN
        store.close();

        // THEN
        QCOMPARE(currentThreadConnectionCount(), initialCount);
    }
};

AKTEST_FAKESERVER_MAIN(ConnectionTest)

#include "connectiontest.moc"
