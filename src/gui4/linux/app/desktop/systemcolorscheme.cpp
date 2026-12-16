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

#include "systemcolorscheme.h"

#include "accentpalette.h"

#include <QDBusArgument>
#include <QDBusConnection>
#include <QDBusMessage>
#include <QDBusPendingCallWatcher>
#include <QGuiApplication>
#include <QLoggingCategory>
#include <QMap>
#include <QStyleHints>
#include <QVariantMap>

namespace KDC {

using namespace Qt::StringLiterals;

namespace {
Q_LOGGING_CATEGORY(lcSystemColorScheme, "gui.v4.colorscheme", QtInfoMsg)

constexpr auto portalService = "org.freedesktop.portal.Desktop"_L1;
constexpr auto portalPath = "/org/freedesktop/portal/desktop"_L1;
constexpr auto settingsInterface = "org.freedesktop.portal.Settings"_L1;
constexpr auto appearanceNamespace = "org.freedesktop.appearance"_L1;
constexpr auto colorSchemeKey = "color-scheme"_L1;
constexpr auto accentColorKey = "accent-color"_L1;

// `color-scheme` values of the portal: 0 no preference, 1 prefer dark, 2 prefer light.
constexpr uint32_t preferDark = 1;

const char *toString(const Qt::ColorScheme colorScheme) {
    switch (colorScheme) {
        case Qt::ColorScheme::Light:
            return "light";
        case Qt::ColorScheme::Dark:
            return "dark";
        case Qt::ColorScheme::Unknown:
            break;
    }

    return "unknown";
}

/**
 * Decodes the `(ddd)` sRGB tuple of the portal `accent-color` setting. A component outside [0, 1] means that the desktop
 * has no accent color: the result is then invalid, as for a missing or malformed value.
 */
QColor decodeAccentColor(const QVariant &value) {
    if (value.userType() != qMetaTypeId<QDBusArgument>()) {
        return {};
    }

    const auto argument = value.value<QDBusArgument>();
    if (argument.currentSignature() != "(ddd)"_L1) {
        return {};
    }

    double red = -1.0;
    double green = -1.0;
    double blue = -1.0;
    argument.beginStructure();
    argument >> red >> green >> blue;
    argument.endStructure();

    const auto isComponent = [](const double component) { return component >= 0.0 && component <= 1.0; };
    if (!isComponent(red) || !isComponent(green) || !isComponent(blue)) {
        return {};
    }

    return QColor::fromRgbF(static_cast<float>(red), static_cast<float>(green), static_cast<float>(blue));
}
} // namespace

SystemColorScheme::SystemColorScheme(QObject *const parent) :
    QObject(parent) {
    (void) connect(QGuiApplication::styleHints(), &QStyleHints::colorSchemeChanged, this, &SystemColorScheme::updateColorScheme);

    (void) QDBusConnection::sessionBus().connect(portalService, portalPath, settingsInterface, u"SettingChanged"_s, this,
                                                 SLOT(handlePortalSettingChanged(QString, QString, QDBusVariant)));

    updateColorScheme();
    readPortalColorScheme();
}

/**
 * Reads the setting with `ReadAll`, which every portal version provides, unlike `ReadOne`. A failure keeps the Qt color
 * scheme.
 */
void SystemColorScheme::readPortalColorScheme() {
    auto message = QDBusMessage::createMethodCall(portalService, portalPath, settingsInterface, u"ReadAll"_s);
    message << QStringList{appearanceNamespace};

    auto *const watcher = new QDBusPendingCallWatcher(QDBusConnection::sessionBus().asyncCall(message), this);
    (void) connect(watcher, &QDBusPendingCallWatcher::finished, this, [this](QDBusPendingCallWatcher *const finishedWatcher) {
        finishedWatcher->deleteLater();
        const QDBusMessage reply = finishedWatcher->reply();
        if (reply.type() == QDBusMessage::ErrorMessage) {
            qCWarning(lcSystemColorScheme) << "Cannot read the desktop portal color scheme, following Qt | error:"
                                           << reply.errorName() << reply.errorMessage();
            return;
        }

        const auto settings = qdbus_cast<QMap<QString, QVariantMap>>(reply.arguments().value(0));
        const QVariantMap appearanceSettings = settings.value(appearanceNamespace);

        // A change signal received meanwhile is newer than this reply.
        if (!_accentColorReceived) {
            setPortalAccentColor(appearanceSettings.value(accentColorKey));
        }

        if (_portalColorScheme.has_value()) {
            return;
        }

        const QVariant value = appearanceSettings.value(colorSchemeKey);
        if (!value.isValid()) {
            qCWarning(lcSystemColorScheme) << "The desktop portal has no color scheme setting, following Qt";
            return;
        }

        setPortalPreference(value.toUInt());
    });
}

void SystemColorScheme::handlePortalSettingChanged(const QString &settingNamespace, const QString &key,
                                                   const QDBusVariant &value) {
    if (settingNamespace != appearanceNamespace) {
        return;
    }

    if (key == colorSchemeKey) {
        setPortalPreference(value.variant().toUInt());
    } else if (key == accentColorKey) {
        setPortalAccentColor(value.variant());
    }
}

/** Maps "no preference" to light, as GNOME sends it for its light mode. */
void SystemColorScheme::setPortalPreference(const uint32_t preference) {
    _portalColorScheme = preference == preferDark ? Qt::ColorScheme::Dark : Qt::ColorScheme::Light;
    updateColorScheme();
}

void SystemColorScheme::updateColorScheme() {
    const Qt::ColorScheme colorScheme = _portalColorScheme.value_or(QGuiApplication::styleHints()->colorScheme());
    if (colorScheme == _colorScheme) {
        return;
    }

    _colorScheme = colorScheme;
    qCDebug(lcSystemColorScheme) << "System color scheme changed | scheme:" << toString(colorScheme)
                                 << "| source:" << (_portalColorScheme.has_value() ? "desktop portal" : "Qt");
    emit colorSchemeChanged();
}

QColor SystemColorScheme::accentTone(const QColor &accent, const QColor &brandAccent, const QColor &brandTone,
                                     const QColor &contrastReference) const {
    return AccentPalette::deriveTone(accent, brandAccent, brandTone, contrastReference);
}

void SystemColorScheme::setPortalAccentColor(const QVariant &value) {
    _accentColorReceived = true;

    const QColor decodedColor = decodeAccentColor(value);
    if (decodedColor == _accentColor) {
        return;
    }

    _accentColor = decodedColor;
    qCDebug(lcSystemColorScheme) << "System accent color changed | color:"
                                 << (decodedColor.isValid() ? decodedColor.name() : u"none, brand colors"_s);
    emit accentColorChanged();
}

} // namespace KDC
