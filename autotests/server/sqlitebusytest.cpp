/*
    SPDX-FileCopyrightText: 2026 Till Adam <adam@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "aktest.h"
#include "entities.h"
#include "fakeakonadiserver.h"
#include "storage/datastore.h"
#include "storage/querybuilder.h"

#include <QSqlDatabase>
#include <QSqlError>
#include <QTest>

using namespace Akonadi::Server;

class SqliteBusyTest : public QObject
{
    Q_OBJECT

    FakeAkonadiServer mAkonadi;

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
