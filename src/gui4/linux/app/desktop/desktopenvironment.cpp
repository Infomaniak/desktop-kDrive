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

#include "desktopenvironment.h"

#include <QString>
#include <QStringList>

using namespace Qt::StringLiterals;

namespace KDC {

DesktopEnvironment currentDesktopEnvironment() {
    const QStringList desktops = qEnvironmentVariable("XDG_CURRENT_DESKTOP").split(u':', Qt::SkipEmptyParts);

    // GNOME Classic also lists GNOME: check it first.
    if (desktops.contains(u"GNOME-Classic"_s, Qt::CaseInsensitive)) {
        return DesktopEnvironment::GnomeClassic;
    }

    if (desktops.contains(u"GNOME"_s, Qt::CaseInsensitive)) {
        return desktops.contains(u"ubuntu"_s, Qt::CaseInsensitive) ? DesktopEnvironment::UbuntuGnome : DesktopEnvironment::Gnome;
    }

    if (desktops.contains(u"KDE"_s, Qt::CaseInsensitive)) {
        return DesktopEnvironment::Kde;
    }

    return DesktopEnvironment::Other;
}

} // namespace KDC
