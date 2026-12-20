/*
    SPDX-FileCopyrightText: 2026 Till Adam <adam@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "manageaccountwidget.h"
#include "agentinstancemodel.h"
#include "qtest_akonadi.h"

#include <QAbstractItemView>
#include <QLineEdit>
#include <QPushButton>
#include <QTest>

using namespace Akonadi;

class ManageAccountWidgetTest : public QObject
{
    Q_OBJECT

private Q_SLOTS:
    void testProtectedAccount()
    {
        ManageAccountWidget widget(nullptr);
        auto view = widget.view();
        auto remove = widget.findChild<QPushButton *>(QStringLiteral("mRemoveAccountButton"));
        QVERIFY(remove);
        QTRY_VERIFY(view->model()->rowCount() >= 2);
        view->setCurrentIndex(view->model()->index(0, 0));
        const auto id = view->currentIndex().data(AgentInstanceModel::InstanceIdentifierRole).toString();
        QVERIFY(!id.isEmpty());
        QVERIFY(remove->isEnabled());
        widget.setSpecialCollectionIdentifier(id);
        QVERIFY(!remove->isEnabled());

        QTest::keyClick(view, Qt::Key_Down);
        QCOMPARE(view->currentIndex().row(), 1);
        QVERIFY(remove->isEnabled());
        QTest::keyClick(view, Qt::Key_Up);
        QCOMPARE(view->currentIndex().row(), 0);
        QVERIFY(!remove->isEnabled());

        QTest::keyClick(view, Qt::Key_Down);
        auto filter = widget.findChild<QLineEdit *>(QStringLiteral("mFilterAccount"));
        QVERIFY(filter);
        filter->setText(QStringLiteral("no-such-account"));
        QCOMPARE(view->model()->rowCount(), 0);
        QVERIFY(!remove->isEnabled());
    }

    void testEmptySelection()
    {
        ManageAccountWidget widget(nullptr);
        auto view = widget.view();
        auto remove = widget.findChild<QPushButton *>(QStringLiteral("mRemoveAccountButton"));
        QVERIFY(remove);
        QTRY_VERIFY(view->model()->rowCount() > 0);
        view->setCurrentIndex(view->model()->index(0, 0));
        QVERIFY(remove->isEnabled());
        view->clearSelection();
        QVERIFY(view->currentIndex().isValid());
        QVERIFY(!remove->isEnabled());
        view->selectionModel()->select(view->currentIndex(), QItemSelectionModel::Select);
        QVERIFY(remove->isEnabled());
    }
};

QTEST_AKONADIMAIN(ManageAccountWidgetTest)

#include "manageaccountwidgettest.moc"
