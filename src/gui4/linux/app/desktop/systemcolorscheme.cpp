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

#include "app/desktop/desktopenvironment.h"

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

// `color-scheme` values of the portal: 0 no preference, 1 prefer dark, 2 prefer light.
// https://flatpak.github.io/xdg-desktop-portal/docs/doc-org.freedesktop.portal.Settings.html
constexpr uint32_t preferDark = 1;
constexpr uint32_t preferLight = 2;

// Unknown values count as no preference, as the portal specification requires.
PortalColorScheme toPortalColorScheme(const uint32_t preference) {
    switch (preference) {
        case preferDark:
            return PortalColorScheme::PreferDark;
        case preferLight:
            return PortalColorScheme::PreferLight;
        default:
            return PortalColorScheme::NoPreference;
    }
}

const char *toString(const PortalColorScheme portalColorScheme) {
    switch (portalColorScheme) {
        case PortalColorScheme::PreferDark:
            return "prefer dark";
        case PortalColorScheme::PreferLight:
            return "prefer light";
        case PortalColorScheme::NoPreference:
            break;
    }

    return "no preference";
}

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

        // A change signal received meanwhile is newer than this reply.
        if (_portalColorScheme.has_value()) {
            return;
        }

        const auto settings = qdbus_cast<QMap<QString, QVariantMap>>(reply.arguments().value(0));
        const QVariant value = settings.value(appearanceNamespace).value(colorSchemeKey);
        if (!value.isValid()) {
            qCWarning(lcSystemColorScheme) << "The desktop portal has no color scheme setting, following Qt";
            return;
        }

        setPortalPreference(value.toUInt());
    });
}

void SystemColorScheme::handlePortalSettingChanged(const QString &settingNamespace, const QString &key,
                                                   const QDBusVariant &value) {
    if (settingNamespace != appearanceNamespace || key != colorSchemeKey) {
        return;
    }

    setPortalPreference(value.variant().toUInt());
}

void SystemColorScheme::setPortalPreference(const uint32_t preference) {
    const PortalColorScheme portalColorScheme = toPortalColorScheme(preference);
    if (_portalColorScheme == portalColorScheme) {
        return;
    }

    _portalColorScheme = portalColorScheme;
    qCDebug(lcSystemColorScheme) << "Desktop portal color scheme changed | preference:" << toString(portalColorScheme);
    emit portalColorSchemeChanged();

    updateColorScheme();
}

/**
 * Maps "no preference" to light on GNOME only, which sends it for its light mode. Elsewhere it carries no information,
 * so Qt decides.
 */
std::optional<Qt::ColorScheme> SystemColorScheme::portalDerivedColorScheme() const {
    if (!_portalColorScheme.has_value()) {
        return std::nullopt;
    }

    switch (_portalColorScheme.value()) {
        case PortalColorScheme::PreferDark:
            return Qt::ColorScheme::Dark;
        case PortalColorScheme::PreferLight:
            return Qt::ColorScheme::Light;
        case PortalColorScheme::NoPreference:
            break;
    }

    switch (currentDesktopEnvironment()) {
        case DesktopEnvironment::GnomeClassic:
        case DesktopEnvironment::UbuntuGnome:
        case DesktopEnvironment::Gnome:
            return Qt::ColorScheme::Light;
        case DesktopEnvironment::Kde:
        case DesktopEnvironment::Other:
            break;
    }

    return std::nullopt;
}

void SystemColorScheme::updateColorScheme() {
    const std::optional<Qt::ColorScheme> portalColorScheme = portalDerivedColorScheme();
    const Qt::ColorScheme colorScheme = portalColorScheme.value_or(QGuiApplication::styleHints()->colorScheme());
    if (colorScheme == _colorScheme) {
        return;
    }

    _colorScheme = colorScheme;
    qCDebug(lcSystemColorScheme) << "System color scheme changed | scheme:" << toString(colorScheme)
                                 << "| source:" << (portalColorScheme.has_value() ? "desktop portal" : "Qt");
    emit colorSchemeChanged();
}

} // namespace KDC
