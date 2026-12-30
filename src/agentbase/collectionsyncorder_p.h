/*
    SPDX-FileCopyrightText: 2006 Till Adam <adam@kde.org>
    SPDX-FileCopyrightText: 2007 Volker Krause <vkrause@kde.org>

    SPDX-License-Identifier: LGPL-2.0-or-later
*/

#pragma once

#include "collection.h"
#include "favoritecollectionattribute.h"
#include "specialcollectionattribute.h"

#include <QByteArray>
#include <QLatin1StringView>
#include <QStringView>

namespace Akonadi
{
/*!
 * \internal
 * Order in which a resource synchronizes its collections: inbox first, then favorites, trash last, then by id.
 * Used as the comparator of std::sort() in ResourceBase.
 */
inline bool sortCollectionsForSync(const Collection &l, const Collection &r)
{
    const auto lType = l.hasAttribute<SpecialCollectionAttribute>() ? l.attribute<SpecialCollectionAttribute>()->collectionType() : QByteArray();
    const bool lInbox = (lType == "inbox") || (QStringView(l.remoteId()).mid(1).compare(QLatin1StringView("inbox"), Qt::CaseInsensitive) == 0);
    const bool lFav = l.hasAttribute<FavoriteCollectionAttribute>();

    const auto rType = r.hasAttribute<SpecialCollectionAttribute>() ? r.attribute<SpecialCollectionAttribute>()->collectionType() : QByteArray();
    const bool rInbox = (rType == "inbox") || (QStringView(r.remoteId()).mid(1).compare(QLatin1StringView("inbox"), Qt::CaseInsensitive) == 0);
    const bool rFav = r.hasAttribute<FavoriteCollectionAttribute>();

    // inbox is always first
    if (lInbox != rInbox) {
        return lInbox;
    }

    // favorites right after inbox
    if (lFav != rFav) {
        return lFav;
    }

    // trash is always last (unless it's favorite)
    const bool lTrash = (lType == "trash");
    const bool rTrash = (rType == "trash");
    if (lTrash != rTrash) {
        return rTrash;
    }

    // Fallback to sorting by id
    return l.id() < r.id();
}

} // namespace Akonadi
