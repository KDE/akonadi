/*
    SPDX-FileCopyrightText: 2008 Volker Krause <vkrause@kde.org>
    SPDX-FileCopyrightText: 2014 Daniel Vrátil <dvraitl@redhat.com>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "intervalcheck.h"
#include "storage/itemretrievalmanager.h"

#if defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN)
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QDBusPendingReply>
#endif

using namespace Akonadi::Server;

static const int MINIMUM_AUTOSYNC_INTERVAL = 5; // minutes
static const int MINIMUM_COLTREESYNC_INTERVAL = 5; // minutes
static const int MINIMUM_BATTERY_INTERVAL = 15; // minutes
static const int MINIMUM_POWERSAVER_INTERVAL = 60; // minutes

IntervalCheck::IntervalCheck(ItemRetrievalManager &itemRetrievalManager)
    : CollectionScheduler(QStringLiteral("IntervalCheck"), QThread::IdlePriority)
    , mItemRetrievalManager(itemRetrievalManager)
{
}

IntervalCheck::~IntervalCheck()
{
    quitThread();
}

// Called in secondary thread
void IntervalCheck::init()
{
    watchPowerState();
    CollectionScheduler::init();
}

void IntervalCheck::watchPowerState()
{
    // UPower is only available on Linux and the BSDs
#if defined(Q_OS_UNIX) && !defined(Q_OS_DARWIN)
    const auto watch = [this](const QString &service, const QString &path) {
        const QString propertiesInterface = QStringLiteral("org.freedesktop.DBus.Properties");
        auto bus = QDBusConnection::systemBus();
        bus.connect(service,
                    path,
                    propertiesInterface,
                    QStringLiteral("PropertiesChanged"),
                    this,
                    SLOT(slotPowerPropertiesChanged(QString, QVariantMap, QStringList)));

        auto message = QDBusMessage::createMethodCall(service, path, propertiesInterface, QStringLiteral("GetAll"));
        message << service; // the interface has the same name as the service
        auto watcher = new QDBusPendingCallWatcher(bus.asyncCall(message), this);
        connect(watcher, &QDBusPendingCallWatcher::finished, this, [this, service](QDBusPendingCallWatcher *watcher) {
            watcher->deleteLater();
            const QDBusPendingReply<QVariantMap> reply = *watcher;
            if (reply.isValid()) {
                slotPowerPropertiesChanged(service, reply.value(), {});
            }
        });
    };
    watch(QStringLiteral("org.freedesktop.UPower"), QStringLiteral("/org/freedesktop/UPower"));
    watch(QStringLiteral("org.freedesktop.UPower.PowerProfiles"), QStringLiteral("/org/freedesktop/UPower/PowerProfiles"));
#endif
}

// Called in secondary thread
void IntervalCheck::slotPowerPropertiesChanged(const QString &interface, const QVariantMap &changed, const QStringList &invalidated)
{
    Q_UNUSED(interface)
    Q_UNUSED(invalidated)
    // Already scheduled checks are kept, the new state is used when they are rescheduled
    mOnBattery = changed.value(QStringLiteral("OnBattery"), mOnBattery).toBool();
    if (const auto it = changed.constFind(QStringLiteral("ActiveProfile")); it != changed.cend()) {
        mPowerSaver = it->toString() == QLatin1StringView("power-saver");
    }
}

std::chrono::minutes IntervalCheck::scheduleAlignment() const
{
    return std::chrono::minutes{mOnBattery ? 5 : 0};
}

void IntervalCheck::requestCollectionSync(const Collection &collection)
{
    QMetaObject::invokeMethod(
        this,
        [this, collection]() {
            collectionExpired(collection);
        },
        Qt::QueuedConnection);
}

int IntervalCheck::collectionScheduleInterval(const Collection &collection)
{
    const int interval = collection.cachePolicyCheckInterval();
    if (!mOnBattery) {
        return interval;
    }
    return qMax(interval, mPowerSaver ? MINIMUM_POWERSAVER_INTERVAL : MINIMUM_BATTERY_INTERVAL);
}

bool IntervalCheck::hasChanged(const Collection &collection, const Collection &changed)
{
    return collection.cachePolicyCheckInterval() != changed.cachePolicyCheckInterval() || collection.enabled() != changed.enabled()
        || collection.syncPref() != changed.syncPref();
}

bool IntervalCheck::shouldScheduleCollection(const Collection &collection)
{
    return collection.cachePolicyCheckInterval() > 0
        && ((collection.syncPref() == Collection::True) || ((collection.syncPref() == Collection::Undefined) && collection.enabled()));
}

void IntervalCheck::collectionExpired(const Collection &collection)
{
    const QDateTime now(QDateTime::currentDateTime());

    if (collection.parentId() == 0) {
        const QString resourceName = collection.resource().name();

        const int interval = qMax(MINIMUM_COLTREESYNC_INTERVAL, collection.cachePolicyCheckInterval());

        const QDateTime lastExpectedCheck = now.addSecs(interval * -60);
        if (!mLastCollectionTreeSyncs.contains(resourceName) || mLastCollectionTreeSyncs.value(resourceName) < lastExpectedCheck) {
            mLastCollectionTreeSyncs.insert(resourceName, now);
            mItemRetrievalManager.triggerCollectionTreeSync(resourceName);
        }
    }

    // now on to the actual collection syncing
    const int interval = qMax(MINIMUM_AUTOSYNC_INTERVAL, collection.cachePolicyCheckInterval());

    const QDateTime lastExpectedCheck = now.addSecs(interval * -60);
    if (mLastChecks.contains(collection.id()) && mLastChecks.value(collection.id()) > lastExpectedCheck) {
        return;
    }
    mLastChecks.insert(collection.id(), now);
    mItemRetrievalManager.triggerCollectionSync(collection.resource().name(), collection.id());
}

#include "moc_intervalcheck.cpp"
