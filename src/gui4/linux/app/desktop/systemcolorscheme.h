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

#include <QColor>
#include <QDBusVariant>
#include <QObject>
#include <QString>
#include <QtQmlIntegration/qqmlintegration.h>

#include <cstdint>
#include <optional>

namespace KDC {

/**
 * Desktop color scheme, read from the `org.freedesktop.appearance` `color-scheme` setting of the desktop portal.
 *
 * Qt cannot be relied on here: it maps the portal "no preference" value, which GNOME sends for its light mode, to an
 * unknown scheme, then guesses it from the GTK theme name. That name changes after the color scheme, so the app stays
 * dark once the desktop has been dark. The portal value is therefore mapped directly: dark when the desktop prefers
 * dark, light otherwise. Until the portal answers, and on desktops without it, the Qt color scheme is followed.
 *
 * The accent color comes from the `accent-color` setting of the same namespace. Desktops without it (GNOME before 47,
 * for example) leave `accentColor` invalid, and the brand colors apply.
 */
class SystemColorScheme final : public QObject {
        Q_OBJECT
        QML_ELEMENT
        QML_SINGLETON
        QML_UNCREATABLE("SystemColorScheme is owned by AppClientLinux and provided as an external singleton.")
        Q_PROPERTY(bool dark READ isDark NOTIFY colorSchemeChanged FINAL)
        Q_PROPERTY(QColor accentColor READ accentColor NOTIFY accentColorChanged FINAL)

    public:
        explicit SystemColorScheme(QObject *parent = nullptr);

        /** `Qt::ColorScheme::Unknown` only while the scheme comes from Qt and Qt does not know it. */
        [[nodiscard]] Qt::ColorScheme colorScheme() const { return _colorScheme; }
        [[nodiscard]] bool isDark() const { return _colorScheme == Qt::ColorScheme::Dark; }

        /** Invalid when the desktop has no accent color. */
        [[nodiscard]] QColor accentColor() const { return _accentColor; }

        /**
         * Tone of the brand palette for `accent`, as `AccentPalette::deriveTone` computes it. QML passes `accentColor`
         * itself, so that its bindings are reevaluated when the accent changes.
         */
        Q_INVOKABLE [[nodiscard]] QColor accentTone(const QColor &accent, const QColor &brandAccent, const QColor &brandTone,
                                                    const QColor &contrastReference) const;

    signals:
        void colorSchemeChanged();
        void accentColorChanged();

    private slots:
        // D-Bus signal `SettingChanged(s namespace, s key, v value)` of `org.freedesktop.portal.Settings`.
        void handlePortalSettingChanged(const QString &settingNamespace, const QString &key, const QDBusVariant &value);

    private:
        void readPortalColorScheme();
        void setPortalPreference(uint32_t preference);
        void updateColorScheme();
        void setPortalAccentColor(const QVariant &value);

        std::optional<Qt::ColorScheme> _portalColorScheme;
        Qt::ColorScheme _colorScheme{Qt::ColorScheme::Unknown};
        bool _accentColorReceived{false};
        QColor _accentColor;
};

} // namespace KDC
