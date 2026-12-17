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

pragma Singleton
import QtQuick

QtObject {

    readonly property bool darkMode: ThemeMode.isDark

    // -------------------------------------------------------------------------
    // T1 — Primitives
    // -------------------------------------------------------------------------

    component Primitives: QtObject {
        readonly property color white: "#FFFFFF"
        readonly property color white20: Qt.rgba(1, 1, 1, 0.20)
        readonly property color white25: Qt.rgba(1, 1, 1, 0.25)
        readonly property color transparent: Qt.rgba(1, 1, 1, 0)
        readonly property color neutralBlack05: Qt.rgba(0.10, 0.10, 0.10, 0.05)
        readonly property color neutralBlack35: Qt.rgba(0.10, 0.10, 0.10, 0.35)

        // Blue
        readonly property color blue100: "#E2EDFD"
        readonly property color blue400: "#8AA7EF"
        readonly property color blue500: "#6E88E6"
        readonly property color blue600: "#446FDD"
        readonly property color blue950: "#1F2547"
        readonly property color bluePale: "#DEE7FD"

        // NeutralBlue
        readonly property color neutralBlue50: "#F6F8FC"
        readonly property color neutralBlue100: "#EDF1F8"
        readonly property color neutralBlue200: "#DCE3F0"
        readonly property color neutralBlue300: "#C5CDDB"
        readonly property color neutralBlue500: "#424752"
        readonly property color neutralBlue550: "#363C49"
        readonly property color neutralBlue575: "#2A303C"
        readonly property color neutralBlue600: "#1F242E"
        readonly property color neutralBlue700: "#191D24"
        readonly property color neutralBlue800: "#101419"
        readonly property color neutralBlue900: "#0C0F13"

        // Gray
        readonly property color gray50: "#F7F7F7"
        readonly property color gray100: "#F5F5F5"
        readonly property color gray200: "#E0E0E0"
        readonly property color gray400: "#6A768B"
        readonly property color gray500: "#484E5B"
        readonly property color gray600: "#9F9F9F"
        readonly property color grayNavigation: "#7C7C7C"
        readonly property color gray950: "#0A0C0F"

        // Purple
        readonly property color violet500: "#9C26B0"
        readonly property color violetLight: "#F19DFF"

        // Product surfaces
        readonly property color cloud500: "#BA68C8"

        // Red
        readonly property color red500: "#E33D4E"
        readonly property color red600: "#C92F40"

        // Green
        readonly property color green100: "#E0F8E2"
        readonly property color green400: "#5FC96B"
        readonly property color green500: "#3EBF4D"
        readonly property color green600: "#2A8F36"
        readonly property color green800: "#1D4A24"
        readonly property color green950: "#0B2810"

        // Orange
        readonly property color orange100: "#FFF5D3"
        readonly property color orange300: "#FFD46D"
        readonly property color orange400: "#FFB632"
        readonly property color orange500: "#FF9D0A"
        readonly property color orange800: "#A14B0B"
        readonly property color orangeDeep: "#FF8500"
        readonly property color orangePale: "#FFE8D8"
        readonly property color mango: "#FF9802"

        // Brown
        readonly property color brown950: "#461E04"

        // Brand
        readonly property color infomaniak: "#0098FF"
        readonly property color kDrive500: "#5C89F7"
        readonly property color kDrive600: "#446FDD"
        readonly property color kDriveDark: "#0E3A5D"
        readonly property color kDriveLight: "#84A9F9"

        // kSuite
        readonly property color kSuiteLightBlue: "#1DDDFD"
        readonly property color kSuiteDarkBlue: "#337CFF"
        readonly property color kSuitePurple: "#A055FC"
        readonly property color kSuitePink: "#F34BBB"
        readonly property color kSuiteOrange: "#FD8C3D"
        readonly property color kSuiteProSurface: "#222633"
        readonly property color kSuiteProAction: "#1384FF"

        // Accent: each kDrive blue moved to the desktop accent color, the brand blues when the desktop has none. The tone
        // keeps at least the contrast its brand blue has with the color drawn on or under it (second argument).
        function accentTone(brandTone: color, contrastReference: color): color {
            return SystemColorScheme.accentTone(SystemColorScheme.accentColor, blue600, brandTone, contrastReference);
        }

        readonly property color accentBlue100: accentTone(blue100, neutralBlue800)
        readonly property color accentBlue400: accentTone(blue400, neutralBlue800)
        readonly property color accentBlue500: accentTone(blue500, neutralBlue50)
        readonly property color accentBlue600: accentTone(blue600, neutralBlue100)
        readonly property color accentBlue950: accentTone(blue950, neutralBlue50)
        readonly property color accentBluePale: accentTone(bluePale, neutralBlue800)
        readonly property color accentKDrive500: accentTone(kDrive500, neutralBlue50)
        readonly property color accentKDrive600: accentTone(kDrive600, neutralBlue800)
        readonly property color accentKDriveLight: accentTone(kDriveLight, neutralBlue800)
        readonly property color accentKDriveDark: accentTone(kDriveDark, neutralBlue50)
    }

    readonly property Primitives _p: Primitives {}

    // -------------------------------------------------------------------------
    // T2 — Semantic tokens
    // -------------------------------------------------------------------------

    // Accent
    readonly property color accentPrimary: darkMode ? _p.accentBlue400 : _p.accentBlue600
    readonly property color accentSecondary: darkMode ? _p.accentKDrive600 : _p.accentKDrive500

    // Action
    readonly property color actionPrimary: accentPrimary
    readonly property color actionOnPrimary: darkMode ? _p.neutralBlue800 : _p.neutralBlue100
    readonly property color actionDisabled: _p.gray400
    readonly property color actionDestructive: _p.red500
    readonly property color actionDestructivePressed: _p.red600
    readonly property color actionOnDestructive: _p.white

    // Text
    readonly property color textPrimary: darkMode ? _p.neutralBlue50 : _p.neutralBlue800
    readonly property color textSecondary: darkMode ? _p.neutralBlue200 : _p.neutralBlue600
    readonly property color textTertiary: darkMode ? _p.neutralBlue300 : _p.neutralBlue500

    // Surface
    readonly property color surfacePrimary: darkMode ? _p.neutralBlue800 : _p.neutralBlue50
    readonly property color surfaceSecondary: darkMode ? _p.neutralBlue700 : _p.neutralBlue100
    readonly property color surfaceTertiary: darkMode ? _p.neutralBlue600 : _p.neutralBlue200
    readonly property color onboardingSurfacePrimary: darkMode ? _p.neutralBlue900 : _p.white
    readonly property color onboardingSurfaceSecondary: darkMode ? _p.neutralBlue700 : _p.gray50
    readonly property color onboardingUserBadgeSurface: darkMode ? _p.neutralBlue700 : _p.gray100
    readonly property color onboardingDriveCellSurface: darkMode ? _p.neutralBlue700 : _p.neutralBlue50
    readonly property color onboardingDriveDisabledText: _p.gray600
    readonly property color tooltipSurface: darkMode ? _p.neutralBlue50 : _p.neutralBlue800
    readonly property color tooltipText: darkMode ? _p.neutralBlue800 : _p.white
    readonly property color onboardingTooltipSurface: tooltipSurface
    readonly property color onboardingTooltipText: tooltipText
    readonly property color onboardingDriveIconBorder: _p.neutralBlack35
    readonly property color onboardingDriveIconHighlightStart: _p.white20
    readonly property color onboardingDriveIconHighlightEnd: _p.transparent
    readonly property color onboardingDriveIconInnerBorder: _p.white25

    // Window chrome
    readonly property color windowControlHover: surfaceSecondary
    readonly property color windowControlPressed: surfaceTertiary
    readonly property color windowControlCloseHover: _p.red500
    readonly property color windowControlClosePressed: _p.red600
    readonly property color windowControlIcon: textPrimary
    readonly property color windowControlIconOnClose: _p.white
    readonly property color toolbarControlSurface: darkMode ? _p.neutralBlue700 : _p.gray50
    readonly property color toolbarControlHover: surfaceSecondary
    readonly property color toolbarActionGroupSeparator: surfaceTertiary
    readonly property color toolbarMenuSurface: surfaceSecondary
    readonly property color toolbarMenuHover: surfaceTertiary
    readonly property color toolbarMenuDivider: surfaceTertiary

    // Status — Strong
    readonly property color statusStrongWarning: darkMode ? _p.orange300 : _p.orange800

    // Status — Medium
    readonly property color statusMediumSuccess: darkMode ? _p.green400 : _p.green500
    readonly property color statusMediumWarning: darkMode ? _p.orange400 : _p.orange500
    readonly property color statusMediumSecurity: darkMode ? _p.blue400 : _p.blue500
    readonly property color statusMediumNeutral: darkMode ? _p.gray400 : _p.gray500

    // Status — Light
    readonly property color statusLightWarning: darkMode ? _p.brown950 : _p.orange100
    readonly property color statusLightSecurity: darkMode ? _p.blue950 : _p.blue100
    readonly property color statusLightNeutral: darkMode ? _p.gray950 : _p.neutralBlue100

    // -------------------------------------------------------------------------
    // T3 — Contextual tokens
    // -------------------------------------------------------------------------

    readonly property color driveDefaultColor: _p.infomaniak
    readonly property color errorBannerSurface: darkMode ? _p.blue950 : _p.blue100
    readonly property color informationBlockDismissForeground: textTertiary
    readonly property color informationBlockDismissHover: surfaceTertiary
    readonly property color informationBlockIconTile: _p.kDrive500
    // Same surface as the other Home cards: the page background is surfacePrimary.
    readonly property color informationBlockSurface: surfaceSecondary
    readonly property color homeIdleBadgeForeground: darkMode ? _p.green400 : _p.green600
    readonly property color homeIdleBadgeSurface: darkMode ? _p.green950 : _p.green100
    readonly property color homeIdleIllustrationStroke: darkMode ? _p.accentKDriveLight : _p.accentBlue600
    readonly property color homeOfflineForeground: darkMode ? _p.accentKDriveLight : _p.accentBlue600
    readonly property color homeOfflineSurface: darkMode ? _p.accentKDriveDark : _p.accentBluePale
    readonly property color homePausedForeground: darkMode ? _p.orange400 : _p.orangeDeep
    readonly property color homePausedSurface: darkMode ? _p.brown950 : _p.orangePale
    readonly property color homeSyncingForeground: darkMode ? _p.accentKDriveLight : _p.accentBlue600
    readonly property color homeSyncingSurface: darkMode ? _p.accentKDriveDark : _p.accentBluePale
    readonly property color homeSettingsShortcutSurface: actionPrimary
    readonly property color homeSettingsShortcutGlyph: actionOnPrimary
    readonly property color homeSyncBadgeSurface: surfacePrimary
    readonly property color activitiesFilterSurface: surfaceSecondary
    // Outline illustrations of the empty, unavailable and setup states, drawn white and tinted (IKTintedIcon).
    readonly property color outlineIllustration: darkMode ? _p.accentKDriveLight : _p.accentBlue600
    readonly property color activitiesRowAlternateSurface: surfaceSecondary
    readonly property color activitiesRowCurrent: surfaceTertiary
    readonly property color activitiesDivider: surfaceTertiary
    readonly property color activitiesFileIcon: textTertiary
    readonly property color activitiesSourceIcon: textTertiary
    readonly property color activitiesStatusSynchronized: statusMediumSuccess
    readonly property color activitiesStatusSyncing: statusMediumSecurity
    readonly property color activitiesStatusError: statusMediumWarning
    readonly property color activitiesProgressTrack: surfaceTertiary
    readonly property color activitiesActionMenuSurface: surfaceSecondary
    readonly property color activitiesActionMenuHover: surfaceTertiary
    readonly property color errorsCardSurface: surfaceSecondary
    readonly property color errorsChipSurface: surfacePrimary
    readonly property color errorsCopyFieldSurface: surfacePrimary
    readonly property color errorsCopyFieldBorder: surfaceTertiary
    readonly property color errorsExplanationReasonSurface: surfaceSecondary
    readonly property color errorsExplanationArrow: textTertiary
    // Mockup labels are 50 % black; gray500 keeps a gap from the values and a 4.5:1 contrast on the card.
    readonly property color errorsDetailsLabel: darkMode ? _p.gray600 : _p.gray500
    readonly property color errorsDetailsHover: surfaceTertiary
    readonly property color errorsCopiedMark: statusMediumSuccess
    readonly property color errorsConflictCardSurface: surfaceSecondary
    readonly property color errorsConflictCardHoverBorder: textTertiary
    readonly property color errorsConflictCardSelectedBorder: accentPrimary
    readonly property color errorsConflictInfoSurface: surfacePrimary
    readonly property color errorsConflictInfoDivider: surfaceTertiary
    readonly property color errorsConflictInfoLabel: textSecondary
    readonly property color errorsConflictCardIcon: textSecondary
    readonly property color errorsConflictOpenIcon: accentPrimary
    readonly property color errorsConflictMostRecentSurface: darkMode ? _p.green950 : _p.green100
    readonly property color errorsConflictMostRecentText: darkMode ? _p.green400 : _p.green800
    readonly property color errorsConflictCounterSurface: surfaceSecondary
    readonly property color conflictsStrategySurface: surfaceSecondary
    readonly property color conflictsStrategyHoverBorder: textTertiary
    readonly property color conflictsStrategyIconSurface: accentPrimary
    readonly property color conflictsStrategyIcon: actionOnPrimary
    readonly property color conflictsRecommendedSurface: errorsConflictMostRecentSurface
    readonly property color conflictsRecommendedText: errorsConflictMostRecentText
    readonly property color conflictsRadioOff: surfaceTertiary
    readonly property color conflictsRadioOn: accentPrimary
    readonly property color conflictsRadioDot: actionOnPrimary
    readonly property color conflictsListSurface: surfaceSecondary
    readonly property color conflictsListDivider: surfaceTertiary
    readonly property color storageSurface: surfaceSecondary
    readonly property color storageDivider: darkMode ? _p.neutralBlue600 : _p.neutralBlack05
    readonly property color storageBarSync: darkMode ? _p.kDriveLight : _p.kDrive500
    readonly property color storageLegendSync: darkMode ? _p.kDriveLight : _p.infomaniak
    readonly property color storageBarOther: darkMode ? _p.violetLight : _p.violet500
    readonly property color storageLegendOther: darkMode ? _p.violetLight : _p.cloud500
    readonly property color storageBarOtherSyncs: darkMode ? _p.orange400 : _p.mango
    readonly property color storageLegendOtherSyncs: storageBarOtherSyncs
    readonly property color storageFree: darkMode ? _p.gray400 : _p.gray600
    readonly property color storageBarSeparator: darkMode ? _p.neutralBlue700 : _p.gray100
    readonly property color storageActionSurface: surfaceSecondary
    readonly property color storageChipSurface: darkMode ? _p.neutralBlue600 : _p.white
    readonly property color storageCartIcon: accentSecondary
    readonly property color blockingStateSurface: surfaceSecondary
    readonly property color blockingStateBorder: surfaceTertiary
    readonly property color blockingErrorDriveLabelSurface: darkMode ? _p.neutralBlue900 : _p.white
    readonly property color blockingErrorDriveLabelBorder: surfaceTertiary
    // Asleep and waking up drives: the security badge follows the accent color.
    readonly property color blockingErrorSecurityBadge: darkMode ? _p.accentBlue400 : _p.accentBlue500
    readonly property color blockingErrorSecurityBadgeSurface: darkMode ? _p.accentBlue950 : _p.accentBlue100
    // Generated onboarding animations: their kDrive blue follows the accent color, the kDrive logo stays in brand colors.
    readonly property color onboardingSyncFileAccent: darkMode ? _p.accentKDriveLight : _p.accentBlue600
    readonly property color onboardingLoaderStroke: darkMode ? _p.accentKDrive600 : _p.accentBlue600
    readonly property color sidebarNotificationSurface: surfacePrimary
    readonly property color sidebarNotificationBorder: surfaceTertiary
    // Sidebar upsell card: my kSuite+ follows the theme, kSuite Pro is always dark.
    readonly property color upsellGradientLightBlue: _p.kSuiteLightBlue
    readonly property color upsellGradientDarkBlue: _p.kSuiteDarkBlue
    readonly property color upsellGradientPurple: _p.kSuitePurple
    readonly property color upsellGradientPink: _p.kSuitePink
    readonly property color upsellGradientOrange: _p.kSuiteOrange
    readonly property color upsellMyKSuiteText: textPrimary
    readonly property color upsellMyKSuiteButtonSurface: darkMode ? surfaceTertiary : _p.white
    readonly property color upsellMyKSuiteButtonHover: darkMode ? _p.neutralBlue575 : surfaceTertiary
    readonly property color upsellMyKSuiteButtonPressed: darkMode ? _p.neutralBlue550 : _p.neutralBlue300
    readonly property color upsellMyKSuiteButtonBorder: darkMode ? surfaceTertiary : _p.gray200
    readonly property color upsellKSuiteProSurface: _p.kSuiteProSurface
    readonly property color upsellKSuiteProText: _p.white
    readonly property color upsellKSuiteProButtonSurface: _p.kSuiteProAction
    readonly property color modalSurface: onboardingSurfacePrimary
    readonly property color modalBorder: surfaceTertiary
    readonly property color modalScrim: _p.neutralBlack35
    readonly property color modalSecondaryActionHover: surfaceTertiary
    readonly property color modalHardWarningIcon: actionDestructive
    readonly property color modalListSurface: surfacePrimary
    readonly property color modalListBorder: surfaceTertiary
    readonly property color syncConfigurationCardSurface: surfaceSecondary
    readonly property color syncConfigurationFieldSurface: modalSurface
    readonly property color syncConfigurationFieldBorder: surfaceTertiary
    readonly property color syncConfigurationConfirmationIcon: statusMediumSuccess
    readonly property color syncConfigurationError: statusStrongWarning
    readonly property color checkboxSurface: "transparent"
    readonly property color checkboxSelectedSurface: actionPrimary
    readonly property color checkboxMark: actionOnPrimary
    readonly property color checkboxBorder: textTertiary
    readonly property color checkboxHoverBorder: textSecondary
    readonly property color checkboxDisabledSurface: surfaceSecondary
    readonly property color checkboxDisabledBorder: actionDisabled
    readonly property color syncConfigurationTreeSurface: modalSurface
    readonly property color syncConfigurationTreeHeaderSurface: surfaceSecondary
    readonly property color syncConfigurationRowCurrent: surfaceTertiary
    readonly property color syncConfigurationRowSelectedSurface: surfaceSecondary
    readonly property color syncConfigurationRowHover: surfaceTertiary
    readonly property color remoteFolderPickerRowSelected: darkMode ? _p.accentBlue950 : _p.accentBlue100
    readonly property color remoteFolderPickerCreateIcon: actionPrimary
    readonly property color syncConfigurationDivider: surfaceTertiary
    readonly property color syncConfigurationFolderIcon: textTertiary
    readonly property color syncConfigurationDisclosureIcon: textSecondary
    readonly property color settingsCardSurface: surfaceSecondary
    readonly property color settingsAlternateRowSurface: surfacePrimary
    readonly property color settingsDivider: surfaceTertiary
    readonly property color settingsDriveGlyph: _p.white
    readonly property color settingsEmptyUserAvatarSurface: darkMode ? _p.neutralBlue700 : _p.gray100
    readonly property color settingsEmptyUserAvatarBorder: darkMode ? _p.neutralBlue600 : _p.gray200
    readonly property color settingsNavigationIcon: _p.grayNavigation
    readonly property color settingsSupportIconSurface: _p.kDrive600
    readonly property color settingsSupportIconGlyph: _p.white
    readonly property color settingsSupportIconBorder: onboardingDriveIconBorder
    readonly property color settingsSupportIconHighlightStart: onboardingDriveIconHighlightStart
    readonly property color settingsSupportIconHighlightEnd: onboardingDriveIconHighlightEnd
    readonly property color settingsSupportIconInnerBorder: onboardingDriveIconInnerBorder
    readonly property color settingsSupportIconShadow: _p.neutralBlack35
}
