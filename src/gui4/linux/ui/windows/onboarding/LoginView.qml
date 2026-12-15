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

import QtQuick
import QtQuick.Controls
import kDrive.UI

Item {
    id: root

    // Prefix of the user action log ids of this file (see UserActionLog).
    readonly property string actionIdPrefix: "onboarding.login"

    // The step opens on its main action so keyboard users start somewhere instead of from nothing.
    Component.onCompleted: Qt.callLater(function() {
        loginButton.forceActiveFocus()
    })

    required property var onboardingFlowController
    // Geometry scale of the mockup: margins, widths and spacings follow it, text and buttons keep their size.
    required property real layoutScale

    readonly property bool compact: width < IKOnboarding.loginCompactBreakpointWidth
    readonly property bool loginFailed: root.onboardingFlowController.loginFailed
    readonly property bool loginInProgress: root.onboardingFlowController.loginInProgress
    readonly property bool waitingForWebAuthentication: root.onboardingFlowController.waitingForWebAuthentication

    function loginTitleText() {
        if (root.loginFailed) {
            return qsTrId("onboardingLoginErrorTitle")
        }
        return qsTrId("onboardingLoginTitle")
    }

    function loginDescriptionText() {
        if (root.loginFailed) {
            return qsTrId("onboardingLoginErrorDescription")
        }
        return qsTrId("onboardingLoginDescription")
    }

    Column {
        width: Math.min(IKOnboarding.loginContentMaxWidth * root.layoutScale, root.width - IKSpacing.s64)
        anchors.verticalCenter: parent.verticalCenter
        anchors.left: parent.left
        anchors.leftMargin: root.compact ? IKSpacing.s32 : IKOnboarding.loginContentExpandedLeftMargin * root.layoutScale
        spacing: (root.loginFailed ? IKSpacing.s32 : IKSpacing.s24) * root.layoutScale
        visible: !root.loginInProgress

        Column {
            width: parent.width
            spacing: IKSpacing.s8 * root.layoutScale

            Text {
                width: parent.width
                text: root.loginTitleText()
                color: IKColors.textPrimary
                font.pixelSize: IKFonts.largeTitleSize
                font.weight: Font.Bold
                lineHeightMode: Text.FixedHeight
                lineHeight: IKOnboarding.loginTitleLineHeight
                wrapMode: Text.WordWrap
            }

            Text {
                width: parent.width
                text: root.loginDescriptionText()
                color: IKColors.textSecondary
                font.pixelSize: IKFonts.bodySize
                lineHeightMode: Text.FixedHeight
                lineHeight: IKOnboarding.loginBodyLineHeight
                wrapMode: Text.WordWrap
            }
        }

        Row {
            spacing: IKOnboarding.loginButtonSpacing

            Button {
                id: createAccountButton

                enabled: !root.onboardingFlowController.loginInProgress
                height: IKOnboarding.loginButtonHeight
                text: qsTrId("buttonCreateAccount")
                onClicked: {
                    UserActionLog.action(root.actionIdPrefix + ".createAccount");
                    root.onboardingFlowController.requestAccountCreation();
                }

                contentItem: Text {
                    text: createAccountButton.text
                    color: createAccountButton.enabled ? IKColors.actionPrimary : IKColors.actionDisabled
                    font.pixelSize: IKFonts.bodySize
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }

                background: Rectangle {
                    implicitWidth: IKOnboarding.loginCreateAccountButtonMinWidth
                    implicitHeight: IKOnboarding.loginButtonHeight
                    radius: IKOnboarding.loginButtonCornerRadius
                    color: "transparent"
                    border.width: createAccountButton.visualFocus ? IKOnboarding.buttonFocusBorderWidth : 0
                    border.color: IKColors.accentPrimary
                }

                padding: 0
                leftPadding: IKSpacing.s16
                rightPadding: IKSpacing.s16
                topPadding: 0
                bottomPadding: 0
            }

            Button {
                id: loginButton

                enabled: !root.onboardingFlowController.loginInProgress
                height: IKOnboarding.loginButtonHeight
                text: qsTrId("buttonLogin")
                onClicked: {
                    UserActionLog.action(root.actionIdPrefix + (root.loginFailed ? ".retrySignIn" : ".signIn"));
                    root.onboardingFlowController.requestLogin();
                }

                contentItem: Text {
                    text: loginButton.text
                    color: IKColors.actionOnPrimary
                    font.pixelSize: IKFonts.bodySize
                    horizontalAlignment: Text.AlignHCenter
                    verticalAlignment: Text.AlignVCenter
                    elide: Text.ElideRight
                }

                background: Rectangle {
                    implicitWidth: IKOnboarding.loginButtonMinWidth
                    implicitHeight: IKOnboarding.loginButtonHeight
                    radius: IKOnboarding.loginButtonCornerRadius
                    color: loginButton.enabled ? IKColors.actionPrimary : IKColors.actionDisabled
                    border.width: loginButton.visualFocus ? IKOnboarding.buttonFocusBorderWidth : 0
                    border.color: IKColors.actionOnPrimary
                }

                padding: 0
                leftPadding: IKSpacing.s16
                rightPadding: IKSpacing.s16
                topPadding: 0
                bottomPadding: 0
            }
        }

    }

    Column {
        width: Math.min(IKOnboarding.loginContentMaxWidth * root.layoutScale, root.width - IKSpacing.s64)
        anchors.verticalCenter: parent.verticalCenter
        anchors.left: parent.left
        anchors.leftMargin: root.compact ? IKSpacing.s32 : IKOnboarding.loginContentExpandedLeftMargin * root.layoutScale
        spacing: IKOnboarding.loginBrowserContentSpacing * root.layoutScale
        visible: root.loginInProgress

        Text {
            width: parent.width
            text: root.waitingForWebAuthentication
                  ? qsTrId("onboardingLoginHintWebAuth")
                  : qsTrId("onboardingLoginHintLoading")
            color: IKColors.textPrimary
            font.pixelSize: IKOnboarding.loginBrowserTitleSize
            font.weight: IKFonts.emphasized
            lineHeightMode: Text.FixedHeight
            lineHeight: IKOnboarding.loginBrowserTitleLineHeight
            wrapMode: Text.WordWrap
        }
    }
}
