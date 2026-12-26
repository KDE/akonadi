/*
    SPDX-FileCopyrightText: 2026 Till Adam <adam@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "collectionfilterproxymodel.h"

#include "entitytreemodel.h"

#include <QScopedValueRollback>
#include <QStandardItemModel>
#include <QTest>

using namespace Akonadi;

// Exposes whether the model is currently evaluating its filter.
class TestFilterProxyModel : public CollectionFilterProxyModel
{
public:
    bool isFiltering() const
    {
        return m_filtering;
    }

protected:
    bool filterAcceptsRow(int sourceRow, const QModelIndex &sourceParent) const override
    {
        const QScopedValueRollback guard(m_filtering, true);
        return CollectionFilterProxyModel::filterAcceptsRow(sourceRow, sourceParent);
    }

private:
    mutable bool m_filtering = false;
};

class CollectionFilterProxyModelTest : public QObject
{
    Q_OBJECT

private:
    static QStandardItem *collectionItem(Collection::Id id, const QString &mimeType)
    {
        Collection col(id);
        col.setContentMimeTypes({mimeType});
        auto *item = new QStandardItem(QString::number(id));
        item->setData(QVariant::fromValue(col), EntityTreeModel::CollectionRole);
        return item;
    }

private Q_SLOTS:
    void shouldNotInsertRowsWhileFiltering()
    {
        const QString mail = QStringLiteral("message/rfc822");
        QStandardItemModel model;
        TestFilterProxyModel filter;
        filter.addMimeTypeFilter(mail);
        filter.setSourceModel(&model);

        auto *visibleResource = collectionItem(1, Collection::mimeType());
        visibleResource->appendRow(collectionItem(2, mail));
        model.appendRow(visibleResource);
        QCOMPARE(filter.rowCount(), 1);

        // Nothing makes the filter look at this resource again when it gets its first wanted collection
        auto *hiddenResource = collectionItem(3, Collection::mimeType());
        model.insertRow(0, hiddenResource);
        hiddenResource->appendRow(collectionItem(4, mail));
        QCOMPARE(filter.rowCount(), 1);

        bool insertedWhileFiltering = false;
        connect(&filter, &QAbstractItemModel::rowsInserted, this, [&filter, &insertedWhileFiltering] {
            insertedWhileFiltering |= filter.isFiltering();
        });

        // The visible resource has moved, so filtering its children resets the filter
        QCOMPARE(filter.rowCount(filter.mapFromSource(visibleResource->index())), 1);

        QTRY_COMPARE(filter.rowCount(), 2);
        QVERIFY(!insertedWhileFiltering);
    }
};

QTEST_MAIN(CollectionFilterProxyModelTest)

#include "collectionfilterproxymodeltest.moc"
