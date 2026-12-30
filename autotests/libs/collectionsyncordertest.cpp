/*
    SPDX-FileCopyrightText: 2026 David Larochette

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "../../src/agentbase/collectionsyncorder_p.h"
#include "collection.h"
#include "favoritecollectionattribute.h"
#include "qtest_akonadi.h"
#include "specialcollectionattribute.h"

#include <algorithm>

using namespace Akonadi;

namespace
{
Collection makeCollection(Collection::Id id, const QString &remoteId, const QByteArray &specialType = {}, bool favorite = false)
{
    Collection col(id);
    col.setRemoteId(remoteId);
    if (!specialType.isEmpty()) {
        col.attribute<SpecialCollectionAttribute>(Collection::AddIfMissing)->setCollectionType(specialType);
    }
    if (favorite) {
        col.attribute<FavoriteCollectionAttribute>(Collection::AddIfMissing);
    }
    return col;
}

// Two inboxes (an IMAP server reporting INBOX inside INBOX gives both the remote id ".INBOX"),
// two favorites, a trash folder and plain folders.
Collection::List collections()
{
    return {
        makeCollection(10, QStringLiteral(".Archives")),
        makeCollection(11, QStringLiteral(".Trash"), "trash"),
        makeCollection(12, QStringLiteral(".Work"), {}, true),
        makeCollection(13, QStringLiteral(".INBOX"), "inbox"),
        makeCollection(14, QStringLiteral(".Lists")),
        makeCollection(15, QStringLiteral(".INBOX")),
        makeCollection(16, QStringLiteral(".Family"), {}, true),
    };
}
} // namespace

class CollectionSyncOrderTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    // std::sort() requires a strict weak ordering: comp(a, a) is false and comp(a, b) implies !comp(b, a).
    void testStrictWeakOrdering()
    {
        const auto cols = collections();
        for (const auto &a : cols) {
            QVERIFY2(!sortCollectionsForSync(a, a), qPrintable(QStringLiteral("comp(%1, %1) is true").arg(a.id())));
            for (const auto &b : cols) {
                if (sortCollectionsForSync(a, b)) {
                    QVERIFY2(!sortCollectionsForSync(b, a), qPrintable(QStringLiteral("comp(%1, %2) and comp(%2, %1) are both true").arg(a.id()).arg(b.id())));
                }
            }
        }
    }

    void testOrder()
    {
        auto cols = collections();
        std::sort(cols.begin(), cols.end(), sortCollectionsForSync);
        QList<Collection::Id> ids;
        for (const auto &col : std::as_const(cols)) {
            ids << col.id();
        }
        // inboxes first, then favorites, then other folders, trash last; ties by id
        QCOMPARE(ids, (QList<Collection::Id>{13, 15, 12, 16, 10, 14, 11}));
    }
};

QTEST_AKONADI_CORE_MAIN(CollectionSyncOrderTest)

#include "collectionsyncordertest.moc"
