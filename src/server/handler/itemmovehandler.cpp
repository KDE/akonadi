/*
    SPDX-FileCopyrightText: 2009 Volker Krause <vkrause@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#include "itemmovehandler.h"

#include "akonadi.h"
#include "cachecleaner.h"
#include "connection.h"
#include "handlerhelper.h"
#include "storage/datastore.h"
#include "storage/itemqueryhelper.h"
#include "storage/itemretrievalmanager.h"
#include "storage/itemretriever.h"
#include "storage/selectquerybuilder.h"
#include "storage/transaction.h"

#include <QSet>

using namespace Akonadi;
using namespace Akonadi::Server;

ItemMoveHandler::ItemMoveHandler(AkonadiServer &akonadi)
    : Handler(akonadi)
{
}

bool ItemMoveHandler::moveItems(const QList<qint64> &ids, const Collection &expectedSource)
{
    DataStore *store = connection()->storageBackend();
    Transaction transaction(store, QStringLiteral("MOVE"));

    SelectQueryBuilder<PimItem> qb;
    qb.setForUpdate();
    ItemQueryHelper::itemSetToQuery(ids, qb, expectedSource);
    if (!expectedSource.isValid()) {
        qb.addValueCondition(PimItem::collectionIdFullColumnName(), Query::NotEquals, mDestination.id());
    }

    if (!qb.exec()) {
        return failureResponse("Unable to execute query");
    }

    const QList<PimItem> items = qb.result();
    // SQL IN returns each item once even if the request repeats an ID.
    if (expectedSource.isValid() && items.size() != ids.size() && items.size() != QSet<qint64>(ids.cbegin(), ids.cend()).size()) {
        return failureResponse("Not all items are in the source collection");
    }
    if (items.isEmpty() || expectedSource.id() == mDestination.id()) {
        return true;
    }

    const QDateTime mtime = QDateTime::currentDateTimeUtc();
    // Split the list by source collection
    QMultiMap<Entity::Id /* collection */, PimItem> toMove;
    QMap<Entity::Id /* collection */, Collection> sources;
    QList<PimItem::Id> toMoveIds;
    toMoveIds.reserve(items.size());
    for (PimItem item : items) {
        if (!item.isValid()) {
            return failureResponse("Invalid item in result set!?");
        }

        const Collection source = item.collection();
        if (!source.isValid()) {
            return failureResponse("Item without collection found!?");
        }
        if (!sources.contains(source.id())) {
            sources.insert(source.id(), source);
        }

        Q_ASSERT(item.collectionId() != mDestination.id());

        item.setCollectionId(mDestination.id());
        item.setAtime(mtime);
        item.setDatetime(mtime);
        // if the resource moved itself, we assume it did so because the change happened in the backend
        if (connection()->context().resource().id() != mDestination.resourceId()) {
            item.setDirty(true);
        }

        if (!item.update()) {
            return failureResponse("Unable to update item");
        }

        toMove.insert(source.id(), item);
        toMoveIds.push_back(item.id());
    }

    if (!transaction.commit()) {
        return failureResponse("Unable to commit transaction.");
    }

    // Emit notification for each source collection separately
    Collection source;
    PimItem::List itemsToMove;
    for (auto it = toMove.cbegin(), end = toMove.cend(); it != end; ++it) {
        if (source.id() != it.key()) {
            if (!itemsToMove.isEmpty()) {
                store->notificationCollector()->itemsMoved(itemsToMove, source, mDestination);
            }
            source = sources.value(it.key());
            itemsToMove.clear();
        }

        itemsToMove.push_back(*it);
    }

    if (!itemsToMove.isEmpty()) {
        store->notificationCollector()->itemsMoved(itemsToMove, source, mDestination);
    }

    // Batch-reset RID
    // The item should have an empty RID in the destination collection to avoid
    // RID conflicts with existing items (see T3904 in Phab).
    // We do it after emitting notification so that the FetchHelper can still
    // retrieve the RID
    QueryBuilder qb2(PimItem::tableName(), QueryBuilder::Update);
    qb2.setColumnValue(PimItem::remoteIdColumn(), QString());
    ItemQueryHelper::itemSetToQuery(toMoveIds, connection()->context(), qb2);
    if (!qb2.exec()) {
        return failureResponse("Unable to update RID");
    }
    return true;
}

bool ItemMoveHandler::parseStream()
{
    const auto &cmd = Protocol::cmdCast<Protocol::MoveItemsCommand>(m_command);

    mDestination = HandlerHelper::collectionFromScope(cmd.destination(), connection()->context());
    if (mDestination.isVirtual()) {
        return failureResponse("Moving items into virtual collection is not allowed");
    }
    if (!mDestination.isValid()) {
        return failureResponse("Invalid destination collection");
    }

    CommandContext context = connection()->context();
    if (!context.setScopeContext(cmd.itemsContext())) {
        return failureResponse("Invalid source collection");
    }

    // ItemRetriever excludes the requesting resource to avoid fetching from itself.
    // Moving within that resource needs no payload transfer.
    const auto source = context.collection();
    const auto resource = context.resource();
    const bool scopedIds = cmd.items().scope() == Scope::Uid && cmd.itemsContext().hasContextId(Protocol::ScopeContext::Collection) && !context.tagId();
    if (scopedIds && resource.isValid() && resource.id() == mDestination.resourceId() && connection()->sessionId() == resource.name().toUtf8()) {
        if (!source.isValid() || cmd.items().isEmpty()) {
            return failureResponse("Invalid source for resource move");
        }
        if (source.resourceId() == resource.id() && !source.isVirtual() && !resource.isVirtual()) {
            return moveItems(cmd.items().uidSet(), source) && successResponse<Protocol::MoveItemsResponse>();
        }
    }

    if (cmd.items().scope() == Scope::Rid) {
        if (!context.collection().isValid()) {
            return failureResponse("RID move requires valid source collection");
        }
    }

    CacheCleanerInhibitor inhibitor(akonadi());

    // make sure all the items we want to move are in the cache
    ItemRetriever retriever(akonadi().itemRetrievalManager(), connection(), context);
    retriever.setScope(cmd.items());
    retriever.setRetrieveFullPayload(true);
    bool success = true;
    QObject::connect(&retriever, &ItemRetriever::itemsRetrieved, &retriever, [this, &success](const QList<qint64> &ids) {
        if (success) {
            success = moveItems(ids);
        }
    });
    if (!retriever.exec()) {
        return failureResponse(retriever.lastError());
    }

    return success && successResponse<Protocol::MoveItemsResponse>();
}
