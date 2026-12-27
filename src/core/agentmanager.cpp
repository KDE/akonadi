/*
    SPDX-FileCopyrightText: 2006-2008 Tobias Koenig <tokoe@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "agentmanager.h"
#include "agentmanager_p.h"

#include "agentinstance_p.h"
#include "agenttype_p.h"
#include "akonadicore_debug.h"
#include "collection.h"
#include "servermanager.h"
#include <QDBusConnection>
#include <QDBusPendingCallWatcher>

#include "shared/akranges.h"

#include <QDBusServiceWatcher>

using namespace Akonadi;
using namespace AkRanges;

// @cond PRIVATE

AgentInstance AgentManagerPrivate::createInstance(const AgentType &type)
{
    const QString &identifier = mManager->createAgentInstance(type.identifier());
    if (identifier.isEmpty()) {
        return AgentInstance();
    }

    return fillAgentInstanceLight(identifier);
}

void AgentManagerPrivate::agentTypeAdded(const QString &identifier)
{
    // Ignore agent types we already know about, for example because we called
    // readAgentTypes before.
    if (mTypes.contains(identifier)) {
        return;
    }

    if (mTypes.isEmpty()) {
        // The Akonadi ServerManager assumes that the server is up and running as soon
        // as it knows about at least one agent type.
        // If we Q_EMIT the typeAdded() signal here, it therefore thinks the server is
        // running. However, the AgentManager does not know about all agent types yet,
        // as the server might still have pending agentTypeAdded() signals, even though
        // it internally knows all agent types already.
        // This can cause situations where the client gets told by the ServerManager that
        // the server is running, yet the client will encounter an error because the
        // AgentManager doesn't know all types yet.
        //
        // Therefore, we read all agent types from the server here so they are known.
        readAgentTypes();
    }

    const AgentType type = fillAgentType(identifier);
    if (type.isValid()) {
        mTypes.insert(identifier, type);

        Q_EMIT mParent->typeAdded(type);
    }
}

void AgentManagerPrivate::agentTypeRemoved(const QString &typeName)
{
    auto it = mTypes.find(typeName);
    if (it == mTypes.cend()) {
        return;
    }

    const AgentType type = it.value();
    mTypes.erase(it);
    Q_EMIT mParent->typeRemoved(type);
}

void AgentManagerPrivate::agentInstanceAdded(const QString &identifier)
{
    // Don't block here: the Control process might itself be waiting for a reply from this process.
    const auto pending = std::make_shared<PendingInstance>();
    pending->replies = requestAgentInstance(identifier);
    if (const auto previous = mPendingInstances.value(identifier)) {
        pending->messages = previous->messages;
    }
    mPendingInstances.insert(identifier, pending);

    const auto &replies = pending->replies;
    const QList<QDBusPendingCall> calls{replies.type,
                                        replies.name,
                                        replies.status,
                                        replies.statusMessage,
                                        replies.progress,
                                        replies.online,
                                        replies.accountId,
                                        replies.activities,
                                        replies.activitiesEnabled};
    pending->remainingReplies = calls.size();
    for (const auto &call : calls) {
        auto watcher = new QDBusPendingCallWatcher(call, this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, identifier, pending](QDBusPendingCallWatcher *watcher) {
            watcher->deleteLater();
            // The instance might have been removed or added again in the meantime
            if (--pending->remainingReplies > 0 || mPendingInstances.value(identifier) != pending) {
                return;
            }
            mPendingInstances.remove(identifier);
            pendingInstanceFinished(identifier, *pending);
        });
    }
}

void AgentManagerPrivate::pendingInstanceFinished(const QString &identifier, const PendingInstance &pending)
{
    AgentInstance instance = fillAgentInstance(identifier, pending.replies);
    if (!instance.isValid()) {
        return;
    }
    for (const auto &change : pending.changes) {
        change(*instance.d);
    }

    // It is possible that this function is called when the instance is already
    // in our list we filled initially in the constructor.
    // This happens when the constructor is called during Akonadi startup, when
    // the agent processes are not fully loaded and have no D-Bus interface yet.
    // The server-side agent manager then emits the instance added signal when
    // the D-Bus interface for the agent comes up.
    // In this case, we simply notify that the instance status has changed.
    const bool newAgentInstance = !mInstances.contains(identifier);
    mInstances.insert(identifier, instance);
    if (newAgentInstance) {
        Q_EMIT mParent->instanceAdded(instance);
    } else {
        Q_EMIT mParent->instanceStatusChanged(instance);
    }

    for (const auto &[signal, message] : pending.messages) {
        Q_EMIT(mParent->*signal)(instance, message);
    }
}

void AgentManagerPrivate::sendMessage(const QString &identifier, MessageSignal signal, const QString &message)
{
    if (const auto it = mInstances.constFind(identifier); it != mInstances.cend()) {
        Q_EMIT(mParent->*signal)(it.value(), message);
    } else if (const auto pending = mPendingInstances.value(identifier)) {
        pending->messages.emplace_back(signal, message);
    }
}

AgentInstance *AgentManagerPrivate::changeInstance(const QString &identifier, const InstanceChange &change)
{
    if (const auto pending = mPendingInstances.value(identifier)) {
        pending->changes.append(change);
    }

    auto it = mInstances.find(identifier);
    if (it == mInstances.end()) {
        return nullptr;
    }
    change(*it->d);
    return &it.value();
}

void AgentManagerPrivate::agentInstanceRemoved(const QString &identifier)
{
    mPendingInstances.remove(identifier);

    auto it = mInstances.find(identifier);
    if (it == mInstances.cend()) {
        return;
    }

    const AgentInstance instance = it.value();
    mInstances.erase(it);
    Q_EMIT mParent->instanceRemoved(instance);
}

void AgentManagerPrivate::agentInstanceStatusChanged(const QString &identifier, int status, const QString &msg)
{
    const auto instance = changeInstance(identifier, [status, msg](AgentInstancePrivate &d) {
        d.mStatus = status;
        d.mStatusMessage = msg;
    });
    if (instance) {
        Q_EMIT mParent->instanceStatusChanged(*instance);
    }
}

void AgentManagerPrivate::agentInstanceProgressChanged(const QString &identifier, uint progress, const QString &msg)
{
    const auto instance = changeInstance(identifier, [progress, msg](AgentInstancePrivate &d) {
        d.mProgress = progress;
        if (!msg.isEmpty()) {
            d.mStatusMessage = msg;
        }
    });
    if (instance) {
        Q_EMIT mParent->instanceProgressChanged(*instance);
    }
}

void AgentManagerPrivate::agentInstanceWarning(const QString &identifier, const QString &msg)
{
    sendMessage(identifier, &AgentManager::instanceWarning, msg);
}

void AgentManagerPrivate::agentInstanceError(const QString &identifier, const QString &msg)
{
    sendMessage(identifier, &AgentManager::instanceError, msg);
}

void AgentManagerPrivate::agentInstanceOnlineChanged(const QString &identifier, bool state)
{
    const auto instance = changeInstance(identifier, [state](AgentInstancePrivate &d) {
        d.mIsOnline = state;
    });
    if (instance) {
        Q_EMIT mParent->instanceOnline(*instance, state);
    }
}

void AgentManagerPrivate::agentInstanceAccountIdChanged(const QString &identifier, const QString &accountId)
{
    const auto instance = changeInstance(identifier, [accountId](AgentInstancePrivate &d) {
        d.mAccountId = accountId;
    });
    if (instance) {
        Q_EMIT mParent->instanceAccountIdChanged(*instance, accountId);
    }
}

void AgentManagerPrivate::agentInstanceActivitiesChanged(const QString &identifier, const QStringList &activities)
{
    const auto instance = changeInstance(identifier, [activities](AgentInstancePrivate &d) {
        d.mActivities = activities;
    });
    if (instance) {
        Q_EMIT mParent->instanceActivitiesChanged(*instance);
    }
}

void AgentManagerPrivate::agentInstanceActivitiesEnabledChanged(const QString &identifier, bool enabled)
{
    const auto instance = changeInstance(identifier, [enabled](AgentInstancePrivate &d) {
        d.mActivitiesEnabled = enabled;
    });
    if (instance) {
        Q_EMIT mParent->instanceActivitiesChanged(*instance);
    }
}

void AgentManagerPrivate::agentInstanceNameChanged(const QString &identifier, const QString &name)
{
    const auto instance = changeInstance(identifier, [name](AgentInstancePrivate &d) {
        d.mName = name;
    });
    if (instance) {
        Q_EMIT mParent->instanceNameChanged(*instance);
    }
}

void AgentManagerPrivate::readAgentTypes()
{
    const QDBusReply<QStringList> types = mManager->agentTypes();
    if (types.isValid()) {
        const QStringList lst = types.value();
        for (const QString &type : lst) {
            const AgentType agentType = fillAgentType(type);
            if (agentType.isValid()) {
                mTypes.insert(type, agentType);
                Q_EMIT mParent->typeAdded(agentType);
            }
        }
    }
}

void AgentManagerPrivate::readAgentInstances()
{
    const QDBusReply<QStringList> instances = mManager->agentInstances();
    if (instances.isValid()) {
        // Callers expect the instances to be available right away, so this has to block.
        // Send all the requests first to only wait for one round trip.
        const QStringList lst = instances.value();
        QList<AgentInstanceReplies> replies;
        replies.reserve(lst.size());
        for (const QString &instance : lst) {
            replies.append(requestAgentInstance(instance));
        }
        for (qsizetype i = 0; i < lst.size(); ++i) {
            const AgentInstance agentInstance = fillAgentInstance(lst[i], replies[i]);
            if (agentInstance.isValid()) {
                mInstances.insert(lst[i], agentInstance);
                Q_EMIT mParent->instanceAdded(agentInstance);
            }
        }
    }
}

AgentType AgentManagerPrivate::fillAgentType(const QString &identifier) const
{
    AgentType type;
    type.d->mIdentifier = identifier;
    type.d->mName = mManager->agentName(identifier);
    type.d->mDescription = mManager->agentComment(identifier);
    type.d->mIconName = mManager->agentIcon(identifier);
    type.d->mMimeTypes = mManager->agentMimeTypes(identifier);
    type.d->mCapabilities = mManager->agentCapabilities(identifier);
    type.d->mCustomProperties = mManager->agentCustomProperties(identifier);

    return type;
}

void AgentManagerPrivate::setName(const AgentInstance &instance, const QString &name)
{
    mManager->setAgentInstanceName(instance.identifier(), name);
}

void AgentManagerPrivate::setOnline(const AgentInstance &instance, bool state)
{
    mManager->setAgentInstanceOnline(instance.identifier(), state);
}

void AgentManagerPrivate::setActivities(const AgentInstance &instance, const QStringList &activities)
{
    mManager->setAgentInstanceActivities(instance.identifier(), activities);
}

void AgentManagerPrivate::setActivitiesEnabled(const AgentInstance &instance, bool enabled)
{
    mManager->setAgentInstanceActivitiesEnabled(instance.identifier(), enabled);
}

void AgentManagerPrivate::configure(const AgentInstance &instance, qlonglong winId)
{
    mManager->agentInstanceConfigure(instance.identifier(), winId);
}

void AgentManagerPrivate::synchronize(const AgentInstance &instance)
{
    mManager->agentInstanceSynchronize(instance.identifier());
}

void AgentManagerPrivate::synchronizeCollectionTree(const AgentInstance &instance)
{
    mManager->agentInstanceSynchronizeCollectionTree(instance.identifier());
}

void AgentManagerPrivate::synchronizeTags(const AgentInstance &instance)
{
    mManager->agentInstanceSynchronizeTags(instance.identifier());
}

AgentManagerPrivate::AgentInstanceReplies AgentManagerPrivate::requestAgentInstance(const QString &identifier) const
{
    return {
        .type = mManager->agentInstanceType(identifier),
        .name = mManager->agentInstanceName(identifier),
        .status = mManager->agentInstanceStatus(identifier),
        .statusMessage = mManager->agentInstanceStatusMessage(identifier),
        .progress = mManager->agentInstanceProgress(identifier),
        .online = mManager->agentInstanceOnline(identifier),
        .accountId = mManager->agentInstanceAccountId(identifier),
        .activities = mManager->agentInstanceActivities(identifier),
        .activitiesEnabled = mManager->agentInstanceActivitiesEnabled(identifier),
    };
}

AgentInstance AgentManagerPrivate::fillAgentInstance(const QString &identifier, const AgentInstanceReplies &replies) const
{
    AgentInstance instance;

    const auto typeIt = mTypes.find(replies.type.value());
    if (typeIt == mTypes.cend()) {
        return instance;
    }

    instance.d->mType = typeIt.value();
    instance.d->mIdentifier = identifier;
    instance.d->mName = replies.name.value();
    instance.d->mStatus = replies.status.value();
    instance.d->mStatusMessage = replies.statusMessage.value();
    instance.d->mProgress = replies.progress.value();
    instance.d->mIsOnline = replies.online.value();
    instance.d->mAccountId = replies.accountId.value();
    instance.d->mActivities = replies.activities.value();
    instance.d->mActivitiesEnabled = replies.activitiesEnabled.value();

    return instance;
}

AgentInstance AgentManagerPrivate::fillAgentInstanceLight(const QString &identifier) const
{
    AgentInstance instance;

    const QString agentTypeIdentifier = mManager->agentInstanceType(identifier);
    // If akonadiserver isn't running properly agentTypeIdentifier will be empty.
    if (!agentTypeIdentifier.isEmpty()) {
        Q_ASSERT_X(mTypes.contains(agentTypeIdentifier), "fillAgentInstanceLight", "Requests non-existing agent type");

        instance.d->mType = mTypes.value(agentTypeIdentifier);
        instance.d->mIdentifier = identifier;
    } else {
        qCWarning(AKONADICORE_LOG) << "An empty agent instance for identifier " << identifier
                                   << " was encountered indicating that the Akonadi server is not operational. Returning an invalid instance.";
    }

    return instance;
}

void AgentManagerPrivate::createDBusInterface()
{
    mTypes.clear();
    mInstances.clear();
    mPendingInstances.clear();

    using AgentManagerIface = org::freedesktop::Akonadi::AgentManager;
    mManager = std::make_unique<AgentManagerIface>(ServerManager::serviceName(ServerManager::Control),
                                                   QStringLiteral("/AgentManager"),
                                                   QDBusConnection::sessionBus(),
                                                   mParent);

    connect(mManager.get(), &AgentManagerIface::agentTypeAdded, this, &AgentManagerPrivate::agentTypeAdded);
    connect(mManager.get(), &AgentManagerIface::agentTypeRemoved, this, &AgentManagerPrivate::agentTypeRemoved);
    connect(mManager.get(), &AgentManagerIface::agentInstanceAdded, this, &AgentManagerPrivate::agentInstanceAdded);
    connect(mManager.get(), &AgentManagerIface::agentInstanceRemoved, this, &AgentManagerPrivate::agentInstanceRemoved);
    connect(mManager.get(), &AgentManagerIface::agentInstanceStatusChanged, this, &AgentManagerPrivate::agentInstanceStatusChanged);
    connect(mManager.get(), &AgentManagerIface::agentInstanceProgressChanged, this, &AgentManagerPrivate::agentInstanceProgressChanged);
    connect(mManager.get(), &AgentManagerIface::agentInstanceNameChanged, this, &AgentManagerPrivate::agentInstanceNameChanged);
    connect(mManager.get(), &AgentManagerIface::agentInstanceWarning, this, &AgentManagerPrivate::agentInstanceWarning);
    connect(mManager.get(), &AgentManagerIface::agentInstanceError, this, &AgentManagerPrivate::agentInstanceError);
    connect(mManager.get(), &AgentManagerIface::agentInstanceOnlineChanged, this, &AgentManagerPrivate::agentInstanceOnlineChanged);
    connect(mManager.get(), &AgentManagerIface::agentInstanceAccountIdChanged, this, &AgentManagerPrivate::agentInstanceAccountIdChanged);
    connect(mManager.get(), &AgentManagerIface::agentInstanceActivitiesChanged, this, &AgentManagerPrivate::agentInstanceActivitiesChanged);
    connect(mManager.get(), &AgentManagerIface::agentInstanceActivitiesEnabledChanged, this, &AgentManagerPrivate::agentInstanceActivitiesEnabledChanged);

    if (mManager->isValid()) {
        readAgentTypes();
        readAgentInstances();
    }
}

AgentManager *AgentManagerPrivate::mSelf = nullptr;

AgentManager::AgentManager()
    : QObject(nullptr)
    , d(new AgentManagerPrivate(this))
{
    // needed for queued connections on our signals
    qRegisterMetaType<Akonadi::AgentType>();
    qRegisterMetaType<Akonadi::AgentInstance>();

    d->createDBusInterface();

    d->mServiceWatcher = std::make_unique<QDBusServiceWatcher>(ServerManager::serviceName(ServerManager::Control),
                                                               QDBusConnection::sessionBus(),
                                                               QDBusServiceWatcher::WatchForRegistration);
    connect(d->mServiceWatcher.get(), &QDBusServiceWatcher::serviceRegistered, this, [this]() {
        if (d->mTypes.isEmpty()) { // just to be safe
            d->readAgentTypes();
        }
        if (d->mInstances.isEmpty()) {
            d->readAgentInstances();
        }
    });
}

/// @endcond

AgentManager::~AgentManager() = default;

AgentManager *AgentManager::self()
{
    if (!AgentManagerPrivate::mSelf) {
        AgentManagerPrivate::mSelf = new AgentManager();
    }

    return AgentManagerPrivate::mSelf;
}

AgentType::List AgentManager::types() const
{
    // Maybe the Control process is up and ready but we haven't been to the event loop yet so
    // QDBusServiceWatcher hasn't notified us yet.
    // In that case make sure to do it here, to avoid going into Broken state.
    if (d->mTypes.isEmpty()) {
        d->readAgentTypes();
    }
    return d->mTypes | Views::values | Actions::toQVector;
}

AgentType AgentManager::type(const QString &identifier) const
{
    return d->mTypes.value(identifier);
}

AgentInstance::List AgentManager::instances() const
{
    return d->mInstances | Views::values | Actions::toQVector;
}

AgentInstance AgentManager::instance(const QString &identifier) const
{
    return d->mInstances.value(identifier);
}

void AgentManager::removeInstance(const AgentInstance &instance)
{
    d->mManager->removeAgentInstance(instance.identifier());
}

void AgentManager::synchronizeCollection(const Collection &collection)
{
    synchronizeCollection(collection, false);
}

void AgentManager::synchronizeCollection(const Collection &collection, bool recursive)
{
    const QString resId = collection.resource();
    Q_ASSERT(!resId.isEmpty());
    d->mManager->agentInstanceSynchronizeCollection(resId, collection.id(), recursive);
}

#include "moc_agentmanager.cpp"

#include "moc_agentmanager_p.cpp"
