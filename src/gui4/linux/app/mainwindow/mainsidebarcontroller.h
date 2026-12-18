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
 * MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE. See the
 * GNU General Public License for more details.
 *
 * You should have received a copy of the GNU General Public License
 * along with this program. If not, see <http://www.gnu.org/licenses/>.
 */

#pragma once

#include "app/mainwindow/syncselectormodel.h"

#include <QColor>
#include <QLoggingCategory>
#include <QObject>
#include <QString>

Q_DECLARE_LOGGING_CATEGORY(lcMainSidebarController)

namespace KDC {

/**
 * QML-facing controller for main-sidebar interactions.
 *
 * It exposes the synchronization selector model, delegates selection ownership to MainSelectionStore, and owns the
 * local desktop actions for opening the selected synchronization folder and the shop page of its drive.
 */
class MainSidebarController final : public QObject {
        Q_OBJECT
        Q_PROPERTY(QAbstractItemModel *selectorModel READ selectorModel CONSTANT)
        Q_PROPERTY(qint32 entryCount READ entryCount NOTIFY entryCountChanged)
        Q_PROPERTY(qint32 selectedRow READ selectedRow NOTIFY selectedRowChanged)
        Q_PROPERTY(SyncSelectorModel::EntryType currentEntryType READ currentEntryType NOTIFY currentContextChanged)
        Q_PROPERTY(QString currentTitle READ currentTitle NOTIFY currentContextChanged)
        Q_PROPERTY(QString currentSubtitle READ currentSubtitle NOTIFY currentContextChanged)
        Q_PROPERTY(QColor currentDriveColor READ currentDriveColor NOTIFY currentContextChanged)
        Q_PROPERTY(bool currentHasWarning READ currentHasWarning NOTIFY currentContextChanged)
        Q_PROPERTY(bool hasCurrentSyncRoot READ hasCurrentSyncRoot NOTIFY currentContextChanged)
        Q_PROPERTY(bool canOpenCurrentSyncFolder READ canOpenCurrentSyncFolder NOTIFY currentContextChanged)
        Q_PROPERTY(qint32 currentErrorCount READ currentErrorCount NOTIFY currentContextChanged)
        Q_PROPERTY(qint32 unselectedErrorCount READ unselectedErrorCount NOTIFY unselectedErrorCountChanged)
        Q_PROPERTY(UpsellOffer upsellOffer READ upsellOffer NOTIFY upsellOfferChanged)
        Q_PROPERTY(bool upsellForMember READ upsellForMember NOTIFY upsellOfferChanged)

    public:
        /** Subscription offered by the sidebar upsell card for the selected synchronization's drive. */
        enum class UpsellOffer : uint8_t {
            None,
            MyKSuitePlus,
            KSuitePro
        };
        Q_ENUM(UpsellOffer)

        explicit MainSidebarController(const AppCache &cache, MainSelectionStore &selectionStore, QObject *parent = nullptr);

        [[nodiscard]] QAbstractItemModel *selectorModel() { return &_syncSelectorModel; }
        [[nodiscard]] qint32 entryCount() const;
        [[nodiscard]] qint32 selectedRow() const;
        [[nodiscard]] SyncSelectorModel::EntryType currentEntryType() const;
        [[nodiscard]] QString currentTitle() const;
        [[nodiscard]] QString currentSubtitle() const;
        [[nodiscard]] QColor currentDriveColor() const;
        [[nodiscard]] bool currentHasWarning() const;
        [[nodiscard]] bool hasCurrentSyncRoot() const;
        [[nodiscard]] bool canOpenCurrentSyncFolder() const;
        [[nodiscard]] qint32 currentErrorCount() const;
        [[nodiscard]] qint32 unselectedErrorCount() const;
        [[nodiscard]] UpsellOffer upsellOffer() const { return _upsellOffer; }
        /** True when the offer is shown to a non-administrator, who can only open its sales page. */
        [[nodiscard]] bool upsellForMember() const { return _upsellForMember; }

        Q_INVOKABLE void selectSync(qint64 syncDbId);
        Q_INVOKABLE bool openCurrentSyncFolder() const;
        /** Opens the page of the upgrade offer: the drive's shop order for an administrator, the sales page otherwise. */
        Q_INVOKABLE void openUpsellPage() const;

    signals:
        void selectedRowChanged();
        void currentContextChanged();
        void entryCountChanged();
        void unselectedErrorCountChanged();
        void upsellOfferChanged();

    private:
        [[nodiscard]] QVariant selectedData(SyncSelectorModel::Role role) const;
        void refreshUpsellOffer();

        MainSelectionStore &_selectionStore;
        SyncSelectorModel _syncSelectorModel;
        UpsellOffer _upsellOffer{UpsellOffer::None};
        bool _upsellForMember{false};
};

} // namespace KDC
