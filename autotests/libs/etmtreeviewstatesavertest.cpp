/*
    SPDX-FileCopyrightText: 2026 Till Adam <adam@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "etmtreeviewstatesaver.h"

#include "entitytreemodel.h"
#include "fakemonitor.h"
#include "fakesession.h"

#include <KConfigGroup>
#include <KDescendantsProxyModel>
#include <KSharedConfig>

#include <QStandardPaths>
#include <QTest>

using namespace Akonadi;

class ETMTreeViewStateSaverTest : public QObject
{
    Q_OBJECT

private:
    static Collection topLevelCollection(Collection::Id id)
    {
        Collection col(id);
        col.setParentCollection(Collection::root());
        col.setContentMimeTypes({Collection::mimeType()});
        return col;
    }

private Q_SLOTS:
    void initTestCase()
    {
        QStandardPaths::setTestModeEnabled(true);
    }

    void shouldRestoreWhenExpandingInsertsRows()
    {
        const QString configGroup = QStringLiteral("ETMTreeViewStateSaverTest");
        KSharedConfig::openStateConfig()->group(configGroup).writeEntry("ExpandedItems", QStringList{QStringLiteral("c1"), QStringLiteral("c2")});

        FakeSession session("ETMTreeViewStateSaverTest", FakeSession::EndJobsImmediately);
        session.setAsDefaultSession();
        FakeMonitor monitor;
        monitor.setSession(&session);
        monitor.setCollectionMonitored(Collection::root());
        EntityTreeModel etm(&monitor);
        // Give the model a chance to create its root node
        QTest::qWait(100);

        const auto addCollection = [&etm](Collection::Id id) {
            return QMetaObject::invokeMethod(&etm, "collectionsFetched", Q_ARG(Akonadi::Collection::List, Collection::List{topLevelCollection(id)}));
        };

        KDescendantsProxyModel flatModel;
        flatModel.setExpandsByDefault(false);
        flatModel.setSourceModel(&etm);

        ETMTreeViewStateSaver saver;
        saver.setConfigGroup(configGroup);
        saver.setModel(&flatModel);

        // CollectionFilterProxyModel does this when it invalidates itself in filterAcceptsRow()
        connect(
            &flatModel,
            &KDescendantsProxyModel::sourceIndexExpanded,
            this,
            [&addCollection] {
                QVERIFY(addCollection(2));
            },
            Qt::SingleShotConnection);

        QVERIFY(addCollection(1));

        QCOMPARE(etm.rowCount(), 2);
        QVERIFY(flatModel.isSourceIndexExpanded(EntityTreeModel::modelIndexForCollection(&etm, Collection(1))));
        QVERIFY(flatModel.isSourceIndexExpanded(EntityTreeModel::modelIndexForCollection(&etm, Collection(2))));
    }
};

QTEST_MAIN(ETMTreeViewStateSaverTest)

#include "etmtreeviewstatesavertest.moc"
