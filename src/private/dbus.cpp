/*
    SPDX-FileCopyrightText: 2011 Volker Krause <vkrause@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "dbus_p.h"
#include "instance_p.h"

#include <QList>
#include <QStringView>

#include <array>

using namespace Akonadi;
using namespace Qt::Literals::StringLiterals;

namespace
{
constexpr QStringView ControlService = u"Control";
constexpr QStringView ControlLockService = u"Control.lock";
constexpr QStringView AgentServerService = u"AgentServer";
constexpr QStringView StorageJanitorService = u"Janitor";
constexpr QStringView UpgradingService = u"upgrading";

QString baseServiceName()
{
    // Flatpak only lets an application own names below its own ID by default, and
    // using them avoids any clash with the Akonadi server of the host.
    const QString flatpakId = qEnvironmentVariable("FLATPAK_ID");
    if (!flatpakId.isEmpty()) {
        return flatpakId + ".Akonadi"_L1;
    }
    return u"org.freedesktop.Akonadi"_s;
}

QString makeServiceName(QStringView name)
{
    QString service = baseServiceName();
    if (!name.isEmpty()) {
        service += u'.' + name;
    }
    if (Instance::hasIdentifier()) {
        service += u'.' + Instance::identifier();
    }
    return service;
}
} // namespace

QString DBus::serviceName(DBus::ServiceType serviceType)
{
    switch (serviceType) {
    case Server:
        return makeServiceName({});
    case Control:
        return makeServiceName(ControlService);
    case ControlLock:
        return makeServiceName(ControlLockService);
    case AgentServer:
        return makeServiceName(AgentServerService);
    case StorageJanitor:
        return makeServiceName(StorageJanitorService);
    case UpgradeIndicator:
        return makeServiceName(UpgradingService);
    }
    Q_ASSERT(!"WTF?");
    return QString();
}

std::optional<DBus::AgentService> DBus::parseAgentServiceName(const QString &serviceName)
{
    const QString prefix = baseServiceName() + u'.';
    if (!serviceName.startsWith(prefix)) {
        return std::nullopt;
    }
    const auto parts = QStringView(serviceName).mid(prefix.length()).split(u'.');
    if ((parts.size() == 2 && !Akonadi::Instance::hasIdentifier())
        || (parts.size() == 3 && Akonadi::Instance::hasIdentifier() && Akonadi::Instance::identifier() == parts.at(2))) {
        // switch on parts.at( 0 )
        if (parts.at(0) == QLatin1StringView("Agent")) {
            return AgentService{parts.at(1).toString(), DBus::Agent};
        } else if (parts.at(0) == QLatin1StringView("Resource")) {
            return AgentService{parts.at(1).toString(), DBus::Resource};
        } else if (parts.at(0) == QLatin1StringView("Preprocessor")) {
            return AgentService{parts.at(1).toString(), DBus::Preprocessor};
        } else {
            return std::nullopt;
        }
    }

    return std::nullopt;
}

QString DBus::agentServiceName(const QString &agentIdentifier, DBus::AgentType agentType)
{
    Q_ASSERT(!agentIdentifier.isEmpty());
    Q_ASSERT(agentType != Unknown);
    QString name;
    switch (agentType) {
    case Agent:
        name = u"Agent."_s;
        break;
    case Resource:
        name = u"Resource."_s;
        break;
    case Preprocessor:
        name = u"Preprocessor."_s;
        break;
    default:
        Q_ASSERT(!"WTF?");
    }
    name += agentIdentifier;
    return makeServiceName(name);
}

QString DBus::agentConfigServiceName(const QString &agentIdentifier)
{
    const QString name = "AgentConfig."_L1 + agentIdentifier;
    return makeServiceName(name);
}

QString DBus::specialCollectionsLockName()
{
    if (!qEnvironmentVariableIsEmpty("FLATPAK_ID")) {
        return makeServiceName(u"SpecialCollections");
    }
    // Historical name, without a dot before the instance
    return u"org.kde.pim.SpecialCollections"_s + Instance::identifier();
}

std::optional<QString> DBus::parseInstanceIdentifier(const QString &serviceName)
{
    const QString prefix = baseServiceName() + u'.';
    if (!serviceName.startsWith(prefix)) {
        return std::nullopt;
    }
    const auto name = QStringView(serviceName).mid(prefix.length());

    // ControlLockService has to be checked before ControlService, which is a prefix of it
    constexpr std::array services = {StorageJanitorService, UpgradingService, AgentServerService, ControlLockService, ControlService};
    for (const auto service : services) {
        if (name == service) {
            return std::nullopt;
        }
        if (name.startsWith(service) && name.at(service.length()) == u'.') {
            return name.mid(service.length() + 1).toString();
        }
    }

    // [0]type.[1]identifier.[2]instance or [0]instance
    const auto parts = name.split(u'.');
    if (parts[0] == u"Agent" || parts[0] == u"Resource" || parts[0] == u"Preprocessor") {
        return parts.size() == 3 ? std::optional(parts[2].toString()) : std::nullopt;
    }
    return parts[0].toString();
}
