/*
    SPDX-FileCopyrightText: 2026 Till Adam <adam@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "aktest.h"
#include "entities.h"
#include "fakeakonadiserver.h"
#include "storage/datastore.h"
#include "storage/dbconfig.h"
#include "storage/dbdeadlockcatcher.h"
#include "storage/querybuilder.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QSqlQuery>
#include <QTest>

using namespace Akonadi::Server;

class SqliteBusyTest : public QObject
{
    Q_OBJECT

    FakeAkonadiServer mAkonadi;
    QSqlDatabase mOtherConnection;

    static bool insertPartType(DataStore *store, const QString &name)
    {
        QueryBuilder qb(store, PartType::tableName(), QueryBuilder::Insert);
        qb.setColumnValue(PartType::nameColumn(), name);
        qb.setColumnValue(PartType::nsColumn(), QStringLiteral("ATR"));
        return qb.exec();
    }

public:
    SqliteBusyTest()
    {
        mAkonadi.init();
    }

private Q_SLOTS:
    void initTestCase()
    {
        const auto config = DbConfig::configuredDatabase();
        mOtherConnection = QSqlDatabase::addDatabase(config->driverName(), QStringLiteral("sqlitebusytest-other"));
        config->apply(mOtherConnection);
        mOtherConnection.setDatabaseName(config->databaseName());
        QVERIFY(mOtherConnection.open());
    }

    // A fetch that asks for a part type the server has not seen yet inserts it while its item query is
    // still open. When another connection has written in between, SQLite refuses with SQLITE_BUSY_SNAPSHOT.
    void testSnapshotConflictIsRetried()
    {
        auto store = DataStore::self();
        int attempts = 0;
        bool readOk = false;
        bool otherWriteOk = false;
        bool inserted = false;
        DbDeadlockCatcher catcher([&]() {
            ++attempts;
            QueryBuilder read(store, PartType::tableName(), QueryBuilder::Select);
            read.addColumn(PartType::idColumn());
            readOk = read.exec() && read.query().next();
            if (attempts == 1) {
                QSqlQuery query(mOtherConnection);
                otherWriteOk = query.exec(QStringLiteral("INSERT INTO PartTypeTable (name, ns) VALUES ('other', 'ATR')"));
            }
            inserted = insertPartType(store, QStringLiteral("conflicting"));
        });
        QVERIFY(readOk);
        QVERIFY(otherWriteOk);
        QCOMPARE(attempts, 2);
        QVERIFY(inserted);
    }

    // QSqlDatabase::lastError() keeps a failure, here of a rollback without a transaction
    void testCommitAfterDriverError()
    {
        auto store = DataStore::self();
        QVERIFY(!store->database().rollback());
        QVERIFY(store->database().lastError().isValid());

        QVERIFY(store->beginTransaction(QStringLiteral("after the error")));
        QVERIFY(insertPartType(store, QStringLiteral("after the error")));
        QVERIFY(store->commitTransaction());
    }
};

AKTEST_MAIN(SqliteBusyTest)

#include "sqlitebusytest.moc"
