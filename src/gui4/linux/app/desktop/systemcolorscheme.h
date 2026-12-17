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

#include <QDBusVariant>
#include <QObject>
#include <QString>
#include <QtQmlIntegration/qqmlintegration.h>

#include <cstdint>
#include <optional>

namespace KDC {

/** `color-scheme` value of the `org.freedesktop.appearance` portal namespace. */
enum class PortalColorScheme : uint8_t {
    NoPreference,
    PreferDark,
    PreferLight,
};

/**
 * Desktop color scheme, read from the `org.freedesktop.appearance` `color-scheme` setting of the desktop portal.
 *
 * Qt cannot be relied on here: it maps the portal "no preference" value, which GNOME sends for its light mode, to an
 * unknown scheme, then guesses it from the GTK theme name. That name changes after the color scheme, so the app stays
 * dark once the desktop has been dark. "No preference" therefore means light on GNOME only: other desktops, such as
 * Cinnamon with individually chosen themes, also send it with a dark theme, so the Qt color scheme is followed there.
 * Until the portal answers, and on desktops without it, the Qt color scheme is followed too.
 */
class SystemColorScheme final : public QObject {
        Q_OBJECT
        QML_ELEMENT
        QML_SINGLETON
        QML_UNCREATABLE("SystemColorScheme is owned by AppClientLinux and provided as an external singleton.")
        Q_PROPERTY(bool dark READ isDark NOTIFY colorSchemeChanged FINAL)

    public:
        explicit SystemColorScheme(QObject *parent = nullptr);

        /** `Qt::ColorScheme::Unknown` only while the scheme comes from Qt and Qt does not know it. */
        [[nodiscard]] Qt::ColorScheme colorScheme() const { return _colorScheme; }
        [[nodiscard]] bool isDark() const { return _colorScheme == Qt::ColorScheme::Dark; }

        /** The raw portal preference, empty until the portal answers or when it has no color scheme setting. */
        [[nodiscard]] std::optional<PortalColorScheme> portalColorScheme() const { return _portalColorScheme; }

    signals:
        void colorSchemeChanged();
        void portalColorSchemeChanged();

    private slots:
        // D-Bus signal `SettingChanged(s namespace, s key, v value)` of `org.freedesktop.portal.Settings`.
        void handlePortalSettingChanged(const QString &settingNamespace, const QString &key, const QDBusVariant &value);

    private:
        void readPortalColorScheme();
        void setPortalPreference(uint32_t preference);
        [[nodiscard]] std::optional<Qt::ColorScheme> portalDerivedColorScheme() const;
        void updateColorScheme();

        std::optional<PortalColorScheme> _portalColorScheme;
        Qt::ColorScheme _colorScheme{Qt::ColorScheme::Unknown};
};

} // namespace KDC
