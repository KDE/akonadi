/*
    SPDX-FileCopyrightText: 2011 Volker Krause <vkrause@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include <QObject>
#include <QTest>

#include "private/dbus_p.h"

#include "shared/aktest.h"

using namespace Akonadi;

Q_DECLARE_METATYPE(DBus::AgentType)

class DBusTest : public QObject
{
    Q_OBJECT
private Q_SLOTS:
    void init()
    {
        qunsetenv("FLATPAK_ID");
    }

    void testServiceName()
    {
        akTestSetInstanceIdentifier(QString());
        QCOMPARE(DBus::serviceName(DBus::Server), QLatin1StringView("org.freedesktop.Akonadi"));
        akTestSetInstanceIdentifier(QStringLiteral("foo"));
        QCOMPARE(DBus::serviceName(DBus::Server), QLatin1StringView("org.freedesktop.Akonadi.foo"));
    }

    void testParseAgentServiceName_data()
    {
        QTest::addColumn<QString>("instanceId");
        QTest::addColumn<QString>("serviceName");
        QTest::addColumn<QString>("agentId");
        QTest::addColumn<DBus::AgentType>("agentType");
        QTest::addColumn<bool>("valid");

        // generic invalid
        QTest::newRow("empty") << QString() << QString() << QString() << DBus::Unknown << false;
        QTest::newRow("wrong base") << QString() << "org.freedesktop.Agent.foo" << QString() << DBus::Unknown << false;
        QTest::newRow("wrong type") << QString() << "org.freedesktop.Akonadi.Randomizer.akonadi_maildir_resource_0" << QString() << DBus::Unknown << false;
        QTest::newRow("too long") << QString() << "org.freedesktop.Akonadi.Agent.akonadi_maildir_resource_0.foo.bar" << QString() << DBus::Unknown << false;

        // single instance cases
        QTest::newRow("agent, no multi-instance") << QString() << "org.freedesktop.Akonadi.Agent.akonadi_maildir_resource_0"
                                                  << "akonadi_maildir_resource_0" << DBus::Agent << true;
        QTest::newRow("resource, no multi-instance") << QString() << "org.freedesktop.Akonadi.Resource.akonadi_maildir_resource_0"
                                                     << "akonadi_maildir_resource_0" << DBus::Resource << true;
        QTest::newRow("preproc, no multi-instance") << QString() << "org.freedesktop.Akonadi.Preprocessor.akonadi_maildir_resource_0"
                                                    << "akonadi_maildir_resource_0" << DBus::Preprocessor << true;
        QTest::newRow("multi-instance name in single-instance setup")
            << QString() << "org.freedesktop.Akonadi.Agent.akonadi_maildir_resource_0.foo" << QString() << DBus::Unknown << false;

        // multi-instance cases
        QTest::newRow("agent, multi-instance") << "foo"
                                               << "org.freedesktop.Akonadi.Agent.akonadi_maildir_resource_0.foo"
                                               << "akonadi_maildir_resource_0" << DBus::Agent << true;
        QTest::newRow("resource, multi-instance") << "foo"
                                                  << "org.freedesktop.Akonadi.Resource.akonadi_maildir_resource_0.foo"
                                                  << "akonadi_maildir_resource_0" << DBus::Resource << true;
        QTest::newRow("preproc, multi-instance") << "foo"
                                                 << "org.freedesktop.Akonadi.Preprocessor.akonadi_maildir_resource_0.foo"
                                                 << "akonadi_maildir_resource_0" << DBus::Preprocessor << true;
        QTest::newRow("single-instance name in multi-instance setup")
            << "foo"
            << "org.freedesktop.Akonadi.Agent.akonadi_maildir_resource_0" << QString() << DBus::Unknown << false;
    }

    void testParseAgentServiceName()
    {
        QFETCH(QString, instanceId);
        QFETCH(QString, serviceName);
        QFETCH(QString, agentId);
        QFETCH(DBus::AgentType, agentType);
        QFETCH(bool, valid);

        akTestSetInstanceIdentifier(instanceId);

        const auto service = DBus::parseAgentServiceName(serviceName);
        QCOMPARE(service.has_value(), valid);
        if (service.has_value()) {
            QCOMPARE(service->identifier, agentId);
            QCOMPARE(service->agentType, agentType);
        }
    }

    void testAgentServiceName()
    {
        akTestSetInstanceIdentifier(QString());
        QCOMPARE(DBus::agentServiceName(QStringLiteral("akonadi_maildir_resource_0"), DBus::Agent),
                 QStringLiteral("org.freedesktop.Akonadi.Agent.akonadi_maildir_resource_0"));

        akTestSetInstanceIdentifier(QStringLiteral("foo"));
        QCOMPARE(DBus::agentServiceName(QStringLiteral("akonadi_maildir_resource_0"), DBus::Agent),
                 QStringLiteral("org.freedesktop.Akonadi.Agent.akonadi_maildir_resource_0.foo"));
    }

    void testParseInstanceIdentifier_data()
    {
        QTest::addColumn<QString>("serviceName");
        QTest::addColumn<bool>("hasInstance");

        QTest::newRow("server") << QStringLiteral("org.freedesktop.Akonadi") << false;
        QTest::newRow("server instance") << QStringLiteral("org.freedesktop.Akonadi.instance") << true;
        QTest::newRow("control") << QStringLiteral("org.freedesktop.Akonadi.Control") << false;
        QTest::newRow("control instance") << QStringLiteral("org.freedesktop.Akonadi.Control.instance") << true;
        QTest::newRow("control lock") << QStringLiteral("org.freedesktop.Akonadi.Control.lock") << false;
        QTest::newRow("control lock instance") << QStringLiteral("org.freedesktop.Akonadi.Control.lock.instance") << true;
        QTest::newRow("janitor") << QStringLiteral("org.freedesktop.Akonadi.Janitor") << false;
        QTest::newRow("janitor instance") << QStringLiteral("org.freedesktop.Akonadi.Janitor.instance") << true;
        QTest::newRow("agentserver") << QStringLiteral("org.freedesktop.Akonadi.AgentServer") << false;
        QTest::newRow("agentserver instance") << QStringLiteral("org.freedesktop.Akonadi.AgentServer.instance") << true;
        QTest::newRow("upgrading") << QStringLiteral("org.freedesktop.Akonadi.upgrading") << false;
        QTest::newRow("upgrading instance") << QStringLiteral("org.freedesktop.Akonadi.upgrading.instance") << true;
        QTest::newRow("agent") << QStringLiteral("org.freedesktop.Akonadi.Agent.akonadi_agent_identifier") << false;
        QTest::newRow("agent instance") << QStringLiteral("org.freedesktop.Akonadi.Agent.akonadi_agent_identifier.instance") << true;
        QTest::newRow("resource") << QStringLiteral("org.freedesktop.Akonadi.Resource.akonadi_resource_identifier") << false;
        QTest::newRow("resource instance") << QStringLiteral("org.freedesktop.Akonadi.Resource.akonadi_resource_identifier.instance") << true;
        QTest::newRow("preprocessor") << QStringLiteral("org.freedesktop.Akonadi.Preprocessor.akonadi_preprocessor_identifier") << false;
        QTest::newRow("preprocessor instance") << QStringLiteral("org.freedesktop.Akonadi.Preprocessor.akonadi_preprocessor_identifier.instance") << true;
    }

    void testParseInstanceIdentifier()
    {
        QFETCH(QString, serviceName);
        QFETCH(bool, hasInstance);

        const auto identifier = DBus::parseInstanceIdentifier(serviceName);
        QCOMPARE(identifier.has_value(), hasInstance);
        if (hasInstance) {
            QCOMPARE(*identifier, QStringLiteral("instance"));
        }
    }

    void testAgentConfigServiceName()
    {
        akTestSetInstanceIdentifier(QString());
        QCOMPARE(DBus::agentConfigServiceName(QStringLiteral("akonadi_maildir_resource_0")),
                 QStringLiteral("org.freedesktop.Akonadi.AgentConfig.akonadi_maildir_resource_0"));

        akTestSetInstanceIdentifier(QStringLiteral("foo"));
        QCOMPARE(DBus::agentConfigServiceName(QStringLiteral("akonadi_maildir_resource_0")),
                 QStringLiteral("org.freedesktop.Akonadi.AgentConfig.akonadi_maildir_resource_0.foo"));
    }

    void testSpecialCollectionsLockName()
    {
        akTestSetInstanceIdentifier(QString());
        QCOMPARE(DBus::specialCollectionsLockName(), QStringLiteral("org.kde.pim.SpecialCollections"));

        akTestSetInstanceIdentifier(QStringLiteral("foo"));
        QCOMPARE(DBus::specialCollectionsLockName(), QStringLiteral("org.kde.pim.SpecialCollectionsfoo"));
    }

    void testFlatpak_data()
    {
        QTest::addColumn<QString>("instanceId");
        QTest::addColumn<QString>("suffix");

        QTest::newRow("no instance") << QString() << QString();
        QTest::newRow("instance") << QStringLiteral("foo") << QStringLiteral(".foo");
    }

    void testFlatpak()
    {
        QFETCH(QString, instanceId);
        QFETCH(QString, suffix);

        // More components than org.freedesktop.Akonadi
        qputenv("FLATPAK_ID", "org.kde.merkuro.nightly");
        akTestSetInstanceIdentifier(instanceId);
        const auto expectedInstance = instanceId.isEmpty() ? std::nullopt : std::optional(instanceId);
        const QString agentId = QStringLiteral("akonadi_maildir_resource_0");

        const QString server = DBus::serviceName(DBus::Server);
        QCOMPARE(server, QStringLiteral("org.kde.merkuro.nightly.Akonadi") + suffix);
        QCOMPARE(DBus::parseInstanceIdentifier(server), expectedInstance);

        const QString lock = DBus::serviceName(DBus::ControlLock);
        QCOMPARE(lock, QStringLiteral("org.kde.merkuro.nightly.Akonadi.Control.lock") + suffix);
        QCOMPARE(DBus::parseInstanceIdentifier(lock), expectedInstance);

        const QString resource = DBus::agentServiceName(agentId, DBus::Resource);
        QCOMPARE(resource, QStringLiteral("org.kde.merkuro.nightly.Akonadi.Resource.akonadi_maildir_resource_0") + suffix);
        QCOMPARE(DBus::parseInstanceIdentifier(resource), expectedInstance);
        const auto service = DBus::parseAgentServiceName(resource);
        QVERIFY(service.has_value());
        QCOMPARE(service->identifier, agentId);
        QCOMPARE(service->agentType, DBus::Resource);

        QCOMPARE(DBus::agentConfigServiceName(agentId), QStringLiteral("org.kde.merkuro.nightly.Akonadi.AgentConfig.akonadi_maildir_resource_0") + suffix);
        QCOMPARE(DBus::specialCollectionsLockName(), QStringLiteral("org.kde.merkuro.nightly.Akonadi.SpecialCollections") + suffix);
        QVERIFY(!DBus::parseAgentServiceName(QStringLiteral("org.freedesktop.Akonadi.Resource.akonadi_maildir_resource_0") + suffix).has_value());
    }
};

AKTEST_MAIN(DBusTest)

#include "akdbustest.moc"
