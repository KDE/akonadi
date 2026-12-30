/*
    SPDX-FileCopyrightText: 2026 Till Adam <adam@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "collectioneditorcontroller.h"
#include "collectioncreatejob.h"
#include "collectiondeletejob.h"
#include "collectionfetchjob.h"
#include "entitydisplayattribute.h"
#include "qtest_akonadi.h"

#include <QColor>

using namespace Akonadi;
using namespace Qt::Literals::StringLiterals;

class CollectionEditorControllerTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void initTestCase()
    {
        AkonadiTest::checkTestIsIsolated();
    }

    void testSaveIconWithoutEntityDisplayAttribute()
    {
        Collection col;
        col.setName(u"no_display_attr_collection"_s);
        col.setContentMimeTypes({Collection::mimeType()});
        col.setParentCollection(Collection(AkonadiTest::collectionIdFromPath(u"res1"_s)));
        col.setRights(Collection::AllRights);

        auto *cj = new CollectionCreateJob(col, this);
        AKVERIFYEXEC(cj);
        col = cj->collection();
        QVERIFY(col.isValid());
        QVERIFY(!col.hasAttribute<EntityDisplayAttribute>());

        CollectionEditorController controller;
        controller.setCollectionId(col.id());
        QTRY_COMPARE(controller.displayName(), u"no_display_attr_collection"_s);
        QCOMPARE(controller.iconName(), QString());

        controller.setIconName(u"view-calendar"_s);
        controller.save();

        QTRY_VERIFY([&]() {
            auto *fj = new CollectionFetchJob(col, CollectionFetchJob::Base);
            if (!fj->exec() || fj->collections().size() != 1) {
                return false;
            }
            const auto *attr = fj->collections().at(0).attribute<EntityDisplayAttribute>();
            return attr && attr->iconName() == u"view-calendar"_s && attr->displayName() == u"no_display_attr_collection"_s;
        }());

        auto *dj = new CollectionDeleteJob(col, this);
        AKVERIFYEXEC(dj);
    }

    void testSaveIconPreservesExistingDisplayAttributes()
    {
        Collection col;
        col.setName(u"with_display_attr_collection"_s);
        col.setContentMimeTypes({Collection::mimeType()});
        col.setParentCollection(Collection(AkonadiTest::collectionIdFromPath(u"res1"_s)));
        col.setRights(Collection::AllRights);
        auto *attr = col.attribute<EntityDisplayAttribute>(Collection::AddIfMissing);
        attr->setDisplayName(u"Custom Name"_s);
        attr->setIconName(u"folder"_s);
        attr->setActiveIconName(u"folder-open"_s);
        attr->setBackgroundColor(QColor(0x11, 0x22, 0x33));

        auto *cj = new CollectionCreateJob(col, this);
        AKVERIFYEXEC(cj);
        col = cj->collection();
        QVERIFY(col.isValid());

        CollectionEditorController controller;
        controller.setCollectionId(col.id());
        QTRY_COMPARE(controller.displayName(), u"Custom Name"_s);
        QTRY_COMPARE(controller.iconName(), u"folder"_s);

        controller.setIconName(u"view-calendar"_s);
        controller.save();

        QTRY_VERIFY([&]() {
            auto *fj = new CollectionFetchJob(col, CollectionFetchJob::Base);
            if (!fj->exec() || fj->collections().size() != 1) {
                return false;
            }
            const auto *fetched = fj->collections().at(0).attribute<EntityDisplayAttribute>();
            return fetched && fetched->iconName() == u"view-calendar"_s && fetched->displayName() == u"Custom Name"_s
                && fetched->activeIconName() == u"folder-open"_s && fetched->backgroundColor() == QColor(0x11, 0x22, 0x33);
        }());

        auto *dj = new CollectionDeleteJob(col, this);
        AKVERIFYEXEC(dj);
    }

    void testSwitchToCollectionWithoutEntityDisplayAttributeClearsIconName()
    {
        Collection withAttr;
        withAttr.setName(u"switch_with_attr"_s);
        withAttr.setContentMimeTypes({Collection::mimeType()});
        withAttr.setParentCollection(Collection(AkonadiTest::collectionIdFromPath(u"res1"_s)));
        withAttr.setRights(Collection::AllRights);
        withAttr.attribute<EntityDisplayAttribute>(Collection::AddIfMissing)->setIconName(u"folder"_s);

        auto *cj1 = new CollectionCreateJob(withAttr, this);
        AKVERIFYEXEC(cj1);
        withAttr = cj1->collection();

        Collection withoutAttr;
        withoutAttr.setName(u"switch_without_attr"_s);
        withoutAttr.setContentMimeTypes({Collection::mimeType()});
        withoutAttr.setParentCollection(Collection(AkonadiTest::collectionIdFromPath(u"res1"_s)));
        withoutAttr.setRights(Collection::AllRights);

        auto *cj2 = new CollectionCreateJob(withoutAttr, this);
        AKVERIFYEXEC(cj2);
        withoutAttr = cj2->collection();

        CollectionEditorController controller;
        controller.setCollectionId(withAttr.id());
        QTRY_COMPARE(controller.iconName(), u"folder"_s);

        controller.setCollectionId(withoutAttr.id());
        QTRY_COMPARE(controller.displayName(), u"switch_without_attr"_s);
        QCOMPARE(controller.iconName(), QString());

        auto *dj1 = new CollectionDeleteJob(withAttr, this);
        AKVERIFYEXEC(dj1);
        auto *dj2 = new CollectionDeleteJob(withoutAttr, this);
        AKVERIFYEXEC(dj2);
    }
};

QTEST_AKONADI_CORE_MAIN(CollectionEditorControllerTest)

#include "collectioneditorcontrollertest.moc"
