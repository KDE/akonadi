/*
    SPDX-FileCopyrightText: 2006-2008 Tobias Koenig <tokoe@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#pragma once

#include "agentmanagerinterface.h"

#include "agentinstance.h"
#include "agenttype.h"

#include <QDBusPendingReply>
#include <QHash>
#include <QList>

#include <functional>
#include <memory>
#include <utility>

class QDBusServiceWatcher;

namespace Akonadi
{
class AgentInstancePrivate;
class AgentManager;

/**
 * \internal
 */
class AgentManagerPrivate : public QObject
{
    friend class AgentManager;

    Q_OBJECT
public:
    explicit AgentManagerPrivate(AgentManager *parent)
        : mParent(parent)
    {
    }

    /*
     * Used by AgentInstanceCreateJob
     */
    AgentInstance createInstance(const AgentType &type);

    void agentTypeAdded(const QString &identifier);
    void agentTypeRemoved(const QString &identifier);
    void agentInstanceAdded(const QString &identifier);
    void agentInstanceRemoved(const QString &identifier);
    void agentInstanceStatusChanged(const QString &identifier, int status, const QString &msg);
    void agentInstanceProgressChanged(const QString &identifier, uint progress, const QString &msg);
    void agentInstanceNameChanged(const QString &identifier, const QString &name);
    void agentInstanceWarning(const QString &identifier, const QString &msg);
    void agentInstanceError(const QString &identifier, const QString &msg);
    void agentInstanceOnlineChanged(const QString &identifier, bool state);
    void agentInstanceAccountIdChanged(const QString &identifier, const QString &accountId);
    void agentInstanceActivitiesChanged(const QString &identifier, const QStringList &activities);
    void agentInstanceActivitiesEnabledChanged(const QString &identifier, bool enabled);

    /**
     * Reads the information about all known agent types from the serverside
     * agent manager and updates mTypes, like agentTypeAdded() does.
     *
     * This will not remove agents from the internal map that are no longer on
     * the server.
     */
    void readAgentTypes();

    /**
     * Reads the information about all known agent instances from the server. If AgentManager
     * is created before the Akonadi.Control interface is registered, the agent
     * instances aren't immediately found then.
     */
    void readAgentInstances();

    void setName(const AgentInstance &instance, const QString &name);
    void setOnline(const AgentInstance &instance, bool state);
    void configure(const AgentInstance &instance, qlonglong winId);
    void synchronize(const AgentInstance &instance);
    void synchronizeCollectionTree(const AgentInstance &instance);
    void synchronizeTags(const AgentInstance &instance);
    void setActivities(const AgentInstance &instance, const QStringList &activities);
    void setActivitiesEnabled(const AgentInstance &instance, bool enabled);

    void createDBusInterface();

    AgentType fillAgentType(const QString &identifier) const;

    struct AgentInstanceReplies {
        QDBusPendingReply<QString> type;
        QDBusPendingReply<QString> name;
        QDBusPendingReply<int> status;
        QDBusPendingReply<QString> statusMessage;
        QDBusPendingReply<uint> progress;
        QDBusPendingReply<bool> online;
        QDBusPendingReply<QString> accountId;
        QDBusPendingReply<QStringList> activities;
        QDBusPendingReply<bool> activitiesEnabled;
    };

    using InstanceChange = std::function<void(AgentInstancePrivate &)>;
    using MessageSignal = void (AgentManager::*)(const AgentInstance &instance, const QString &message);

    struct PendingInstance {
        AgentInstanceReplies replies;
        int remainingReplies = 0;
        // Changes signaled while waiting for the replies
        QList<InstanceChange> changes;
        // Warnings and errors received while waiting for the replies
        QList<std::pair<MessageSignal, QString>> messages;
    };

    AgentInstanceReplies requestAgentInstance(const QString &identifier) const;
    /// Blocks if the replies have not been received yet
    AgentInstance fillAgentInstance(const QString &identifier, const AgentInstanceReplies &replies) const;
    void pendingInstanceFinished(const QString &identifier, const PendingInstance &pending);
    /// Applies the change and returns the updated instance, or nullptr if it isn't known (yet)
    AgentInstance *changeInstance(const QString &identifier, const InstanceChange &change);
    /// Emits the warning or error, once the instance is added if it is still pending
    void sendMessage(const QString &identifier, MessageSignal signal, const QString &message);
    AgentInstance fillAgentInstanceLight(const QString &identifier) const;

    static AgentManager *mSelf;

    AgentManager *mParent = nullptr;
    std::unique_ptr<org::freedesktop::Akonadi::AgentManager> mManager;

    QHash<QString, AgentType> mTypes;
    QHash<QString, AgentInstance> mInstances;
    QHash<QString, std::shared_ptr<PendingInstance>> mPendingInstances;

    std::unique_ptr<QDBusServiceWatcher> mServiceWatcher;
};

}
