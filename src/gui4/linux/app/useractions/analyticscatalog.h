/*
 * Infomaniak kDrive - Desktop
 * Copyright (C) 2023-2026 Infomaniak Network SA
 *
 * This program is free software: you can redistribute it and/or modify
 * it under the terms of the GNU General Public License as published by
 * the Free Software Foundation, either version 3 of the License, or
 * (at your option) any later version.
 *
 * This program is distributed in the hope that it will be useful,
 * but WITHOUT ANY WARRANTY; without even the implied warranty of
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

#include <QList>
#include <QVariant>

#include <utility>

#include <optional>

/**
 * Matomo taxonomy of the user action log ids.
 *
 * Categories and event names are the ones of the kDrive v4 desktop application (`homePage`, `openSettings`, ...), so
 * a Matomo report groups them across platforms; Linux-only surfaces get their own categories. Every logged id has an
 * entry: an id absent from the catalog is logged with a warning and sends nothing.
 */
namespace KDC::AnalyticsCatalog {

struct Event {
        QString category;
        QString name;
        // Detail whose boolean (1 or 0) or number becomes the event value; empty when the event has no value.
        QString valueDetail;
};

using ActionDetails = QList<std::pair<QString, QVariant>>;

[[nodiscard]] std::optional<Event> eventForAction(const QString &actionId, const ActionDetails &details = {});
/** Page view category of a screen or dialog id. */
[[nodiscard]] std::optional<QString> pageViewForScreen(const QString &screenId);

} // namespace KDC::AnalyticsCatalog
