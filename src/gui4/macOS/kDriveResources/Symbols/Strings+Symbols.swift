// swiftlint:disable all
// Generated using SwiftGen — https://github.com/SwiftGen/SwiftGen

import Foundation

// swiftlint:disable superfluous_disable_command file_length implicit_return prefer_self_in_static_references

// MARK: - Strings

// swiftlint:disable explicit_type_interface function_parameter_count identifier_name line_length
// swiftlint:disable nesting type_body_length type_name vertical_whitespace_opening_braces
public enum KDriveLocalizable {
  /// loco:6a3b7a3cab4f843c0405ebd2
  public static func aboutAppVersionCopyrightMac(_ p1: Any, _ p2: Any, _ p3: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "aboutAppVersionCopyrightMac", String(describing: p1), String(describing: p2), String(describing: p3), fallback: "Version %@ (build %@)\n© 2019-%@ Infomaniak Network SA")
  }
  /// loco:69a57d074f11212a7007d403
  public static let aboutButton = KDriveLocalizable.tr("Localizable", "aboutButton", fallback: "About")
  /// loco:698b3c0d8004546e240eb2d2
  public static let aboutKDrive = KDriveLocalizable.tr("Localizable", "aboutKDrive", fallback: "About kDrive")
  /// loco:698b3cd1ffb6143bce07ad82
  public static let aboutKDriveDescription = KDriveLocalizable.tr("Localizable", "aboutKDriveDescription", fallback: "Developed and hosted exclusively in Switzerland, kDrive ensures total protection of your data, with no reselling or spying, in ISO-certified data centers, with encryption and backup on multiple media.")
  /// loco:6981b68c6d1056609e079525
  public static let accessibilityActivityTypePicker = KDriveLocalizable.tr("Localizable", "accessibilityActivityTypePicker", fallback: "Visible activities")
  /// loco:69a6d9dd08a75d40410b53f6
  public static let accessibilityBetaProgramPicker = KDriveLocalizable.tr("Localizable", "accessibilityBetaProgramPicker", fallback: "Choosing a distribution channel")
  /// loco:69e1dcc78d162264ae0f2f52
  public static let accessibilityMoreInformation = KDriveLocalizable.tr("Localizable", "accessibilityMoreInformation", fallback: "Show more information")
  /// loco:69fa0b22dbdab357240dcb12
  public static let accessibilitySearchClear = KDriveLocalizable.tr("Localizable", "accessibilitySearchClear", fallback: "Clear search")
  /// loco:69fa0b2455ed5e00570ecf12
  public static let accessibilitySearching = KDriveLocalizable.tr("Localizable", "accessibilitySearching", fallback: "Searching…")
  /// loco:69fa0b2668d2d58f030a2422
  public static let accessibilitySearchSheetLabel = KDriveLocalizable.tr("Localizable", "accessibilitySearchSheetLabel", fallback: "Search your files")
  /// loco:69b275fb3440db13f0011c03
  public static let accessibilitySelectSynchroMode = KDriveLocalizable.tr("Localizable", "accessibilitySelectSynchroMode", fallback: "Select a synchronization mode")
  /// loco:6981cb92c70239c9ed0d45a3
  public static let activitiesTitleIdle = KDriveLocalizable.tr("Localizable", "activitiesTitleIdle", fallback: "Synchronization complete")
  /// loco:6981b68b50a70d64050197e2
  public static let activitiesTitleInProgress = KDriveLocalizable.tr("Localizable", "activitiesTitleInProgress", fallback: "Synchronization in progress")
  /// loco:6981cb9319de989ec9033882
  public static let activitiesTitleNoActivity = KDriveLocalizable.tr("Localizable", "activitiesTitleNoActivity", fallback: "No recent activity")
  /// loco:698c2d6ab41c289de2072ab2
  public static let activitiesTitleOffline = KDriveLocalizable.tr("Localizable", "activitiesTitleOffline", fallback: "You are offline")
  /// loco:698c1fa979440e4f370444a2
  public static let activitiesTitlePause = KDriveLocalizable.tr("Localizable", "activitiesTitlePause", fallback: "Synchronization paused")
  /// loco:6981b68a251c4a36c1078274
  public static let activitiesTypeAllActivities = KDriveLocalizable.tr("Localizable", "activitiesTypeAllActivities", fallback: "All activities")
  /// loco:6981b68a1e51fbe933040213
  public static let activitiesTypeThisComputer = KDriveLocalizable.tr("Localizable", "activitiesTypeThisComputer", fallback: "Activities from this computer")
  /// loco:6a69c2a7fb376e733f092008
  public static let activityInstructionGetLabel = KDriveLocalizable.tr("Localizable", "activityInstructionGetLabel", fallback: "Imported")
  /// loco:6a69c75cb90e0a6f370caf93
  public static let activityInstructionIgnoreLabel = KDriveLocalizable.tr("Localizable", "activityInstructionIgnoreLabel", fallback: "Ignored")
  /// loco:6a69bde8354a61b304035517
  public static let activityInstructionMoveLabel = KDriveLocalizable.tr("Localizable", "activityInstructionMoveLabel", fallback: "Moved")
  /// loco:6a69c4521e1081fcf9041b02
  public static let activityInstructionPutLabel = KDriveLocalizable.tr("Localizable", "activityInstructionPutLabel", fallback: "Added")
  /// loco:6a69b981afdcf4fa19044503
  public static let activityInstructionRemoveLabel = KDriveLocalizable.tr("Localizable", "activityInstructionRemoveLabel", fallback: "Moved to trash")
  /// loco:6a69c6c526f8c2be820035a4
  public static let activityInstructionRenameLabel = KDriveLocalizable.tr("Localizable", "activityInstructionRenameLabel", fallback: "Renamed")
  /// loco:6a69c12889ab5f0cf60a7aa2
  public static let activityInstructionUpdateLabel = KDriveLocalizable.tr("Localizable", "activityInstructionUpdateLabel", fallback: "Modified")
  /// loco:69b422369e32a806170ba3c2
  public static let addAdvancedSyncDialogTitle = KDriveLocalizable.tr("Localizable", "addAdvancedSyncDialogTitle", fallback: "Sync a folder with kDrive")
  /// loco:69b422a8be3506a1a305ba12
  public static let addAdvancedSyncLocalFolderDescription = KDriveLocalizable.tr("Localizable", "addAdvancedSyncLocalFolderDescription", fallback: "Choose the folder on your computer to sync with kDrive:")
  /// loco:69b42298791d2c19c40f4e92
  public static let addAdvancedSyncLocalFolderTitle = KDriveLocalizable.tr("Localizable", "addAdvancedSyncLocalFolderTitle", fallback: "Synced folder")
  /// loco:69b429241110b141d0085ab2
  public static let addAdvancedSyncRemoteFolderDescription = KDriveLocalizable.tr("Localizable", "addAdvancedSyncRemoteFolderDescription", fallback: "Customize the location of your computer folder on kDrive:")
  /// loco:69b429180e3d6a548e0afac2
  public static let addAdvancedSyncRemoteFolderTitle = KDriveLocalizable.tr("Localizable", "addAdvancedSyncRemoteFolderTitle", fallback: "kDrive location")
  /// loco:698b087a5fc40f623b0789c2
  public static let advancedSyncDescription = KDriveLocalizable.tr("Localizable", "advancedSyncDescription", fallback: "Select a folder on your computer to sync with kDrive.\nYou can access your advanced syncs from the drive picker on the home page.")
  /// loco:698b07cec1d08f40b50bc702
  public static let advancedSyncTitle = KDriveLocalizable.tr("Localizable", "advancedSyncTitle", fallback: "Advanced sync")
  /// loco:6a01c8e3ba328c320801c492
  public static let appToExclude = KDriveLocalizable.tr("Localizable", "appToExclude", fallback: "App to exclude")
  /// loco:698af4376b386d18b9037522
  public static let appUpToDate = KDriveLocalizable.tr("Localizable", "appUpToDate", fallback: "The application is up to date")
  /// loco:698b36f2eb276c03d00e7c07
  public static let autoCleanupLogsDescription = KDriveLocalizable.tr("Localizable", "autoCleanupLogsDescription", fallback: "Deletes logs older than 31 days to save disk space.")
  /// loco:698b36d9eb276c03d00e7c03
  public static let autoCleanupLogsSetting = KDriveLocalizable.tr("Localizable", "autoCleanupLogsSetting", fallback: "Automatic cleanup")
  /// loco:698af0b429d5e005bc08dfb2
  public static let automaticUpdatesSetting = KDriveLocalizable.tr("Localizable", "automaticUpdatesSetting", fallback: "Automatic updates")
  /// loco:698b06836cb93b812800d292
  public static let availableOffline = KDriveLocalizable.tr("Localizable", "availableOffline", fallback: "Available offline")
  /// loco:69943068b17a2d5a500e16b2
  public static let availableOfflineDescription = KDriveLocalizable.tr("Localizable", "availableOfflineDescription", fallback: "Your files are copied to your computer.\nYou can open them at any time, even without an internet connection.")
  /// loco:699db8a1a58425c60d06a902
  public static let backErrorDriveAsleepDescription = KDriveLocalizable.tr("Localizable", "backErrorDriveAsleepDescription", fallback: "You can wake it up from the web interface.")
  /// loco:698af17b4dd554948901a8b2
  public static let betaProgramDescription = KDriveLocalizable.tr("Localizable", "betaProgramDescription", fallback: "Get early access to new versions of the application before they are released to the general public and help improve the app by sharing your improvement ideas with us.")
  /// loco:69a6d9b44d26dc09aa0d0643
  public static let betaProgramTitle = KDriveLocalizable.tr("Localizable", "betaProgramTitle", fallback: "Join the beta program")
  /// loco:69c11aacce7b3b9139008044
  public static let buttonActivateOfflineSync = KDriveLocalizable.tr("Localizable", "buttonActivateOfflineSync", fallback: "Enable offline sync")
  /// loco:698b08da7aafd767de0d78b2
  public static let buttonAddAdvancedSync = KDriveLocalizable.tr("Localizable", "buttonAddAdvancedSync", fallback: "Sync a folder")
  /// loco:698b580c716d616edb0efde2
  public static let buttonAddFileExclusionRule = KDriveLocalizable.tr("Localizable", "buttonAddFileExclusionRule", fallback: "Add a rule")
  /// loco:696a483470f3b70399021c12
  public static let buttonAddStorage = KDriveLocalizable.tr("Localizable", "buttonAddStorage", fallback: "Add storage")
  /// loco:691deb2291b20ac7fd045012
  public static let buttonAdvancedParameters = KDriveLocalizable.tr("Localizable", "buttonAdvancedParameters", fallback: "Advanced settings")
  /// loco:69aad577c1fb41f6e204de02
  public static func buttonApplyToXFiles(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "buttonApplyToXFiles", String(describing: p1), fallback: "Apply to %@ files")
  }
  /// loco:69bd7281cd515cd190042de2
  public static let buttonAskForAccess = KDriveLocalizable.tr("Localizable", "buttonAskForAccess", fallback: "Request access")
  /// loco:6989c98657a76723c20d0e92
  public static let buttonCancel = KDriveLocalizable.tr("Localizable", "buttonCancel", fallback: "Cancel")
  /// loco:69c0f0398ae1831b640e5a62
  public static let buttonChangeFolder = KDriveLocalizable.tr("Localizable", "buttonChangeFolder", fallback: "Change folder")
  /// loco:69c55ddcee6e0bc4d1046935
  public static let buttonChangeToOffline = KDriveLocalizable.tr("Localizable", "buttonChangeToOffline", fallback: "Store offline")
  /// loco:69c55dcf9ae76d95660b7b66
  public static let buttonChangeToOnline = KDriveLocalizable.tr("Localizable", "buttonChangeToOnline", fallback: "Store online")
  /// loco:696a343b72b6dc32e00557a4
  public static let buttonClose = KDriveLocalizable.tr("Localizable", "buttonClose", fallback: "Close")
  /// loco:6a799d2786bd930f640fa666
  public static let buttonCloseDoNotAskAgain = KDriveLocalizable.tr("Localizable", "buttonCloseDoNotAskAgain", fallback: "Close and don’t ask again")
  /// loco:698c5e4ec95ac47af70ec115
  public static let buttonConfigure = KDriveLocalizable.tr("Localizable", "buttonConfigure", fallback: "Configure")
  /// loco:698af6e7b8da51abf504d482
  public static let buttonConfirm = KDriveLocalizable.tr("Localizable", "buttonConfirm", fallback: "Confirm")
  /// loco:698b1376f55227e2c30a2fe4
  public static let buttonConnectAccount = KDriveLocalizable.tr("Localizable", "buttonConnectAccount", fallback: "Connect an account")
  /// loco:6a1e7c41bd3ff43c8d05a542
  public static let buttonContactSupport = KDriveLocalizable.tr("Localizable", "buttonContactSupport", fallback: "Contact support")
  /// loco:691deb0be15255c13908ba42
  public static let buttonContinue = KDriveLocalizable.tr("Localizable", "buttonContinue", fallback: "Continue")
  /// loco:698a09c2c9fb920b0c03e782
  public static let buttonCopyShareLink = KDriveLocalizable.tr("Localizable", "buttonCopyShareLink", fallback: "Copy share link")
  /// loco:68e673c48af12c42e80027c8
  public static let buttonCreateAccount = KDriveLocalizable.tr("Localizable", "buttonCreateAccount", fallback: "Create an account")
  /// loco:69a05e947011da04b4061f23
  public static let buttonCreateNewSync = KDriveLocalizable.tr("Localizable", "buttonCreateNewSync", fallback: "Create a new sync")
  /// loco:698b14e52445668d9d0495a2
  public static let buttonDisconnectAccount = KDriveLocalizable.tr("Localizable", "buttonDisconnectAccount", fallback: "Disconnect this account")
  /// loco:69d905534d8c60bd1f0c9343
  public static let buttonDownloadInProgress = KDriveLocalizable.tr("Localizable", "buttonDownloadInProgress", fallback: "Downloading…")
  /// loco:69d906534d8c60bd1f0c9344
  public static let buttonDownloadManually = KDriveLocalizable.tr("Localizable", "buttonDownloadManually", fallback: "Download manually")
  /// loco:698b0aefb16a3916fc004f32
  public static let buttonEnable = KDriveLocalizable.tr("Localizable", "buttonEnable", fallback: "Enable")
  /// loco:699ef0304ba9f8b4d4046cb4
  public static let buttonErrorResolutionTip = KDriveLocalizable.tr("Localizable", "buttonErrorResolutionTip", fallback: "Understand the issue")
  /// loco:6992eca9a8cb168fe70c0922
  public static let buttonFeedback = KDriveLocalizable.tr("Localizable", "buttonFeedback", fallback: "Share an idea")
  /// loco:6930506962426d4ff30af473
  public static let buttonFinishInstallation = KDriveLocalizable.tr("Localizable", "buttonFinishInstallation", fallback: "Finish installation")
  /// loco:698052d464e4b53cef0e9272
  public static let buttonFixErrors = KDriveLocalizable.tr("Localizable", "buttonFixErrors", fallback: "Fix errors")
  /// loco:6992eabc63e4de22f10535b2
  public static let buttonHelpdesk = KDriveLocalizable.tr("Localizable", "buttonHelpdesk", fallback: "Support")
  /// loco:69304d546385bb9cfc03e524
  public static let buttonKDriveIsActivated = KDriveLocalizable.tr("Localizable", "buttonKDriveIsActivated", fallback: "I’ve activated kDrive")
  /// loco:695e58701870be5cd709d2a2
  public static let buttonKDriveOnline = KDriveLocalizable.tr("Localizable", "buttonKDriveOnline", fallback: "kDrive online")
  /// loco:698c6b43a4de4c85ae0ef552
  public static let buttonKeepAccount = KDriveLocalizable.tr("Localizable", "buttonKeepAccount", fallback: "Keep account")
  /// loco:68e673b2042a15d8470f9452
  public static let buttonLogin = KDriveLocalizable.tr("Localizable", "buttonLogin", fallback: "Sign in")
  /// loco:6992d8c3845cd53c31059f53
  public static let buttonLogOut = KDriveLocalizable.tr("Localizable", "buttonLogOut", fallback: "Sign out")
  /// loco:697a2658a44fbad34f011962
  public static let buttonManage = KDriveLocalizable.tr("Localizable", "buttonManage", fallback: "Manage")
  /// loco:699c5de6289e5ec7bf009722
  public static let buttonManageDiskSpace = KDriveLocalizable.tr("Localizable", "buttonManageDiskSpace", fallback: "Manage disk space")
  /// loco:69aad5b46c5c742d75057663
  public static let buttonManageIndividually = KDriveLocalizable.tr("Localizable", "buttonManageIndividually", fallback: "Handle files individually")
  /// loco:69c120cf7ef61aa7d5019a33
  public static let buttonManageStorage = KDriveLocalizable.tr("Localizable", "buttonManageStorage", fallback: "Manage storage")
  /// loco:698b3ab789def0ffdd073952
  public static let buttonOpenDebugFolder = KDriveLocalizable.tr("Localizable", "buttonOpenDebugFolder", fallback: "Open debug folder")
  /// loco:69c0f107d389e919d90b8280
  public static let buttonOpenFolder = KDriveLocalizable.tr("Localizable", "buttonOpenFolder", fallback: "Open folder")
  /// loco:68b04d823f2b735c170caea2
  public static let buttonOpenInBrowser = KDriveLocalizable.tr("Localizable", "buttonOpenInBrowser", fallback: "Open in browser")
  /// loco:68b04d5a63085b7ab90cea63
  public static let buttonOpenInFinder = KDriveLocalizable.tr("Localizable", "buttonOpenInFinder", fallback: "Open in Finder")
  /// loco:6931a5687031691272002314
  public static let buttonOpenKDrive = KDriveLocalizable.tr("Localizable", "buttonOpenKDrive", fallback: "Open kDrive")
  /// loco:6995ec42567e96a27b08a0f2
  public static let buttonOpenParentFolder = KDriveLocalizable.tr("Localizable", "buttonOpenParentFolder", fallback: "Open parent folder")
  /// loco:699c79a3de97a50065067d72
  public static let buttonOpenSyncExclusionRules = KDriveLocalizable.tr("Localizable", "buttonOpenSyncExclusionRules", fallback: "Manage exclusions")
  /// loco:6a6c9c86ff200576ff04d522
  public static let buttonOpenTrash = KDriveLocalizable.tr("Localizable", "buttonOpenTrash", fallback: "Open the Recycle Bin")
  /// loco:69a7ed0ecbb2fb59660bfa12
  public static let buttonPause = KDriveLocalizable.tr("Localizable", "buttonPause", fallback: "Pause")
  /// loco:697b65a56840f9d35605a134
  public static let buttonRefresh = KDriveLocalizable.tr("Localizable", "buttonRefresh", fallback: "Refresh")
  /// loco:69b275c6f0de2ef07706b5b3
  public static let buttonRemove = KDriveLocalizable.tr("Localizable", "buttonRemove", fallback: "Remove")
  /// Plural format key: "%#@value@"
  public static func buttonRemoveFileExclusionRule(_ p1: Int) -> String {
    return KDriveLocalizable.tr("Localizable", "buttonRemoveFileExclusionRule", p1, fallback: "Plural format key: \"%#@value@\"")
  }
  /// loco:698b07467beec481020cef52
  public static let buttonRemoveSync = KDriveLocalizable.tr("Localizable", "buttonRemoveSync", fallback: "Remove sync")
  /// loco:69bd1fa570d32107fa0f0163
  public static func buttonRenameItem(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "buttonRenameItem", String(describing: p1), fallback: "Rename %@")
  }
  /// loco:69a04f0d2417523ff30850b2
  public static let buttonRestartSync = KDriveLocalizable.tr("Localizable", "buttonRestartSync", fallback: "Resume sync")
  /// loco:6964e1fd78f375ec03073c88
  public static let buttonRestartSynchro = KDriveLocalizable.tr("Localizable", "buttonRestartSynchro", fallback: "Restart sync")
  /// loco:697b6560c18f7ca128034f16
  public static let buttonRetry = KDriveLocalizable.tr("Localizable", "buttonRetry", fallback: "Retry")
  /// loco:69c106a55fd64fd95c00ef42
  public static let buttonReturnToDefaultFolder = KDriveLocalizable.tr("Localizable", "buttonReturnToDefaultFolder", fallback: "Return to default folder")
  /// loco:6989c90fad75adcb2e05c302
  public static let buttonSave = KDriveLocalizable.tr("Localizable", "buttonSave", fallback: "Save")
  /// loco:69a7f03b5fa9c90f560c1192
  public static let buttonSearch = KDriveLocalizable.tr("Localizable", "buttonSearch", fallback: "Search")
  /// loco:6964e1dfed4b6acb0107409a
  public static let buttonSeeActivities = KDriveLocalizable.tr("Localizable", "buttonSeeActivities", fallback: "View activities")
  /// loco:69a6a31c97f5f5084b09e612
  public static let buttonSelect = KDriveLocalizable.tr("Localizable", "buttonSelect", fallback: "Select")
  /// loco:69a6a32d8e33a191f90115f2
  public static let buttonSelected = KDriveLocalizable.tr("Localizable", "buttonSelected", fallback: "Selected")
  /// loco:69b422d7b7de08855d023d32
  public static let buttonSelectFolder = KDriveLocalizable.tr("Localizable", "buttonSelectFolder", fallback: "Select a folder")
  /// loco:698c5cb5f86b52c6fc001fc4
  public static let buttonSelectFolders = KDriveLocalizable.tr("Localizable", "buttonSelectFolders", fallback: "Select folders")
  /// loco:69bac5f6f74824a64304bcd9
  public static let buttonSelectLocation = KDriveLocalizable.tr("Localizable", "buttonSelectLocation", fallback: "Select a location")
  /// loco:6989f2b84f80e68db204aa55
  public static let buttonSend = KDriveLocalizable.tr("Localizable", "buttonSend", fallback: "Send")
  /// loco:6989e1e13690f28b9e0c8b92
  public static let buttonSendLog = KDriveLocalizable.tr("Localizable", "buttonSendLog", fallback: "Send debug folder")
  /// loco:69a7ed31e3754291a4029e52
  public static let buttonSettings = KDriveLocalizable.tr("Localizable", "buttonSettings", fallback: "Open settings")
  /// loco:69240f7b15d05a975c07dc13
  public static let buttonShowOffers = KDriveLocalizable.tr("Localizable", "buttonShowOffers", fallback: "View offers")
  /// loco:698af1b4d7cad5e8710909b2
  public static let buttonShowOption = KDriveLocalizable.tr("Localizable", "buttonShowOption", fallback: "Show options")
  /// loco:69a7ecff1619fbbe5a0c75b3
  public static let buttonStart = KDriveLocalizable.tr("Localizable", "buttonStart", fallback: "Start")
  /// loco:69aae9bfc9000e66e10bb5c2
  public static let buttonStartConflictsResolution = KDriveLocalizable.tr("Localizable", "buttonStartConflictsResolution", fallback: "Start version selection")
  /// loco:69240f6d4433e24658054fd4
  public static let buttonStartForFree = KDriveLocalizable.tr("Localizable", "buttonStartForFree", fallback: "Get started for free")
  /// loco:69c11c88f553aeb0d204aa82
  public static let buttonSynchronizeOffline = KDriveLocalizable.tr("Localizable", "buttonSynchronizeOffline", fallback: "Sync offline")
  /// loco:698aec47dbcc2bef330cf7a9
  public static let buttonUpdate = KDriveLocalizable.tr("Localizable", "buttonUpdate", fallback: "Update")
  /// loco:69d905ce410048ea400b7952
  public static let buttonUpdateNow = KDriveLocalizable.tr("Localizable", "buttonUpdateNow", fallback: "Update now")
  /// loco:697b6767849b0ee24c089f46
  public static let buttonUpdateSubscription = KDriveLocalizable.tr("Localizable", "buttonUpdateSubscription", fallback: "Update subscription")
  /// loco:6989da5609f5a74cc30826c2
  public static let buttonUpgradeOffer = KDriveLocalizable.tr("Localizable", "buttonUpgradeOffer", fallback: "Upgrade")
  /// loco:6af2db6c55197681a509f7d2
  public static let buttonUpgradeSubscriptionShort = KDriveLocalizable.tr("Localizable", "buttonUpgradeSubscriptionShort", fallback: "Upgrade")
  /// loco:69a69d71b2261fc281078712
  public static let buttonValidate = KDriveLocalizable.tr("Localizable", "buttonValidate", fallback: "Confirm")
  /// loco:69a69d809805f64236014d34
  public static let buttonValidateAndGoNext = KDriveLocalizable.tr("Localizable", "buttonValidateAndGoNext", fallback: "Confirm and go to next")
  /// loco:697b65886840f9d35605a132
  public static let buttonWakeUp = KDriveLocalizable.tr("Localizable", "buttonWakeUp", fallback: "Wake up")
  /// loco:69a6aaafc13f93081e04db42
  public static let conflictErrorAction = KDriveLocalizable.tr("Localizable", "conflictErrorAction", fallback: "Choose a version")
  /// loco:69a6a9cae09fee6611099002
  public static let conflictErrorDescription = KDriveLocalizable.tr("Localizable", "conflictErrorDescription", fallback: "Two different versions of these files were detected.")
  /// loco:69a6a9a346b023df2c088bf2
  public static let conflictErrorTitle = KDriveLocalizable.tr("Localizable", "conflictErrorTitle", fallback: "Version conflicts")
  /// loco:69aae8ecbd2a6e29890401b2
  public static let conflictsSearchBoxPlaceholder = KDriveLocalizable.tr("Localizable", "conflictsSearchBoxPlaceholder", fallback: "Search for a file")
  /// loco:698b244d7e73966ce3096b02
  public static let copyingLink = KDriveLocalizable.tr("Localizable", "copyingLink", fallback: "Copying Link…")
  /// loco:698b169cf72c91b1760a7002
  public static let dataManagementDescription = KDriveLocalizable.tr("Localizable", "dataManagementDescription", fallback: "You can customize the usage and operational data collected by Infomaniak to fix bugs and improve the application. Both tools used are hosted and managed exclusively by us.\n\nThe source code of this application can be verified, the information collected is anonymous and your personal information remains strictly confidential and is never shared with third parties.")
  /// loco:698b15ec9e0aad20280f8c02
  public static let dataManagementSettings = KDriveLocalizable.tr("Localizable", "dataManagementSettings", fallback: "Data management")
  /// loco:698b164a5f781b3d5203de12
  public static let dataManagementSubtitle = KDriveLocalizable.tr("Localizable", "dataManagementSubtitle", fallback: "Infomaniak respects your privacy")
  /// loco:698b3a87553e334c1009a7e4
  public static let debugLevelDescription = KDriveLocalizable.tr("Localizable", "debugLevelDescription", fallback: "Select the amount of information to log.")
  /// loco:698b3a4d553e334c1009a7e2
  public static let debugLevelSetting = KDriveLocalizable.tr("Localizable", "debugLevelSetting", fallback: "Debug level")
  /// loco:698b35cccaddc9598c08a6c2
  public static let debugLogsDescription = KDriveLocalizable.tr("Localizable", "debugLogsDescription", fallback: "Allows Infomaniak support to identify the cause of an incident.")
  /// loco:698b35a408fd1ee25f08ab35
  public static let debugLogsSettings = KDriveLocalizable.tr("Localizable", "debugLogsSettings", fallback: "Debug logs")
  /// loco:699c52b6ec7d62ceec060242
  public static let defaultErrorDescription = KDriveLocalizable.tr("Localizable", "defaultErrorDescription", fallback: "Synchronization will restart automatically.\nIf the problem persists, contact our support and attach the technical details below.")
  /// loco:699c52baf0c09a8cdb0b6f92
  public static let defaultErrorDetailsLabel = KDriveLocalizable.tr("Localizable", "defaultErrorDetailsLabel", fallback: "Technical details")
  /// loco:699c52a6b2445603690d7062
  public static let defaultErrorTitle = KDriveLocalizable.tr("Localizable", "defaultErrorTitle", fallback: "An unexpected error occurred")
  /// loco:6a03193b7868f10c96083485
  public static let defaultExclusionAppListDescription = KDriveLocalizable.tr("Localizable", "defaultExclusionAppListDescription", fallback: "These apps are ignored by default and cannot be modified.")
  /// loco:698b571c5bf251efd60b88f2
  public static let defaultExclusionFileListDescription = KDriveLocalizable.tr("Localizable", "defaultExclusionFileListDescription", fallback: "These files are excluded by default and cannot be modified.")
  /// loco:698b56b72776ca5e2e084172
  public static let defaultExclusionFileListHeader = KDriveLocalizable.tr("Localizable", "defaultExclusionFileListHeader", fallback: "Automatic exclusion")
  /// loco:699c5deee592726401053956
  public static let deleteCancelErrorTitle = KDriveLocalizable.tr("Localizable", "deleteCancelErrorTitle", fallback: "Deletion canceled")
  /// loco:69a066863a852bbb830bd326
  public static let dialogDataErrorSyncDirChangeDescription = KDriveLocalizable.tr("Localizable", "dialogDataErrorSyncDirChangeDescription", fallback: "In these situations, a new sync is required to continue using kDrive correctly.")
  /// loco:698c6c6e4f7e07503f0ba762
  public static let dialogNewExclusionRuleTitle = KDriveLocalizable.tr("Localizable", "dialogNewExclusionRuleTitle", fallback: "Add an exclusion rule")
  /// loco:698c6bbd94b70c0d3d09cde4
  public static func dialogRemoveAccountContent(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "dialogRemoveAccountContent", String(describing: p1), fallback: "You are about to disconnect %@ from the application.\nThe sync folder will remain on your computer, but will no longer be synced with kDrive.\n\nAll your data will remain accessible online on kDrive.")
  }
  /// loco:698c6b10661f3226080d11a2
  public static let dialogRemoveAccountTitle = KDriveLocalizable.tr("Localizable", "dialogRemoveAccountTitle", fallback: "Sign out of this account?")
  /// loco:698c7bc013e8b5bced08e614
  public static let dialogSyncDeletionWarningContent = KDriveLocalizable.tr("Localizable", "dialogSyncDeletionWarningContent", fallback: "The local folder will remain on your computer, but it will no longer be synced with kDrive.\nThis action is permanent.\nTo sync your drive again, you will need to reconnect it later.\n\nBefore continuing, make sure all your files are up to date and fully synced.")
  /// loco:698c7b5c30ae98f0e6043132
  public static let dialogSyncDeletionWarningTitle = KDriveLocalizable.tr("Localizable", "dialogSyncDeletionWarningTitle", fallback: "Remove sync?")
  /// loco:698c8c7d965fc74e3209cbc2
  public static let dialogSyncModeChangeWarningContent = KDriveLocalizable.tr("Localizable", "dialogSyncModeChangeWarningContent", fallback: "This operation may take some time depending on the size of your data. If it fails, a full re-sync of the drive may be required.\n\nBefore continuing, make sure all your files are up to date and synced.\n\nDo not close the application during the process.")
  /// loco:698c8c9a965fc74e3209cbc4
  public static let dialogSyncModeChangeWarningTitle = KDriveLocalizable.tr("Localizable", "dialogSyncModeChangeWarningTitle", fallback: "Change sync mode?")
  /// loco:699ffc60759bb427a3087a02
  public static let dialogSystemErrorSyncDirAccessErrorDescription = KDriveLocalizable.tr("Localizable", "dialogSystemErrorSyncDirAccessErrorDescription", fallback: "Here is how to restore sync:")
  /// loco:69a04c38b125963a990be812
  public static let dialogSystemErrorSyncDirDiskMissingErrorDescription = KDriveLocalizable.tr("Localizable", "dialogSystemErrorSyncDirDiskMissingErrorDescription", fallback: "The disk containing your sync folder is no longer connected")
  /// loco:69a04d3d9f59db90d2034a02
  public static let dialogSystemErrorSyncDirDiskMissingErrorTip = KDriveLocalizable.tr("Localizable", "dialogSystemErrorSyncDirDiskMissingErrorTip", fallback: "Reconnect it to resume sync.")
  /// loco:698af1c80126fd2db302b783
  public static let doNotJoin = KDriveLocalizable.tr("Localizable", "doNotJoin", fallback: "Don’t join")
  /// loco:69d90c3e87d4f2c6d30331c2
  public static let downloadAppUrl = KDriveLocalizable.tr("Localizable", "downloadAppUrl", fallback: "https://www.infomaniak.com/en/apps/download-kdrive")
  /// loco:696a260311ac2de6c6029683
  public static let driveAccessDeniedErrorDescription = KDriveLocalizable.tr("Localizable", "driveAccessDeniedErrorDescription", fallback: "You do not have permission to access this kDrive.\nPlease check your permissions or contact your administrator.")
  /// loco:696a25f0bcde38f2b9018124
  public static let driveAccessDeniedErrorTitle = KDriveLocalizable.tr("Localizable", "driveAccessDeniedErrorTitle", fallback: "Access denied to kDrive")
  /// loco:6979e320c8fc8496d00b3a62
  public static let driveAsleepErrorTitle = KDriveLocalizable.tr("Localizable", "driveAsleepErrorTitle", fallback: "Your kDrive is in sleep mode")
  /// loco:696ddb204d9cd9e240095142
  public static let driveLockedAdminErrorDescription = KDriveLocalizable.tr("Localizable", "driveLockedAdminErrorDescription", fallback: "This kDrive has not been renewed. You can no longer access it.\nRenew your subscription to reactivate the service.")
  /// loco:696dda82726515a10a0772c2
  public static let driveLockedErrorDescription = KDriveLocalizable.tr("Localizable", "driveLockedErrorDescription", fallback: "This kDrive has not been renewed. You can no longer access it.\nContact your administrator to reactivate the service.")
  /// loco:696df7c300e7a6e07201ee53
  public static let driveLockedErrorTitle = KDriveLocalizable.tr("Localizable", "driveLockedErrorTitle", fallback: "Your kDrive has expired")
  /// loco:6979e45003f623afa50f5592
  public static let driveLoggingErrorDescription = KDriveLocalizable.tr("Localizable", "driveLoggingErrorDescription", fallback: "Sign in again to continue using kDrive.")
  /// loco:6979e43e93193f40e100ebc2
  public static let driveLoggingErrorTitle = KDriveLocalizable.tr("Localizable", "driveLoggingErrorTitle", fallback: "You have been signed out")
  /// loco:698c6e0a8606b6052c073992
  public static func driveLoggingErrorUserMismatchDescription(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "driveLoggingErrorUserMismatchDescription", String(describing: p1), fallback: "The account used for this connection does not match the one for this kDrive.\nPlease sign in again with the correct email address %@")
  }
  /// loco:698c6dcd9ec7f03e0007a382
  public static let driveLoggingErrorUserMismatchTitle = KDriveLocalizable.tr("Localizable", "driveLoggingErrorUserMismatchTitle", fallback: "This account does not match")
  /// loco:6979e3dfba525501090fbfa8
  public static let driveWakingUpErrorDescription = KDriveLocalizable.tr("Localizable", "driveWakingUpErrorDescription", fallback: "kDrive is waking up… this may take a few moments.")
  /// loco:6979e389195e90fdc909d252
  public static let driveWakingUpErrorTitle = KDriveLocalizable.tr("Localizable", "driveWakingUpErrorTitle", fallback: "kDrive is waking up")
  /// loco:699c5de5e592726401053953
  public static let duplicateNamesErrorTitle = KDriveLocalizable.tr("Localizable", "duplicateNamesErrorTitle", fallback: "Duplicate names")
  /// loco:6a5f1fef9e6b79cec10e40d3
  public static let enableBackgroundActivityDescription = KDriveLocalizable.tr("Localizable", "enableBackgroundActivityDescription", fallback: "kDrive must remain active in your Mac’s settings to update your files.")
  /// loco:6a5f1fc352e21d55a0025802
  public static let enableBackgroundActivityTitle = KDriveLocalizable.tr("Localizable", "enableBackgroundActivityTitle", fallback: "Reactivate kDrive to continue")
  /// loco:698b3654af04fbae590cbf82
  public static let enableDebugLogDescription = KDriveLocalizable.tr("Localizable", "enableDebugLogDescription", fallback: "Record diagnostic information on my computer.")
  /// loco:698b361c54ac23ef050755a2
  public static let enableDebugLogsSetting = KDriveLocalizable.tr("Localizable", "enableDebugLogsSetting", fallback: "Enable debug logging")
  /// loco:6a1992213e832a7f170d5664
  public static func errCaseDescription(_ p1: Any, _ p2: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "errCaseDescription", String(describing: p1), String(describing: p2), fallback: "Another %@ with a name differing only in upper/lower case already exists in this folder. This type of name is not supported by the kDrive application. Rename one of the %@ in kDrive online to synchronize it on your device.")
  }
  /// loco:6a199211062947f2e8006085
  public static let errCaseTitle = KDriveLocalizable.tr("Localizable", "errCaseTitle", fallback: "Case-sensitive name conflict")
  /// loco:699c5e30252e8a13e30ccaa6
  public static func errCreateCancelDescription(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "errCreateCancelDescription", String(describing: p1), fallback: "You do not have the required permissions to add a %@ to this location.\nRequest access from the owner or administrator.")
  }
  /// loco:699c5de63e952e3a3908b794
  public static func errDeleteCancelDescription(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "errDeleteCancelDescription", String(describing: p1), fallback: "You do not have permission to delete this %@. It has been restored to its original location. Request access from the owner or administrator.")
  }
  /// loco:69a051ea38b756bc510d07b2
  public static let errDialogConfigChangedTitle = KDriveLocalizable.tr("Localizable", "errDialogConfigChangedTitle", fallback: "A change was detected in your configuration")
  /// loco:69c11647693dd774a40a7922
  public static let errDialogInvalidSyncSyncDirAccessDescription = KDriveLocalizable.tr("Localizable", "errDialogInvalidSyncSyncDirAccessDescription", fallback: "In these situations, a new sync may be required to continue using kDrive correctly.")
  /// loco:6995ec41f214efe144009444
  public static func errDialogLocalFileAccessDescription(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "errDialogLocalFileAccessDescription", String(describing: p1), fallback: "The access permissions for %@ were changed, preventing it from being synced.")
  }
  /// loco:6995ec4239c94dab2908c002
  public static func errDialogLocalFileAccessFaqLink(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "errDialogLocalFileAccessFaqLink", String(describing: p1), fallback: "Check the %@ to restore access")
  }
  /// loco:6995ec41baed71172b0a6182
  public static func errDialogLocalFileAccessLocationLabel(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "errDialogLocalFileAccessLocationLabel", String(describing: p1), fallback: "Last location of %@:")
  }
  /// loco:69a04b8fbd2b846c4c0dfa42
  public static let errDialogSystemSyncDirDiskMissingTitle = KDriveLocalizable.tr("Localizable", "errDialogSystemSyncDirDiskMissingTitle", fallback: "External disk disconnected")
  /// loco:69c11bf158364c02530e18a3
  public static let errDialogSystemUnableToStartVfsDescription = KDriveLocalizable.tr("Localizable", "errDialogSystemUnableToStartVfsDescription", fallback: "This operation may take some time depending on the amount of data to process.\n\nDo not close the application during the process.\n\nIf it fails, you can easily start a full re-sync of the drive or contact our support.")
  /// loco:69c11b11df0a817d8a01a312
  public static let errDialogSystemUnableToStartVfsTitle = KDriveLocalizable.tr("Localizable", "errDialogSystemUnableToStartVfsTitle", fallback: "Enable offline sync")
  /// loco:696a29351c25c87abb045892
  public static let errDriveMaintenanceDescription = KDriveLocalizable.tr("Localizable", "errDriveMaintenanceDescription", fallback: "This kDrive is temporarily unavailable due to maintenance.\nPlease try again in a few minutes.")
  /// loco:696a2779d558c16f7d0a7ff9
  public static let errDriveMaintenanceTitle = KDriveLocalizable.tr("Localizable", "errDriveMaintenanceTitle", fallback: "Maintenance in progress")
  /// loco:699c5de55ac1efa46908d312
  public static let errDuplicateNamesDescription = KDriveLocalizable.tr("Localizable", "errDuplicateNamesDescription", fallback: "A file or folder with this name already exists.")
  /// loco:699c5de689c9f608fc070e32
  public static let errEditCancelDescription = KDriveLocalizable.tr("Localizable", "errEditCancelDescription", fallback: "You do not have the rights to edit this file.\nThe original version has been kept and your edit has been saved in a separate file with “conflict” in its name. Request access from the owner or administrator.")
  /// loco:699c5dfc89c9f608fc070e36
  public static func errEndWithSpaceDescription(_ p1: Any, _ p2: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "errEndWithSpaceDescription", String(describing: p1), String(describing: p2), fallback: "The name of this %@ ends with a space, preventing it from being synced. Rename the %@ from kDrive online.")
  }
  /// loco:699c5614411d7368440846f6
  public static func errEndWithSpaceTitle(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "errEndWithSpaceTitle", String(describing: p1), fallback: "Trailing space in %@ name")
  }
  /// loco:699c5de592db098f7b0fd183
  public static func errExcludedByTemplateDescription(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "errExcludedByTemplateDescription", String(describing: p1), fallback: "An exclusion rule is preventing this %@ from being synced.")
  }
  /// loco:699c561e7c51c239760379d2
  public static let errExcludedByTemplateTitle = KDriveLocalizable.tr("Localizable", "errExcludedByTemplateTitle", fallback: "Excluded from sync")
  /// loco:699c5df3d6fc7731d507e5e3
  public static let errFileExistsDescription = KDriveLocalizable.tr("Localizable", "errFileExistsDescription", fallback: "A file with this name already exists.")
  /// loco:699c5df6d6fc7731d507e5e5
  public static let errFileLockedDescription = KDriveLocalizable.tr("Localizable", "errFileLockedDescription", fallback: "This file is currently being used by another user.\nYour changes will be synced later.")
  /// loco:699c5613411d7368440846f4
  public static let errFileLockedTitle = KDriveLocalizable.tr("Localizable", "errFileLockedTitle", fallback: "File locked")
  /// loco:699c5de6b7e26cbaa70f2f62
  public static let errFileRescuedDescription = KDriveLocalizable.tr("Localizable", "errFileRescuedDescription", fallback: "This file was deleted on kDrive online while you were editing it. A copy has been kept on your computer in the recovery folder.")
  /// loco:699c5615411d7368440846f8
  public static let errFileRescuedTitle = KDriveLocalizable.tr("Localizable", "errFileRescuedTitle", fallback: "File rescued")
  /// loco:699c74f5a495a84f970d7b72
  public static let errFileTooBigAdminDescription = KDriveLocalizable.tr("Localizable", "errFileTooBigAdminDescription", fallback: "This file exceeds the maximum allowed size (1 TB).\nContact support to unlock the limit.")
  /// loco:699c5df989c9f608fc070e34
  public static let errFileTooBigDescription = KDriveLocalizable.tr("Localizable", "errFileTooBigDescription", fallback: "This file exceeds the maximum allowed size (1 TB).\nContact your administrator to increase the file size limit.")
  /// loco:699dbc6b6214e7b523066c22
  public static let errFileTooBigTitle = KDriveLocalizable.tr("Localizable", "errFileTooBigTitle", fallback: "File too large")
  /// loco:699c5deb5ae8fa2cd40b6d92
  public static let errForbiddenActionTitle = KDriveLocalizable.tr("Localizable", "errForbiddenActionTitle", fallback: "Access forbidden")
  /// loco:698c50d3ad9b9055a00cca42
  public static func errForbiddenCharDescription(_ p1: Any, _ p2: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "errForbiddenCharDescription", String(describing: p1), String(describing: p2), fallback: "The name of this %@ contains one or more characters that are not supported by the kDrive app. Rename %@ using kDrive online.")
  }
  /// loco:699c5dff17e678a1990c53c4
  public static func errForbiddenCharOnlySpacesDescription(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "errForbiddenCharOnlySpacesDescription", String(describing: p1), fallback: "This name contains only spaces and cannot be used. Rename the %@ from kDrive online.")
  }
  /// loco:699c562252bdaf14430f36e4
  public static let errForbiddenCharOnlySpacesTitle = KDriveLocalizable.tr("Localizable", "errForbiddenCharOnlySpacesTitle", fallback: "Invalid name")
  /// loco:698c50bd552fc86c5c043624
  public static let errForbiddenCharTitle = KDriveLocalizable.tr("Localizable", "errForbiddenCharTitle", fallback: "Unsupported character")
  /// loco:69c12bf8540dd631890205a4
  public static let errGenericForbiddenDescription = KDriveLocalizable.tr("Localizable", "errGenericForbiddenDescription", fallback: "You do not have the required permissions to perform this action.\nRequest access from the owner or administrator.")
  /// loco:69c12be5d526565a35067654
  public static let errGenericForbiddenTitle = KDriveLocalizable.tr("Localizable", "errGenericForbiddenTitle", fallback: "Access forbidden")
  /// loco:699c5de53e952e3a3908b792
  public static let errHardlinkDescription = KDriveLocalizable.tr("Localizable", "errHardlinkDescription", fallback: "This file is a hard link that cannot be synced.")
  /// loco:699c56147f87ce6dc70c3e02
  public static let errHardlinkTitle = KDriveLocalizable.tr("Localizable", "errHardlinkTitle", fallback: "Unsupported file type")
  /// loco:6a9802676f9a7de7c7070232
  public static let errInvalidLinkTargetDescription = KDriveLocalizable.tr("Localizable", "errInvalidLinkTargetDescription", fallback: "This link has been excluded from synchronization because its destination path is invalid.\nThe path must be relative and cannot contain a reference to a parent folder, such as \"..\".")
  /// loco:6a9802596d8766bc100cf653
  public static let errInvalidLinkTargetTitle = KDriveLocalizable.tr("Localizable", "errInvalidLinkTargetTitle", fallback: "Invalid destination path")
  /// loco:699dad0f767bc678ce0a7e62
  public static let errInvalidSyncSyncDirAccessDescription = KDriveLocalizable.tr("Localizable", "errInvalidSyncSyncDirAccessDescription", fallback: "This folder is no longer accessible at its original location.")
  /// loco:699dacde9cc743edb40cc832
  public static let errInvalidSyncSyncDirAccessTitle = KDriveLocalizable.tr("Localizable", "errInvalidSyncSyncDirAccessTitle", fallback: "Sync folder not found")
  /// loco:699dadab7e62db51ff089bc4
  public static let errInvalidSyncSyncDirNestingDescription = KDriveLocalizable.tr("Localizable", "errInvalidSyncSyncDirNestingDescription", fallback: "One of your kDrives is synced inside the sync folder of another kDrive.\nMove one of the folders so they are no longer nested, or delete your sync to recreate it.")
  /// loco:699dad8cada34c581005db42
  public static let errInvalidSyncSyncDirNestingTitle = KDriveLocalizable.tr("Localizable", "errInvalidSyncSyncDirNestingTitle", fallback: "Nested kDrives")
  /// loco:698c507a552fc86c5c043622
  public static func errLocalFileAccessDescription(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "errLocalFileAccessDescription", String(describing: p1), fallback: "Cannot access this %@ on your computer. Check that it still exists and that you have the rights to access it.")
  }
  /// loco:698c5065d2a68e9e0e01f7e5
  public static func errLocalFileAccessTitle(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "errLocalFileAccessTitle", String(describing: p1), fallback: "%@ inaccessible")
  }
  /// loco:699c5e029d64978ac00c7d12
  public static func errMoveCancelDescription(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "errMoveCancelDescription", String(describing: p1), fallback: "You do not have the rights to move this %@ here; it will be restored to its original location. Request access from the owner or administrator.")
  }
  /// loco:699c5de73e952e3a3908b796
  public static func errNameLengthDescription(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "errNameLengthDescription", String(describing: p1), fallback: "This name exceeds the allowed length (250 characters). Rename the %@.")
  }
  /// loco:699c5629411d7368440846fa
  public static func errNameLengthTitle(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "errNameLengthTitle", String(describing: p1), fallback: "%@ name too long")
  }
  /// loco:699daf73372e300aeb066ac3
  public static let errNetworkErrorOtherDescription = KDriveLocalizable.tr("Localizable", "errNetworkErrorOtherDescription", fallback: "Unable to connect to kDrive.\nSync will resume automatically once the connection is restored.")
  /// loco:699daf5b0ff22f32d50a7033
  public static let errNetworkErrorOtherTitle = KDriveLocalizable.tr("Localizable", "errNetworkErrorOtherTitle", fallback: "Connection temporarily unavailable")
  /// loco:699c5e04289e5ec7bf009725
  public static let errNotEnoughDiskSpaceDescription = KDriveLocalizable.tr("Localizable", "errNotEnoughDiskSpaceDescription", fallback: "There is not enough space on your computer to sync this file.")
  /// loco:699c562b1a58312b250e8e92
  public static let errNotEnoughDiskSpaceTitle = KDriveLocalizable.tr("Localizable", "errNotEnoughDiskSpaceTitle", fallback: "Insufficient disk space")
  /// loco:699c5e073e952e3a3908b798
  public static let errNotYetSupportedCharDescription = KDriveLocalizable.tr("Localizable", "errNotYetSupportedCharDescription", fallback: "The name of this file contains one or more characters not yet supported by the kDrive application. Rename the file from kDrive online.")
  /// loco:699c562e1a58312b250e8e94
  public static let errNotYetSupportedCharTitle = KDriveLocalizable.tr("Localizable", "errNotYetSupportedCharTitle", fallback: "Unsupported character")
  /// loco:6998110a3f9ff4c3230a4eb2
  public static let errorConnectingToXPCServer = KDriveLocalizable.tr("Localizable", "errorConnectingToXPCServer", fallback: "Looks like we cannot load the app…")
  /// loco:6ac60bf864441a81870fc9d2
  ///  * kDrive Desktop macOS redesign. General failure message when a share link could not be copied to the clipboard.
  public static let errorCopyingShareLink = KDriveLocalizable.tr("Localizable", "errorCopyingShareLink", fallback: "An error occurred while copying the link.")
  /// loco:69aa7fb3753c400c81087842
  public static let errorDeletingAccount = KDriveLocalizable.tr("Localizable", "errorDeletingAccount", fallback: "An error occurred while deleting your account.")
  /// loco:6995e49c8f25367fa9049f42
  public static let errorListFilesToVerifyHeader = KDriveLocalizable.tr("Localizable", "errorListFilesToVerifyHeader", fallback: "Files to verify")
  /// loco:6a1e7c960b63328e7a01f812
  public static let errorListSystemHeader = KDriveLocalizable.tr("Localizable", "errorListSystemHeader", fallback: "System and permissions")
  /// loco:6a460c4f5fd1e1a4fb0a8302
  public static func errorOpeningLocalURL(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "errorOpeningLocalURL", String(describing: p1), fallback: "Failed to open URL %@")
  }
  /// loco:6995dff99537658db20fabb3
  public static let errorPageTitle = KDriveLocalizable.tr("Localizable", "errorPageTitle", fallback: "Errors to fix")
  /// loco:6a2fb7df4af9c895d0043b52
  public static let errorSelectedFolderIncorrect = KDriveLocalizable.tr("Localizable", "errorSelectedFolderIncorrect", fallback: "This folder cannot be synced. Please select a different folder.")
  /// loco:69afcc9e14a34ba0f30ee2a2
  public static let errorStartingInstaller = KDriveLocalizable.tr("Localizable", "errorStartingInstaller", fallback: "Error while trying to start the installer")
  /// loco:69b3e9128555b02b5001ee42
  public static let errorWhileChangingSynchroMode = KDriveLocalizable.tr("Localizable", "errorWhileChangingSynchroMode", fallback: "Error while changing the mode of synchronization")
  /// loco:699c5615d46e9facca0bfdb2
  public static func errPathLengthDescription(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "errPathLengthDescription", String(describing: p1), fallback: "The path to this %@ is too long to be synced. Rename one or more folders it is in to shorten the path.")
  }
  /// loco:699c5613f3c45c54e50247f3
  public static func errPathLengthTitle(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "errPathLengthTitle", String(describing: p1), fallback: "Path to %@ too long")
  }
  /// loco:699c56ad13d88a808b01e104
  public static func errQuotaExceededDescription(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "errQuotaExceededDescription", String(describing: p1), fallback: "Your kDrive is full. Free up space or upgrade your subscription to sync this %@.")
  }
  /// loco:699c56a42dfefb66850e69d2
  public static let errQuotaExceededTitle = KDriveLocalizable.tr("Localizable", "errQuotaExceededTitle", fallback: "Storage limit reached")
  /// loco:699c56b32dfefb66850e69d4
  public static func errReservedNameDescription(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "errReservedNameDescription", String(describing: p1), fallback: "This name is reserved by your computer’s system. Rename the %@ from kDrive online.")
  }
  /// loco:699c561418805cf2a2010952
  public static func errReservedNameTitle(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "errReservedNameTitle", String(describing: p1), fallback: "%@ name reserved")
  }
  /// loco:699ef321392a1b1fe30afd33
  public static let errSystemErrorSyncDirAccessErrorDescription = KDriveLocalizable.tr("Localizable", "errSystemErrorSyncDirAccessErrorDescription", fallback: "Check the location or access rights of the folder.")
  /// loco:699ef2b8af5e8f5e2a00eeb5
  public static let errSystemErrorSyncDirAccessTitle = KDriveLocalizable.tr("Localizable", "errSystemErrorSyncDirAccessTitle", fallback: "Sync folder inaccessible")
  /// loco:6a2197c042aa240e310a72b2
  public static let errSystemLiteSyncNotAllowedDescription = KDriveLocalizable.tr("Localizable", "errSystemLiteSyncNotAllowedDescription", fallback: "LiteSync does not have the necessary permissions to function.\nopen macOS Preferences to enable them.")
  /// loco:6a2197a5620b19f3600003a2
  public static let errSystemLiteSyncNotAllowedTitle = KDriveLocalizable.tr("Localizable", "errSystemLiteSyncNotAllowedTitle", fallback: "Authorization required")
  /// loco:699db2cb55ec6730790b6d02
  public static let errSystemNotEnoughDiskSpaceDescription = KDriveLocalizable.tr("Localizable", "errSystemNotEnoughDiskSpaceDescription", fallback: "Your device’s disk space is full. Sync has been paused. Free up space to resume sync.")
  /// loco:699db2adcb59caa0180bfb43
  public static let errSystemNotEnoughDiskSpaceTitle = KDriveLocalizable.tr("Localizable", "errSystemNotEnoughDiskSpaceTitle", fallback: "Insufficient disk space")
  /// loco:69c113aefce2723e4e02a8b2
  public static let errSystemSyncDirChanged = KDriveLocalizable.tr("Localizable", "errSystemSyncDirChanged", fallback: "This folder is no longer accessible at its original location.")
  /// loco:69a04af840d83256d50795e2
  public static let errSystemSyncDirDiskMissingDescription = KDriveLocalizable.tr("Localizable", "errSystemSyncDirDiskMissingDescription", fallback: "This folder is no longer accessible. Action is required to resume sync.")
  /// loco:69a04aad8185890f2a0fa5d2
  public static let errSystemSyncDirMissingTitle = KDriveLocalizable.tr("Localizable", "errSystemSyncDirMissingTitle", fallback: "Sync folder not found")
  /// loco:699db4392a821651780b5842
  public static let errSystemUnableToStartVfsDescription = KDriveLocalizable.tr("Localizable", "errSystemUnableToStartVfsDescription", fallback: "Lite Sync cannot start. You can continue syncing your files by enabling offline sync in the settings. Contact support if the problem persists.")
  /// loco:699db42197d59a4659020b42
  public static let errSystemUnableToStartVfsTitle = KDriveLocalizable.tr("Localizable", "errSystemUnableToStartVfsTitle", fallback: "Unable to start Lite Sync")
  /// loco:699c561552bdaf14430f36e2
  public static let errTmpBlacklistedDescription = KDriveLocalizable.tr("Localizable", "errTmpBlacklistedDescription", fallback: "Syncing of this item failed. It will be retried automatically later.")
  /// loco:699c561523c0dac10d09b052
  public static let errTmpBlacklistedTitle = KDriveLocalizable.tr("Localizable", "errTmpBlacklistedTitle", fallback: "Sync temporarily failed")
  /// loco:699c56b82dfefb66850e69d6
  public static let errUploadNotTerminatedDescription = KDriveLocalizable.tr("Localizable", "errUploadNotTerminatedDescription", fallback: "The upload could not be completed. Please try again later.")
  /// loco:6a01cb10947c595e7c030a83
  public static let excludeRuleAppDescription = KDriveLocalizable.tr("Localizable", "excludeRuleAppDescription", fallback: "Block apps that might download or modify your files.")
  /// loco:698b0107941b49c4f500aa12
  public static let excludeRuleDescription = KDriveLocalizable.tr("Localizable", "excludeRuleDescription", fallback: "Files matching this rule will not be synced.")
  /// loco:6a01ca75fd0cd802c903fca3
  public static let excludeRuleFileDescription = KDriveLocalizable.tr("Localizable", "excludeRuleFileDescription", fallback: "Prevent certain temporary or system files from being copied to kDrive.")
  /// loco:698b37a3ff1c8782250e1a74
  public static let extendedLogDescription = KDriveLocalizable.tr("Localizable", "extendedLogDescription", fallback: "Enables collection of additional information useful for support.")
  /// loco:698b3778571c7248480ed4c2
  public static let extendedLogSetting = KDriveLocalizable.tr("Localizable", "extendedLogSetting", fallback: "Extended detailed log")
  /// loco:698b37efff1c8782250e1a76
  public static let extendedLogWarning = KDriveLocalizable.tr("Localizable", "extendedLogWarning", fallback: "When this option is enabled, kDrive runs more slowly.")
  /// loco:69cb941c26bf3e633e097a82
  public static let faqUrl = KDriveLocalizable.tr("Localizable", "faqUrl", fallback: "https://www.infomaniak.com/en/support/faq/admin2/kdrive")
  /// loco:6992ec7abaf88a24990d3e13
  public static let feedbackSetting = KDriveLocalizable.tr("Localizable", "feedbackSetting", fallback: "Help us improve kDrive")
  /// loco:69a560c0ef88a6b6b00e49a4
  public static let feedbackURL = KDriveLocalizable.tr("Localizable", "feedbackURL", fallback: "https://feedback.userreport.com/652ad8f0-84c8-4a21-9e31-7a8bd7134f46")
  /// loco:6a072dcb891ba895c309fbc2
  public static let fileExclusionNotificationWarning = KDriveLocalizable.tr("Localizable", "fileExclusionNotificationWarning", fallback: "A notification informs you when a file is excluded by this rule.")
  /// loco:699c56142c8d937001054c82
  public static let fileExistsErrorTitle = KDriveLocalizable.tr("Localizable", "fileExistsErrorTitle", fallback: "File already exists")
  /// loco:6afec1ed259fa742710c2c6c
  public static let fileOpeningDownloadButton = KDriveLocalizable.tr("Localizable", "fileOpeningDownloadButton", fallback: "Download from kDrive")
  /// loco:6b0069129480734da304b7f3
  public static let fileOpeningDownloadFailureMessage = KDriveLocalizable.tr("Localizable", "fileOpeningDownloadFailureMessage", fallback: "The download of the item failed. Please try again.")
  /// Downloading %@…
  public static func fileOpeningDownloadingMessage(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "fileOpeningDownloadingMessage", String(describing: p1), fallback: "Downloading %@…")
  }
  /// loco:6afdd20a9ee4cf55660ee934
  public static func fileOpeningDownloadProgress(_ p1: Any, _ p2: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "fileOpeningDownloadProgress", String(describing: p1), String(describing: p2), fallback: "%@ over %@")
  }
  /// loco:6afdd1cddf6d796ad70d8a52
  public static let fileOpeningDownloadTitle = KDriveLocalizable.tr("Localizable", "fileOpeningDownloadTitle", fallback: "Download")
  /// loco:6afec1b2af0fa7297e057c14
  public static let fileOpeningFailureExplanation = KDriveLocalizable.tr("Localizable", "fileOpeningFailureExplanation", fallback: "You can download it yourself from kDrive in your browser.")
  /// loco:6afebbdb99829c3b5d0dfa94
  public static let fileOpeningFailureTitle = KDriveLocalizable.tr("Localizable", "fileOpeningFailureTitle", fallback: "Cannot open the file")
  /// Downloading the item…
  public static let fileOpeningHydratingMessage = KDriveLocalizable.tr("Localizable", "fileOpeningHydratingMessage", fallback: "Downloading the item…")
  /// loco:6afec9ed750a9c1b47035899
  public static let fileOpeningNotFoundMessage = KDriveLocalizable.tr("Localizable", "fileOpeningNotFoundMessage", fallback: "The requested item could not be found.")
  /// This item is not synchronized yet. Synchronizing it may take some time.
  public static let fileOpeningWaitingSyncMessage = KDriveLocalizable.tr("Localizable", "fileOpeningWaitingSyncMessage", fallback: "This item is not synchronized yet. Synchronizing it may take some time.")
  /// kDrive
  public static let fileOpeningWindowTitle = KDriveLocalizable.tr("Localizable", "fileOpeningWindowTitle", fallback: "kDrive")
  /// loco:698b00c7f04008f614070e52
  public static let filesToExclude = KDriveLocalizable.tr("Localizable", "filesToExclude", fallback: "Files to exclude")
  /// loco:698b05aa9eefd9ba070ce4a2
  public static let fileSyncMode = KDriveLocalizable.tr("Localizable", "fileSyncMode", fallback: "File sync mode")
  /// loco:698b05ecfd0cddb0b90c8b72
  public static let fileSyncModeDescription = KDriveLocalizable.tr("Localizable", "fileSyncModeDescription", fallback: "Define how your files are stored and accessed.")
  /// loco:695e57f549f806b5ef0a3ac2
  public static let folderFavorites = KDriveLocalizable.tr("Localizable", "folderFavorites", fallback: "Favorites")
  /// loco:695e584bbc7544361b08b832
  public static let folderShares = KDriveLocalizable.tr("Localizable", "folderShares", fallback: "Shares")
  /// loco:695e5889bc7544361b08b834
  public static let folderTrash = KDriveLocalizable.tr("Localizable", "folderTrash", fallback: "Trash")
  /// loco:698b111bc1341f8509093622
  public static let forOneHour = KDriveLocalizable.tr("Localizable", "forOneHour", fallback: "For 1 hour")
  /// loco:698b115dd0d747974308d3b2
  public static let forOneWeek = KDriveLocalizable.tr("Localizable", "forOneWeek", fallback: "For one week")
  /// loco:698b1185c1341f8509093624
  public static let forThreeDays = KDriveLocalizable.tr("Localizable", "forThreeDays", fallback: "For three days")
  /// loco:6960b7720cbd5c07340af144
  public static func greetingLabel(_ p1: Any, _ p2: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "greetingLabel", String(describing: p1), String(describing: p2), fallback: "Hello %@, %@")
  }
  /// loco:6964f0b575a31a8d9601a6d7
  public static func helpKDriveName(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "helpKDriveName", String(describing: p1), fallback: "kDrive %@")
  }
  /// loco:69b278d512cd069835039fe2
  public static let helpUrl = KDriveLocalizable.tr("Localizable", "helpUrl", fallback: "https://www.infomaniak.com/en/support")
  /// loco:6989e175cdee4aba850e89b2
  public static let infomaniakSupport = KDriveLocalizable.tr("Localizable", "infomaniakSupport", fallback: "Infomaniak Support")
  /// loco:696a481cf54b5acbc60209c2
  public static let informationBlockKDriveFullSubtitle = KDriveLocalizable.tr("Localizable", "informationBlockKDriveFullSubtitle", fallback: "Free up space or upgrade your plan to continue syncing your files.")
  /// loco:696a47fd5b6db1a9b1063182
  public static let informationBlockKDriveFullTitle = KDriveLocalizable.tr("Localizable", "informationBlockKDriveFullTitle", fallback: "Your kDrive is full")
  /// loco:698053a65bddc8df790d0212
  public static let informationBlockSynchroErrorSubtitle = KDriveLocalizable.tr("Localizable", "informationBlockSynchroErrorSubtitle", fallback: "Some files could not be synced.")
  /// Plural format key: "%#@value@"
  public static func informationBlockSynchroErrorTitle(_ p1: Int) -> String {
    return KDriveLocalizable.tr("Localizable", "informationBlockSynchroErrorTitle", p1, fallback: "Plural format key: \"%#@value@\"")
  }
  /// loco:69c4e8bed4e0fde818045ab2
  public static let informationBlockTmpDirAccessErrorSubtitle = KDriveLocalizable.tr("Localizable", "informationBlockTmpDirAccessErrorSubtitle", fallback: "We cannot access your files. Restart the application to resume sync. If the problem continues, contact support.")
  /// loco:69c4e8b82884a264150d2583
  public static let informationBlockTmpDirAccessErrorTitle = KDriveLocalizable.tr("Localizable", "informationBlockTmpDirAccessErrorTitle", fallback: "Connection to kDrive interrupted")
  /// loco:6a5f21a860fed997a40cfc45
  public static let instructionEnableBackgroundActivity = KDriveLocalizable.tr("Localizable", "instructionEnableBackgroundActivity", fallback: "In \"Background App Refresh\", enable kDrive")
  /// loco:6a5f21c0aa99ab499a097e82
  public static let instructionEnableBackgroundActivityArgument = KDriveLocalizable.tr("Localizable", "instructionEnableBackgroundActivityArgument", fallback: "Background App Refresh")
  /// loco:6930595e7664999c6a08c8a4
  public static let instructionEnableKDrive = KDriveLocalizable.tr("Localizable", "instructionEnableKDrive", fallback: "Activate kDrive.app")
  /// loco:693059768c31ab63990a0c82
  public static let instructionEnableKDriveArgument = KDriveLocalizable.tr("Localizable", "instructionEnableKDriveArgument", fallback: "kDrive.app")
  /// loco:69314c10606d30eb26081742
  public static let instructionEnableKDriveHint = KDriveLocalizable.tr("Localizable", "instructionEnableKDriveHint", fallback: "You must activate kDrive.app before continuing")
  /// loco:69314cfb358e5c25a50b1fb3
  public static let instructionFullDisk = KDriveLocalizable.tr("Localizable", "instructionFullDisk", fallback: "Activate kDrive and kDrive LiteSync Extension")
  /// loco:69314c248389940c6c08d902
  public static let instructionFullDiskHint = KDriveLocalizable.tr("Localizable", "instructionFullDiskHint", fallback: "You must activate authorizations before continuing")
  /// loco:6a5f2134015fb9713f080a45
  public static let instructionOpenLoginItems = KDriveLocalizable.tr("Localizable", "instructionOpenLoginItems", fallback: "Select Login Items & Extensions")
  /// loco:6a5f2172e2e3f0313908bcc5
  public static let instructionOpenLoginItemsLink = KDriveLocalizable.tr("Localizable", "instructionOpenLoginItemsLink", fallback: "Login Items & Extensions")
  /// loco:69314c4aba85c2962d068dc2
  public static let instructionOpenPrivacySecurity = KDriveLocalizable.tr("Localizable", "instructionOpenPrivacySecurity", fallback: "Go to Privacy & Security > Full disk access")
  /// loco:69314c54606d30eb26081743
  public static let instructionOpenPrivacySecurityArgument = KDriveLocalizable.tr("Localizable", "instructionOpenPrivacySecurityArgument", fallback: "Full disk access")
  /// loco:69314c62739c205c410aa082
  public static let instructionOpenPrivacySecurityLink = KDriveLocalizable.tr("Localizable", "instructionOpenPrivacySecurityLink", fallback: "Privacy & Security")
  /// loco:6a5dec4eb30fba54030e8892
  public static let instructionOpenSecurityExtensions = KDriveLocalizable.tr("Localizable", "instructionOpenSecurityExtensions", fallback: "Select Login Items & Extensions > Endpoint Security Extensions")
  /// loco:6a5decab3ca135b7a5027ba2
  public static let instructionOpenSecurityExtensionsArgument = KDriveLocalizable.tr("Localizable", "instructionOpenSecurityExtensionsArgument", fallback: "Endpoint Security Extensions")
  /// loco:6930592bfd6c86f6690db6d5
  public static let instructionOpenSecurityExtensionsArgumentLegacy = KDriveLocalizable.tr("Localizable", "instructionOpenSecurityExtensionsArgumentLegacy", fallback: "Security extensions")
  /// loco:69305911b203efcf750e7bb4
  public static let instructionOpenSecurityExtensionsLegacy = KDriveLocalizable.tr("Localizable", "instructionOpenSecurityExtensionsLegacy", fallback: "Select Open & Extensions > Security extensions")
  /// loco:6a5dec91ef4352b17c064f32
  public static let instructionOpenSecurityExtensionsLink = KDriveLocalizable.tr("Localizable", "instructionOpenSecurityExtensionsLink", fallback: "Login Items & Extensions")
  /// loco:693059483fc5023f6a0f86b3
  public static let instructionOpenSecurityExtensionsLinkLegacy = KDriveLocalizable.tr("Localizable", "instructionOpenSecurityExtensionsLinkLegacy", fallback: "Open & Extensions")
  /// loco:6ad7140e17c71fcc16055532
  public static let instructionOpenSystemSettings = KDriveLocalizable.tr("Localizable", "instructionOpenSystemSettings", fallback: "Open System Settings > General")
  /// loco:6ad7141185062f3cbf0caf52
  public static let instructionOpenSystemSettingsLink = KDriveLocalizable.tr("Localizable", "instructionOpenSystemSettingsLink", fallback: "System Settings")
  /// loco:6a16da43bc4d91f15c0416e2
  public static let kSuiteOfferUrl = KDriveLocalizable.tr("Localizable", "kSuiteOfferUrl", fallback: "https://www.infomaniak.com/en/ksuite")
  /// Create and collaborate without limits
  public static let ksuiteProBannerDescription = KDriveLocalizable.tr("Localizable", "ksuiteProBannerDescription", fallback: "Create and collaborate without limits")
  /// loco:69a0079a3f0464f2af0a25d3
  public static let labelAccessRightsModified = KDriveLocalizable.tr("Localizable", "labelAccessRightsModified", fallback: "Access rights modified")
  /// loco:6989c851ba57b190ff0ebbf2
  public static let labelAllowTracking = KDriveLocalizable.tr("Localizable", "labelAllowTracking", fallback: "Allow tracking")
  /// loco:6a0b062a269f9f6d54046565
  public static let labelAppID = KDriveLocalizable.tr("Localizable", "labelAppID", fallback: "Application Identifier")
  /// loco:6a155a770336fcc4820ebf57
  public static let labelApplicationName = KDriveLocalizable.tr("Localizable", "labelApplicationName", fallback: "Application Name")
  /// loco:69a6a42b7dda553eac028754
  public static let labelAuthor = KDriveLocalizable.tr("Localizable", "labelAuthor", fallback: "Author")
  /// loco:69aac15193f089df1a016352
  public static let labelChooseConflictVersion = KDriveLocalizable.tr("Localizable", "labelChooseConflictVersion", fallback: "Choose which version of your files you want to keep.")
  /// loco:69aae4641dd9b6d9260b1dd2
  public static let labelChooseConflictVersionIndividual = KDriveLocalizable.tr("Localizable", "labelChooseConflictVersionIndividual", fallback: "For each file, select the version to keep.")
  /// loco:6a6b5bc4ab6ea93eee08e6ca
  public static let labelComputerLocation = KDriveLocalizable.tr("Localizable", "labelComputerLocation", fallback: "Location on computer")
  /// loco:69a6a189b148a1a71e0ed432
  public static let labelConflictDialogQuestion = KDriveLocalizable.tr("Localizable", "labelConflictDialogQuestion", fallback: "Which version do you want to keep?")
  /// loco:69a6a149ab7804a872011ae3
  public static let labelConflictDialogTitle = KDriveLocalizable.tr("Localizable", "labelConflictDialogTitle", fallback: "Choose the version to keep")
  /// loco:69aad32560082fe51d04e453
  public static func labelConflictStrategyKeepLocalDescription(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "labelConflictStrategyKeepLocalDescription", String(describing: p1), fallback: "The online versions of these %@ files will be replaced by your local versions.\nBeware, this may overwrite your collaborators’ work.")
  }
  /// loco:69aad31a1e6f4653e90deca2
  public static let labelConflictStrategyKeepLocalTitle = KDriveLocalizable.tr("Localizable", "labelConflictStrategyKeepLocalTitle", fallback: "Keep local versions only")
  /// loco:69aacea7c2c6d1b9ad00e592
  public static let labelConflictStrategyKeepMostRecentDescription = KDriveLocalizable.tr("Localizable", "labelConflictStrategyKeepMostRecentDescription", fallback: "For each conflict, we will automatically keep the version (local or online) modified most recently. This is the safest choice in most cases.")
  /// loco:69aacd5d37efef69510a4112
  public static let labelConflictStrategyKeepMostRecentTitle = KDriveLocalizable.tr("Localizable", "labelConflictStrategyKeepMostRecentTitle", fallback: "Keep the most recent versions")
  /// loco:69aad30606787d9e31090c12
  public static func labelConflictStrategyKeepRemoteDescription(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "labelConflictStrategyKeepRemoteDescription", String(describing: p1), fallback: "All local changes for these %@ files will be discarded.\nUseful if you know the important work is online on kDrive.")
  }
  /// loco:69aad2fb60082fe51d04e452
  public static let labelConflictStrategyKeepRemoteTitle = KDriveLocalizable.tr("Localizable", "labelConflictStrategyKeepRemoteTitle", fallback: "Keep online versions only")
  /// loco:69a012ce9c6aefa11d0c0a22
  public static func labelCreateNewSync(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "labelCreateNewSync", String(describing: p1), fallback: "Create a %@.")
  }
  /// loco:69a6a43c586562e1ae0e9142
  public static let labelDate = KDriveLocalizable.tr("Localizable", "labelDate", fallback: "Date")
  /// loco:69a00df5cee58fe1c90de9e2
  public static let labelFAQ = KDriveLocalizable.tr("Localizable", "labelFAQ", fallback: "FAQ")
  /// loco:69bd5439d1397465ce0d8572
  public static let labelFileLowerCase = KDriveLocalizable.tr("Localizable", "labelFileLowerCase", fallback: "file")
  /// loco:6989ff5b78003eb4e20e2652
  public static let labelFolder = KDriveLocalizable.tr("Localizable", "labelFolder", fallback: "Folder")
  /// loco:69a007e73eee9bc51f08bae3
  public static let labelFolderDeleted = KDriveLocalizable.tr("Localizable", "labelFolderDeleted", fallback: "Folder deleted")
  /// loco:69a067f92558059af802c6f2
  public static let labelFolderDisplacedOrModified = KDriveLocalizable.tr("Localizable", "labelFolderDisplacedOrModified", fallback: "Folder moved or modified")
  /// loco:69a06836f878b875f20414c2
  public static let labelFolderDisplacedOrModifiedTip = KDriveLocalizable.tr("Localizable", "labelFolderDisplacedOrModifiedTip", fallback: "The folder may have been moved to another disk and then returned to its original location.")
  /// loco:69bd54253484750cc508b092
  public static let labelFolderLowerCase = KDriveLocalizable.tr("Localizable", "labelFolderLowerCase", fallback: "folder")
  /// loco:69a004c4b20bdca67000eba2
  public static let labelFolderMovedOrRenamed = KDriveLocalizable.tr("Localizable", "labelFolderMovedOrRenamed", fallback: "Folder moved or renamed")
  /// loco:69a06865762f35915703bd32
  public static let labelFolderRecreatedOrReplaced = KDriveLocalizable.tr("Localizable", "labelFolderRecreatedOrReplaced", fallback: "Folder recreated or replaced")
  /// loco:69a06888a8f938beef0635f2
  public static let labelFolderRecreatedOrReplacedTip = KDriveLocalizable.tr("Localizable", "labelFolderRecreatedOrReplacedTip", fallback: "The folder was deleted and recreated, or replaced by another folder with the same name.")
  /// loco:698c656e3e4e4bbf4f02bde2
  public static let labelJustNow = KDriveLocalizable.tr("Localizable", "labelJustNow", fallback: "just now")
  /// loco:698c6a57a5f62ca5f1091942
  public static let labelkDriveManagement = KDriveLocalizable.tr("Localizable", "labelkDriveManagement", fallback: "kDrive management")
  /// loco:698aecc409658598f60cc334
  public static func labelKDriveVersion(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "labelKDriveVersion", String(describing: p1), fallback: "kDrive %@")
  }
  /// loco:69a81e43ec7b4ff05a0b50d2
  public static let labelLocal = KDriveLocalizable.tr("Localizable", "labelLocal", fallback: "Local")
  /// loco:69aac3530302ea9cb209d153
  public static func labelManyConflictTitle(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "labelManyConflictTitle", String(describing: p1), fallback: "%@ files have been modified both on your computer and on kDrive.")
  }
  /// loco:69a6a3ed7dda553eac028752
  public static let labelMostRecent = KDriveLocalizable.tr("Localizable", "labelMostRecent", fallback: "Most recent")
  /// loco:6ad371f8a1b7e5f4b90d86b2
  public static let labelMySubscription = KDriveLocalizable.tr("Localizable", "labelMySubscription", fallback: "My Subscription")
  /// loco:6989fec57ca0d7305008b1e2
  public static let labelName = KDriveLocalizable.tr("Localizable", "labelName", fallback: "Name")
  /// loco:69a0675de82f7e271b0c54d2
  public static let labelNewDeviceDetected = KDriveLocalizable.tr("Localizable", "labelNewDeviceDetected", fallback: "New device detected")
  /// loco:69a067979b511e9c830b1642
  public static let labelNewDeviceDetectedTip = KDriveLocalizable.tr("Localizable", "labelNewDeviceDetectedTip", fallback: "You are using kDrive on a new computer, after restoring from a backup.")
  /// loco:69a0130cbdb1efd10d0939a3
  public static let labelNewSync = KDriveLocalizable.tr("Localizable", "labelNewSync", fallback: "new sync")
  /// loco:69aafa69b473f615ee031a64
  public static let labelNoConflictsFound = KDriveLocalizable.tr("Localizable", "labelNoConflictsFound", fallback: "No conflicts match your search")
  /// loco:69c2644abc5e9a04d80150f4
  public static let labelNoErrorsToFix = KDriveLocalizable.tr("Localizable", "labelNoErrorsToFix", fallback: "No errors to fix")
  /// loco:698b5869ab41083f11042b52
  public static let labelNotifications = KDriveLocalizable.tr("Localizable", "labelNotifications", fallback: "Notification")
  /// loco:6a1561e8fb5669a82f04fe44
  public static let labelNotifyIfFileExcluded = KDriveLocalizable.tr("Localizable", "labelNotifyIfFileExcluded", fallback: "Notify if file excluded")
  /// loco:69a6e4aceff2d992ad059324
  public static let labelOff = KDriveLocalizable.tr("Localizable", "labelOff", fallback: "Off")
  /// loco:69a81e31f454e9ee2b012722
  public static let labelOnline = KDriveLocalizable.tr("Localizable", "labelOnline", fallback: "Online")
  /// loco:69c116cc1eebd82cd2031674
  public static let labelOnlineFolderDeletedOrRenamed = KDriveLocalizable.tr("Localizable", "labelOnlineFolderDeletedOrRenamed", fallback: "Online folder deleted")
  /// loco:69c116b9a39e29283f05d3e4
  public static let labelOnlineFolderDeletedOrRenamedTip = KDriveLocalizable.tr("Localizable", "labelOnlineFolderDeletedOrRenamedTip", fallback: "The synced folder was deleted on kDrive online or is no longer accessible.")
  /// loco:69a0040b768059140500484a
  public static let labelOriginalLocation = KDriveLocalizable.tr("Localizable", "labelOriginalLocation", fallback: "Original location:")
  /// loco:69aace12c2ddcf448e017c32
  public static let labelRecommended = KDriveLocalizable.tr("Localizable", "labelRecommended", fallback: "Recommended")
  /// loco:69c117446ac92c1902088ab4
  public static let labelRemoteAccessRightsModifiedTip = KDriveLocalizable.tr("Localizable", "labelRemoteAccessRightsModifiedTip", fallback: "The folder may have been moved to another disk and then returned to its original location.")
  /// loco:6a6b56f9a1b071169c0f64f2
  public static let labelRemoteLocation = KDriveLocalizable.tr("Localizable", "labelRemoteLocation", fallback: "Location on kDrive")
  /// loco:69a0058cb6529d830904d094
  public static let labelRestoreToOriginalLocation = KDriveLocalizable.tr("Localizable", "labelRestoreToOriginalLocation", fallback: "Restore it to its original location.")
  /// loco:698b58377672899b9301a142
  public static let labelRules = KDriveLocalizable.tr("Localizable", "labelRules", fallback: "Rules")
  /// loco:698b2f6aae1ca9d0290ad174
  public static let labelSameAsSystem = KDriveLocalizable.tr("Localizable", "labelSameAsSystem", fallback: "Same as system")
  /// loco:6989ff974ef31503cb002e23
  public static let labelSize = KDriveLocalizable.tr("Localizable", "labelSize", fallback: "Size")
  /// loco:698a070557f1356c46048003
  public static let labelStatus = KDriveLocalizable.tr("Localizable", "labelStatus", fallback: "Status")
  /// loco:69bbf39c8b5d154c9b0e76b2
  public static let labelSyncedFolders = KDriveLocalizable.tr("Localizable", "labelSyncedFolders", fallback: "Synced folders")
  /// loco:69a07364c232b528bf01b672
  public static let labelSyncFolder = KDriveLocalizable.tr("Localizable", "labelSyncFolder", fallback: "Sync folders")
  /// loco:698c4ae9a90fef6269010692
  public static let labelSynchronisation = KDriveLocalizable.tr("Localizable", "labelSynchronisation", fallback: "Synchronization")
  /// loco:698c49120217e0fe6308b0c2
  public static let labelSyncLocation = KDriveLocalizable.tr("Localizable", "labelSyncLocation", fallback: "Location")
  /// loco:698aeefb604e522161001392
  public static let labelTime = KDriveLocalizable.tr("Localizable", "labelTime", fallback: "Time")
  /// loco:69a6994cc60d93f50404f812
  public static func labelXoverY(_ p1: Any, _ p2: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "labelXoverY", String(describing: p1), String(describing: p2), fallback: "%@ of %@")
  }
  /// loco:698b0dd551a7a263e6030a72
  public static let languageSetting = KDriveLocalizable.tr("Localizable", "languageSetting", fallback: "Language")
  /// loco:698b02fbc4b83479960bbf92
  public static let largeFolderRecommendation = KDriveLocalizable.tr("Localizable", "largeFolderRecommendation", fallback: "The full folder is large.\nTo speed up the upload, we recommend sending only the last kDrive session.")
  /// loco:698b12a03edc9705b80c71c2
  public static let learnMore = KDriveLocalizable.tr("Localizable", "learnMore", fallback: "Learn more")
  /// loco:6989dc0e68071269990c2942
  public static let licensesHyperLink = KDriveLocalizable.tr("Localizable", "licensesHyperLink", fallback: "LGPL v3 License - Git Sources")
  /// loco:698a1276e1c66ed33b03bf32
  public static let linkCopiedToClipboardTitle = KDriveLocalizable.tr("Localizable", "linkCopiedToClipboardTitle", fallback: "Link copied to clipboard")
  /// loco:6a17d566053e72a9fd087b52
  public static let liteSyncUnavailableDescriptionMac = KDriveLocalizable.tr("Localizable", "liteSyncUnavailableDescriptionMac", fallback: "Incompatible drive or folder directly at the root of the drive (e.g., choose a folder like /My drive instead of /)")
  /// loco:699daea7c2085834e309e844
  public static let logicErrorFullListParsingErrorDescription = KDriveLocalizable.tr("Localizable", "logicErrorFullListParsingErrorDescription", fallback: "Some file names may contain special characters that are not supported (such as double quotes, backslashes, or line breaks).\n\nPlease check and rename files containing unusual characters, then try again.")
  /// loco:699dae59b2e799063c0eee05
  public static let logicErrorFullListParsingErrorTitle = KDriveLocalizable.tr("Localizable", "logicErrorFullListParsingErrorTitle", fallback: "Invalid file name")
  /// loco:698b392cacfe189ede0cf082
  public static let logLevelDebug = KDriveLocalizable.tr("Localizable", "logLevelDebug", fallback: "Debug")
  /// loco:698b3972f0be39d922008ec3
  public static let logLevelError = KDriveLocalizable.tr("Localizable", "logLevelError", fallback: "Error")
  /// loco:698b3982f6e48fd003019f52
  public static let logLevelFatal = KDriveLocalizable.tr("Localizable", "logLevelFatal", fallback: "Fatal")
  /// loco:698b393d2a881def5c0fe142
  public static let logLevelInfo = KDriveLocalizable.tr("Localizable", "logLevelInfo", fallback: "Info")
  /// loco:698b394a2a881def5c0fe144
  public static let logLevelWarning = KDriveLocalizable.tr("Localizable", "logLevelWarning", fallback: "Warning")
  /// loco:6989f263fe556601b70fe7a2
  public static let logUploadPopupTitle = KDriveLocalizable.tr("Localizable", "logUploadPopupTitle", fallback: "Send debug folder to Infomaniak support")
  /// loco:69aaacf3df901b5cea00cd92
  public static let manyConflictErrorDescription = KDriveLocalizable.tr("Localizable", "manyConflictErrorDescription", fallback: "Different versions of these files were detected.")
  /// loco:69aaac472fbbf3de57090942
  public static func manyConflictErrorTitle(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "manyConflictErrorTitle", String(describing: p1), fallback: "%@ version conflicts detected")
  }
  /// loco:6a9ea3f9ee85c0002403efc5
  public static func manyDeleteDialogFilesHeader(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "manyDeleteDialogFilesHeader", String(describing: p1), fallback: "%@ items deleted")
  }
  /// loco:6a6c9bf050ca28e030064893
  public static let manyDeleteDialogHardLimitContent = KDriveLocalizable.tr("Localizable", "manyDeleteDialogHardLimitContent", fallback: "Synchronization is paused to prevent accidental deletion.\nWhat would you like to do?")
  /// loco:6a6c9c2250ca28e030064894
  public static let manyDeleteDialogHardLimitPrimary = KDriveLocalizable.tr("Localizable", "manyDeleteDialogHardLimitPrimary", fallback: "Restore the files")
  /// loco:6a6c9c3be4819f7c890366e2
  public static func fileOpeningDownloadingMessage(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "fileOpeningDownloadingMessage", String(describing: p1), fallback: "Downloading %@…")
  }
  public static let fileOpeningHydratingMessage = KDriveLocalizable.tr("Localizable", "fileOpeningHydratingMessage", fallback: "Downloading the item…")
  public static let fileOpeningWaitingSyncMessage = KDriveLocalizable.tr("Localizable", "fileOpeningWaitingSyncMessage", fallback: "This item is not synchronized yet. Synchronizing it may take some time.")
  public static let fileOpeningWindowTitle = KDriveLocalizable.tr("Localizable", "fileOpeningWindowTitle", fallback: "kDrive")
  public static let fileOpeningDownloadTitle = KDriveLocalizable.tr("Localizable", "fileOpeningDownloadTitle", fallback: "Download")
  public static func fileOpeningDownloadProgress(_ p1: Any, _ p2: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "fileOpeningDownloadProgress", String(describing: p1), String(describing: p2), fallback: "%1$@ over %2$@")
  }
  public static let fileOpeningFailureTitle = KDriveLocalizable.tr("Localizable", "fileOpeningFailureTitle", fallback: "Cannot open the file")
  public static let fileOpeningFailureExplanation = KDriveLocalizable.tr("Localizable", "fileOpeningFailureExplanation", fallback: "You can download it yourself from kDrive in your browser.")
  public static let fileOpeningDownloadButton = KDriveLocalizable.tr("Localizable", "fileOpeningDownloadButton", fallback: "Download from kDrive")
  public static let manyDeleteDialogHardLimitSecondary = KDriveLocalizable.tr("Localizable", "manyDeleteDialogHardLimitSecondary", fallback: "Delete online as well")
  public static func manyDeleteDialogOtherPlaceholder(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "manyDeleteDialogOtherPlaceholder", String(describing: p1), fallback: "and %@ other items")
  }
  /// loco:6a6c9cb7e46a51ff3e04e779
  public static let manyDeleteDialogSoftLimitContent = KDriveLocalizable.tr("Localizable", "manyDeleteDialogSoftLimitContent", fallback: "These files can still be recovered from the kDrive Recycle Bin.")
  /// loco:6a6c9cde3113a18766030f05
  public static let manyDeleteDialogSoftLimitDoNotShowAgain = KDriveLocalizable.tr("Localizable", "manyDeleteDialogSoftLimitDoNotShowAgain", fallback: "Don’t show this warning again")
  /// loco:6a6c9bbdc9295e0aa40aede2
  public static func manyDeleteDialogTitle(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "manyDeleteDialogTitle", String(describing: p1), fallback: "%@ items deleted from your folder")
  }
  /// loco:698b2e50ea6bcf51bf026fc2
  public static let matomoDescription = KDriveLocalizable.tr("Localizable", "matomoDescription", fallback: "Matomo is an analytics tool hosted and managed exclusively by Infomaniak to understand how the application is used.\n\nAnalyzing this data allows our team to continuously improve the application’s interface.")
  /// loco:6ab62d7da8644a8505055479
  public static func menuAbout(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "menuAbout", String(describing: p1), fallback: "About %@")
  }
  /// loco:6ab62dc20048b37cef04f840
  public static let menuBringAllToFront = KDriveLocalizable.tr("Localizable", "menuBringAllToFront", fallback: "Bring All to Front")
  /// loco:6ab62d95503409dc3f094356
  public static let menuCloseWindow = KDriveLocalizable.tr("Localizable", "menuCloseWindow", fallback: "Close Window")
  /// loco:6ab62d9d6633507bdd0aae97
  public static let menuCopy = KDriveLocalizable.tr("Localizable", "menuCopy", fallback: "Copy")
  /// loco:6ab62db46633507bdd0aaea5
  public static let menuCustomizeToolbar = KDriveLocalizable.tr("Localizable", "menuCustomizeToolbar", fallback: "Customize Toolbar…")
  /// loco:6ab62d9a37e9f83ca8022dfb
  public static let menuCut = KDriveLocalizable.tr("Localizable", "menuCut", fallback: "Cut")
  /// loco:6ab62da60048b37cef04f832
  public static let menuDelete = KDriveLocalizable.tr("Localizable", "menuDelete", fallback: "Delete")
  /// loco:6ab62d98d9a5024f0105cca8
  public static let menuEdit = KDriveLocalizable.tr("Localizable", "menuEdit", fallback: "Edit")
  /// loco:6ab62db70048b37cef04f83b
  public static let menuEnterFullScreen = KDriveLocalizable.tr("Localizable", "menuEnterFullScreen", fallback: "Enter Full Screen")
  /// loco:6ab62d920048b37cef04f828
  public static let menuFile = KDriveLocalizable.tr("Localizable", "menuFile", fallback: "File")
  /// loco:6ab62dacd9a5024f0105ccb4
  public static let menuFind = KDriveLocalizable.tr("Localizable", "menuFind", fallback: "Find…")
  /// loco:6ab62dc537e9f83ca8022e17
  public static let menuHelp = KDriveLocalizable.tr("Localizable", "menuHelp", fallback: "Help")
  /// loco:6ab62d86a8644a850505547c
  public static func menuHide(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "menuHide", String(describing: p1), fallback: "Hide %@")
  }
  /// loco:6ab62d896633507bdd0aae8c
  public static let menuHideOthers = KDriveLocalizable.tr("Localizable", "menuHideOthers", fallback: "Hide Others")
  /// loco:6ab62dbdd9a5024f0105ccbf
  public static let menuMinimize = KDriveLocalizable.tr("Localizable", "menuMinimize", fallback: "Minimize")
  /// loco:6ab62da037e9f83ca8022dff
  public static let menuPaste = KDriveLocalizable.tr("Localizable", "menuPaste", fallback: "Paste")
  /// loco:6ab62da3503409dc3f09435c
  public static let menuPasteAndMatchStyle = KDriveLocalizable.tr("Localizable", "menuPasteAndMatchStyle", fallback: "Paste and Match Style")
  /// loco:6ab62d8f10ba3f1d070e3a4e
  public static func menuQuit(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "menuQuit", String(describing: p1), fallback: "Quit %@")
  }
  /// loco:6ab62da9a8644a850505548e
  public static let menuSelectAll = KDriveLocalizable.tr("Localizable", "menuSelectAll", fallback: "Select All")
  /// loco:6ab62d83503409dc3f09434c
  public static let menuServices = KDriveLocalizable.tr("Localizable", "menuServices", fallback: "Services")
  /// loco:6ab62d806633507bdd0aae87
  public static let menuSettings = KDriveLocalizable.tr("Localizable", "menuSettings", fallback: "Settings…")
  /// loco:6ab62d8c0048b37cef04f823
  public static let menuShowAll = KDriveLocalizable.tr("Localizable", "menuShowAll", fallback: "Show All")
  /// loco:6ab62db137e9f83ca8022e0b
  public static let menuShowToolbar = KDriveLocalizable.tr("Localizable", "menuShowToolbar", fallback: "Show Toolbar")
  /// loco:6ab62daf0048b37cef04f835
  public static let menuView = KDriveLocalizable.tr("Localizable", "menuView", fallback: "View")
  /// loco:6ab62dba10ba3f1d070e3a66
  public static let menuWindow = KDriveLocalizable.tr("Localizable", "menuWindow", fallback: "Window")
  /// loco:6ab62dc0503409dc3f09436a
  public static let menuZoom = KDriveLocalizable.tr("Localizable", "menuZoom", fallback: "Zoom")
  /// loco:699c562623c0dac10d09b054
  public static let moveCancelErrorTitle = KDriveLocalizable.tr("Localizable", "moveCancelErrorTitle", fallback: "Move canceled")
  /// loco:698b11f969e305d1ce01e062
  public static let moveDeletedFilesToRecycleBinSetting = KDriveLocalizable.tr("Localizable", "moveDeletedFilesToRecycleBinSetting", fallback: "Move deleted files to the computer’s recycle bin")
  /// loco:698b1273e77c157c0d065892
  public static let moveDeletedFilesToRecycleBinWarning = KDriveLocalizable.tr("Localizable", "moveDeletedFilesToRecycleBinWarning", fallback: "Some items may not be able to be moved.")
  /// loco:6989d5a219b60c091f06e662
  public static let myksuitePlusBannerDescription = KDriveLocalizable.tr("Localizable", "myksuitePlusBannerDescription", fallback: "More storage, more features with my kSuite+")
  /// loco:6992e9f20953b626df05ffc2
  public static let needHelpSetting = KDriveLocalizable.tr("Localizable", "needHelpSetting", fallback: "Need help?")
  /// loco:69ce15f8ac7c0ee6d7099c02
  public static let networkSettings = KDriveLocalizable.tr("Localizable", "networkSettings", fallback: "Network")
  /// loco:6992de465798e1839302bbc2
  public static let noAccountConnected = KDriveLocalizable.tr("Localizable", "noAccountConnected", fallback: "Add an account to get started")
  /// loco:6989f957dd64bb04d70f39a2
  public static let noResultsFound = KDriveLocalizable.tr("Localizable", "noResultsFound", fallback: "No results found")
  /// loco:698b10ad0c20e31c9c00a5c2
  public static let notificationsDisabledAlways = KDriveLocalizable.tr("Localizable", "notificationsDisabledAlways", fallback: "Always")
  /// loco:698b1086dc2a328c000cfd92
  public static let notificationsDisabledNever = KDriveLocalizable.tr("Localizable", "notificationsDisabledNever", fallback: "Never")
  /// loco:698b0181941b49c4f500aa15
  public static let notifyOnFileExcluded = KDriveLocalizable.tr("Localizable", "notifyOnFileExcluded", fallback: "Receive a notification when a file is excluded")
  /// loco:698b0aaddee0bf9fb206a694
  public static let notSyncedDrive = KDriveLocalizable.tr("Localizable", "notSyncedDrive", fallback: "Not synced")
  /// loco:698c5b3fa3cb0fe14205ddb5
  public static let onboardingAdvancedSettingsDriveCustomizeLocation = KDriveLocalizable.tr("Localizable", "onboardingAdvancedSettingsDriveCustomizeLocation", fallback: "Customize the location of your kDrive folder on your computer:")
  /// loco:698c5bda2351f47094030442
  public static let onboardingAdvancedSettingsDriveCustomizeLocationTip = KDriveLocalizable.tr("Localizable", "onboardingAdvancedSettingsDriveCustomizeLocationTip", fallback: "The chosen folder must be empty for sync to work correctly.")
  /// loco:698c5c378bdea123d60afff7
  public static let onboardingAdvancedSettingsDriveExclusionDescription = KDriveLocalizable.tr("Localizable", "onboardingAdvancedSettingsDriveExclusionDescription", fallback: "Select the folders to sync on this computer:")
  /// loco:698c5bf9735560170309a842
  public static let onboardingAdvancedSettingsDriveExclusionTitle = KDriveLocalizable.tr("Localizable", "onboardingAdvancedSettingsDriveExclusionTitle", fallback: "Synced folders")
  /// loco:698c62f8bde3b880ce05ea53
  public static let onboardingAdvancedSettingsDriveSelectionDescription = KDriveLocalizable.tr("Localizable", "onboardingAdvancedSettingsDriveSelectionDescription", fallback: "For each kDrive, you can choose where it is synced on your computer and which folders to sync.")
  /// loco:698c5f7af0e0abf8b4088952
  public static let onboardingAdvancedSettingsDriveSelectionExclusion = KDriveLocalizable.tr("Localizable", "onboardingAdvancedSettingsDriveSelectionExclusion", fallback: "Synced content:")
  /// loco:6a3a944b2fa9d008060aa502
  public static func onboardingAdvancedSettingsDriveSelectionExclusionMac(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "onboardingAdvancedSettingsDriveSelectionExclusionMac", String(describing: p1), fallback: "Synced content: %@")
  }
  /// loco:6a3a93d7f05303008e0ad1a2
  public static func onboardingAdvancedSettingsDriveSelectionLocationMac(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "onboardingAdvancedSettingsDriveSelectionLocationMac", String(describing: p1), fallback: "Location: %@")
  }
  /// loco:698c62a71f3f2e07fe07ca17
  public static let onboardingAdvancedSettingsDriveSelectionTitle = KDriveLocalizable.tr("Localizable", "onboardingAdvancedSettingsDriveSelectionTitle", fallback: "Configure your kDrives")
  /// loco:698c5ab9945b7c6d260d4c22
  public static let onBoardingAdvancedSettingsDriveTitle = KDriveLocalizable.tr("Localizable", "onBoardingAdvancedSettingsDriveTitle", fallback: "Configure sync for this kDrive")
  /// loco:698c4e054842cd371c0d94f2
  public static let onboardingAlreadySyncedDriveTooltip = KDriveLocalizable.tr("Localizable", "onboardingAlreadySyncedDriveTooltip", fallback: "This kDrive is already configured.\nGo to your settings to modify it.")
  /// loco:693050ed6a0836d25507da22
  public static let onboardingAuthorizationExtensionDescription = KDriveLocalizable.tr("Localizable", "onboardingAuthorizationExtensionDescription", fallback: "Authorize kDrive in macOS settings:")
  /// loco:6930509e14b396d6fc04b0f2
  public static let onboardingAuthorizationExtensionTitle = KDriveLocalizable.tr("Localizable", "onboardingAuthorizationExtensionTitle", fallback: "Activate kDrive on your Mac")
  /// loco:6930510648920a67910d1094
  public static let onboardingAuthorizationFullDiskDescription = KDriveLocalizable.tr("Localizable", "onboardingAuthorizationFullDiskDescription", fallback: "To complete the installation, you must authorize kDrive to access your:")
  /// loco:693050bab2a2c1990a0d2f04
  public static let onboardingAuthorizationFullDiskTitle = KDriveLocalizable.tr("Localizable", "onboardingAuthorizationFullDiskTitle", fallback: "Authorize access to files")
  /// We could not verify that the required permissions have been granted. Check them in macOS settings before continuing.
  public static let onboardingAuthorizationUnverifiedTooltip = KDriveLocalizable.tr("Localizable", "onboardingAuthorizationUnverifiedTooltip", fallback: "We could not verify that the required permissions have been granted. Check them in macOS settings before continuing.")
  /// loco:692406b0258f5599bf01d113
  public static let onboardingDriveSelectionNoDriveDescription = KDriveLocalizable.tr("Localizable", "onboardingDriveSelectionNoDriveDescription", fallback: "Get started for free with my kSuite,\nor choose a plan that suits your needs.")
  /// loco:692405adc5c224ad2a07ff62
  public static let onboardingDriveSelectionNoDriveTitle = KDriveLocalizable.tr("Localizable", "onboardingDriveSelectionNoDriveTitle", fallback: "You don’t have a kDrive yet.")
  /// loco:69242dd4299cf487060f2143
  public static let onboardingDriveSelectionSelectTitle = KDriveLocalizable.tr("Localizable", "onboardingDriveSelectionSelectTitle", fallback: "Choose the kDrives to sync on this computer:")
  /// loco:69271e987f61390c0e053442
  public static let onboardingDriveSelectionSyncInProgress = KDriveLocalizable.tr("Localizable", "onboardingDriveSelectionSyncInProgress", fallback: "Sync in progress")
  /// loco:691deaf47145f10ab4052cd2
  public static let onboardingDriveSelectionTitle = KDriveLocalizable.tr("Localizable", "onboardingDriveSelectionTitle", fallback: "Good to see you!")
  /// loco:698c5a5887eff04a98064d42
  public static let onboardingExclusionSummaryNone = KDriveLocalizable.tr("Localizable", "onboardingExclusionSummaryNone", fallback: "All kDrive folders")
  /// loco:698c5cfa7fb9b01ec80098c2
  public static let onboardingExclusionSummarySome = KDriveLocalizable.tr("Localizable", "onboardingExclusionSummarySome", fallback: "Custom selection")
  /// loco:68e6739c8af12c42e80027c5
  public static let onboardingLoginDescription = KDriveLocalizable.tr("Localizable", "onboardingLoginDescription", fallback: "The private, fast and secure cloud, hosted in Switzerland.\n\nSign in and keep your documents synced across all your devices.")
  /// loco:68e8fa543a683192560af9e2
  public static let onboardingLoginErrorDescription = KDriveLocalizable.tr("Localizable", "onboardingLoginErrorDescription", fallback: "An error occurred, please try again.")
  /// loco:68e8fa06c1b003290f0ccf42
  public static let onboardingLoginErrorTitle = KDriveLocalizable.tr("Localizable", "onboardingLoginErrorTitle", fallback: "Sign-in error")
  /// loco:691deb66e28b84c78e034353
  public static let onboardingLoginHintLoading = KDriveLocalizable.tr("Localizable", "onboardingLoginHintLoading", fallback: "Just a few more moments, and we’ll load your account…")
  /// loco:691deb477145f10ab4052cd4
  public static let onboardingLoginHintWebAuth = KDriveLocalizable.tr("Localizable", "onboardingLoginHintWebAuth", fallback: "Login from your browser…")
  /// loco:68e8fa27d09187683c0679b2
  public static let onboardingLoginTitle = KDriveLocalizable.tr("Localizable", "onboardingLoginTitle", fallback: "Welcome to kDrive")
  /// loco:6931a1769dc60cb1820f5fe3
  public static let onboardingSynchronizationAppReadyDescription = KDriveLocalizable.tr("Localizable", "onboardingSynchronizationAppReadyDescription", fallback: "Your files are ready to be synced\nsafely on your computer.")
  /// loco:6931a16c3498d5205b0380d3
  public static let onboardingSynchronizationAppReadyTitle = KDriveLocalizable.tr("Localizable", "onboardingSynchronizationAppReadyTitle", fallback: "All set!")
  /// loco:6931a1582ee1a869eb0303f4
  public static let onboardingSynchronizationInProgressDescription = KDriveLocalizable.tr("Localizable", "onboardingSynchronizationInProgressDescription", fallback: "We are finalizing the configuration of your kDrives.\n\nPlease wait a few moments.")
  /// loco:6931a14fa4031f6161097f42
  public static let onboardingSynchronizationInProgressTitle = KDriveLocalizable.tr("Localizable", "onboardingSynchronizationInProgressTitle", fallback: "Sync in progress…")
  /// loco:6a57951024f1cb7e550ab932
  public static let onboardingV4Faq = KDriveLocalizable.tr("Localizable", "onboardingV4Faq", fallback: "Explore the app")
  /// loco:6a6c5f087684bf313b0aed22
  public static let onboardingV4Subtitle = KDriveLocalizable.tr("Localizable", "onboardingV4Subtitle", fallback: "Keep track of your syncs more easily.")
  /// loco:6a5794493019354d4b087d62
  public static let onboardingV4Title = KDriveLocalizable.tr("Localizable", "onboardingV4Title", fallback: "Your new kDrive app is here!")
  /// loco:698b0ee1587496f4f5035cd2
  public static let openKDriveAtStartupSetting = KDriveLocalizable.tr("Localizable", "openKDriveAtStartupSetting", fallback: "Open kDrive when the computer starts")
  /// loco:6996f06bd9578b02ee0eb1b4
  public static let pathCopiedToClipboard = KDriveLocalizable.tr("Localizable", "pathCopiedToClipboard", fallback: "Path copied to clipboard")
  /// loco:698b2ef3d4aa9d35260e3484
  public static let proxyConnectionDescription = KDriveLocalizable.tr("Localizable", "proxyConnectionDescription", fallback: "Define how kDrive connects to the internet.")
  /// loco:698b3452210436b0e501a3a2
  public static let proxyHost = KDriveLocalizable.tr("Localizable", "proxyHost", fallback: "Server")
  /// loco:698b347b1d024ca9f20d69a2
  public static let proxyNeedAuth = KDriveLocalizable.tr("Localizable", "proxyNeedAuth", fallback: "Authentication required")
  /// loco:698b349f7ad01ee67e0d5f92
  public static let proxyPassword = KDriveLocalizable.tr("Localizable", "proxyPassword", fallback: "Password")
  /// loco:698b345c116156e70a073a42
  public static let proxyPort = KDriveLocalizable.tr("Localizable", "proxyPort", fallback: "Port")
  /// loco:698b2e7edcb5f5b87b0d29e2
  ///  * Title of the proxy settings section in advanced settings.
  public static let proxySettings = KDriveLocalizable.tr("Localizable", "proxySettings", fallback: "Proxy settings")
  /// loco:698b2ff2aa06201dc403c422
  public static let proxyType = KDriveLocalizable.tr("Localizable", "proxyType", fallback: "Proxy type")
  /// loco:698b2f2e89df53c9e4039b02
  public static let proxyTypeHTTP = KDriveLocalizable.tr("Localizable", "proxyTypeHTTP", fallback: "Manual configuration")
  /// loco:698b2f80dac62f80330a2412
  public static let proxyTypeNone = KDriveLocalizable.tr("Localizable", "proxyTypeNone", fallback: "None")
  /// loco:698b34ab7ad01ee67e0d5f94
  public static let proxyUser = KDriveLocalizable.tr("Localizable", "proxyUser", fallback: "Username")
  /// loco:698af22fb4f7b3f2640d1493
  public static let releaseChannelBeta = KDriveLocalizable.tr("Localizable", "releaseChannelBeta", fallback: "Beta")
  /// loco:698af24c3d21055870072b12
  public static let releaseChannelInternal = KDriveLocalizable.tr("Localizable", "releaseChannelInternal", fallback: "Internal")
  /// loco:69e9e6c1a3c665593e087513
  public static let releaseChannelTest = KDriveLocalizable.tr("Localizable", "releaseChannelTest", fallback: "Test")
  /// loco:69eb8137c1ea8e116a0ba282
  ///  * Search field placeholder in SearchSheetView.
  public static let searchPlaceholder = KDriveLocalizable.tr("Localizable", "searchPlaceholder", fallback: "Search…")
  /// loco:6ac604dd665bcc5b3402f332
  ///  * Tooltip shown on search results when the file is on this device but not downloaded (online-only) and sync is paused, so it will open in kDrive online.
  public static let searchResultOpenInBrowserSyncPausedTooltip = KDriveLocalizable.tr("Localizable", "searchResultOpenInBrowserSyncPausedTooltip", fallback: "Synchronization paused.\nThis file will open in kDrive online.")
  /// loco:69eb8290d3fa21c4fb096d82
  ///  * Tooltip shown on search results when file is not available locally and will open in browser.
  public static let searchResultOpenInBrowserTooltip = KDriveLocalizable.tr("Localizable", "searchResultOpenInBrowserTooltip", fallback: "This item is not available on this device. It will open in kDrive online.")
  /// loco:69eb8061e9130678990a5972
  ///  * Empty search state title in SearchSheetView before any query is entered.
  public static let searchYourFiles = KDriveLocalizable.tr("Localizable", "searchYourFiles", fallback: "Search your files")
  /// loco:698b06dd2a4fff6e66027c92
  public static let selectFoldersToSync = KDriveLocalizable.tr("Localizable", "selectFoldersToSync", fallback: "Select the folders to sync on this computer.")
  /// loco:698b07172a4fff6e66027c94
  public static let selectFoldersToSyncDescription = KDriveLocalizable.tr("Localizable", "selectFoldersToSyncDescription", fallback: "Unselected folders will not be downloaded to your device. They will remain available online and will not be deleted.")
  /// loco:69c580998e2c17f1840de762
  public static let selectFoldersToSyncDescriptionShort = KDriveLocalizable.tr("Localizable", "selectFoldersToSyncDescriptionShort", fallback: "Unselected folders will not be downloaded to your device. They will remain available online.")
  /// loco:698b02a302385f4ff103bd62
  public static let sendLastSessionOnly = KDriveLocalizable.tr("Localizable", "sendLastSessionOnly", fallback: "Send last session only")
  /// loco:698b2df25c57be025b0ecfd2
  public static let sentryDescription = KDriveLocalizable.tr("Localizable", "sentryDescription", fallback: "Sentry is a tool hosted and managed exclusively by Infomaniak to monitor the stability of the application in real time and automatically report any technical errors to our developers.\n\nThis data allows our team to quickly fix and optimize the application, resulting in a better user experience for you.")
  /// loco:68cd386502633dee14000352
  public static let sidebarItemAccounts = KDriveLocalizable.tr("Localizable", "sidebarItemAccounts", fallback: "Syncs")
  /// loco:68cd389fcc36238762040074
  public static let sidebarItemAdvanced = KDriveLocalizable.tr("Localizable", "sidebarItemAdvanced", fallback: "Advanced")
  /// loco:68cd3843fbf0b4c60d0c9c82
  public static let sidebarItemGeneral = KDriveLocalizable.tr("Localizable", "sidebarItemGeneral", fallback: "General")
  /// loco:68a70c92c32749426b06db02
  public static let sidebarItemKDriveTitle = KDriveLocalizable.tr("Localizable", "sidebarItemKDriveTitle", fallback: "kDrive folder")
  /// loco:69ccceaed2b63271de0326d3
  public static let statusBarOpenApp = KDriveLocalizable.tr("Localizable", "statusBarOpenApp", fallback: "Open kDrive")
  /// loco:69ccce749ecf25eb9005e002
  public static let statusBarQuitApp = KDriveLocalizable.tr("Localizable", "statusBarQuitApp", fallback: "Quit")
  /// loco:69ccce9808d1b71a410eab92
  public static let statusBarSettings = KDriveLocalizable.tr("Localizable", "statusBarSettings", fallback: "Settings")
  /// loco:697b37c632d0fb5b5d0b4db6
  public static let storageDeviceNameMac = KDriveLocalizable.tr("Localizable", "storageDeviceNameMac", fallback: "Macintosh")
  /// loco:69981716cfa89b9c940ef652
  public static let storageLoadingHint = KDriveLocalizable.tr("Localizable", "storageLoadingHint", fallback: "Loading space usage…")
  /// loco:697a077ee16575000806de62
  public static let storageMacFreeSpace = KDriveLocalizable.tr("Localizable", "storageMacFreeSpace", fallback: "Free space")
  /// loco:697a0768c39a2189f5022564
  public static let storageMacUsedByComputer = KDriveLocalizable.tr("Localizable", "storageMacUsedByComputer", fallback: "Other files")
  /// loco:697a07436d99d0c2c00449e2
  public static let storageMacUsedByKDrive = KDriveLocalizable.tr("Localizable", "storageMacUsedByKDrive", fallback: "kDrive files stored on your device")
  /// loco:69c67d8e7c0702965a003512
  public static let storageMissingDiskMacOSDescription = KDriveLocalizable.tr("Localizable", "storageMissingDiskMacOSDescription", fallback: "kDrive can’t access the volume\nMake sure it is connected,\nunlocked and accessible from your computer.")
  /// loco:69c67d717e089c303405cee2
  public static let storageMissingDiskMacOSTitle = KDriveLocalizable.tr("Localizable", "storageMissingDiskMacOSTitle", fallback: "The volume is not accessible")
  /// loco:6ad372caea3d77581a00dfc7
  public static let storageOnlineFree = KDriveLocalizable.tr("Localizable", "storageOnlineFree", fallback: "Available space on your subscription")
  /// loco:6ad372c478eb7e021a003dcc
  public static let storageOnlineUsed = KDriveLocalizable.tr("Localizable", "storageOnlineUsed", fallback: "kDrive files stored online")
  /// loco:697a2640c1c052cea305d2d6
  public static let storageSyncBlockMacDescription = KDriveLocalizable.tr("Localizable", "storageSyncBlockMacDescription", fallback: "Manage synchronized folders to free up space on your Mac.")
  /// loco:697a26183f570e1362040242
  public static let storageSyncBlockTitle = KDriveLocalizable.tr("Localizable", "storageSyncBlockTitle", fallback: "Sync")
  /// loco:6979e265a8419bb7510c8122
  public static func storageUsageLabel(_ p1: Any, _ p2: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "storageUsageLabel", String(describing: p1), String(describing: p2), fallback: "%@ of %@ used")
  }
  /// loco:698b0623154e735e8b0a2542
  public static let storedOnline = KDriveLocalizable.tr("Localizable", "storedOnline", fallback: "Stored online")
  /// loco:69943031092bf608bc0c4304
  public static let storedOnlineDescription = KDriveLocalizable.tr("Localizable", "storedOnlineDescription", fallback: "Your files remain in the cloud and do not use space on your computer.\nAn internet connection is required to access them.")
  /// loco:698b0d2d968b4ae2ca022542
  public static let syncedDrive = KDriveLocalizable.tr("Localizable", "syncedDrive", fallback: "Synced")
  /// loco:698b2ff6c504d956e009aad2
  public static let syncedFromComputer = KDriveLocalizable.tr("Localizable", "syncedFromComputer", fallback: "Synced from your computer")
  /// loco:698a08bdb6b870234906e103
  public static let syncedFromKDriveWeb = KDriveLocalizable.tr("Localizable", "syncedFromKDriveWeb", fallback: "Synced from kDrive web")
  /// loco:698a07efc9e9b6dcce04dc86
  public static let syncErrorTooltip = KDriveLocalizable.tr("Localizable", "syncErrorTooltip", fallback: "Sync error")
  /// loco:69c10660ef5c38ffd40aab52
  public static let syncFolderCustomLocation = KDriveLocalizable.tr("Localizable", "syncFolderCustomLocation", fallback: "Custom folder")
  /// loco:698c5b6872ce37700303dac2
  public static let syncFolderDefaultLocation = KDriveLocalizable.tr("Localizable", "syncFolderDefaultLocation", fallback: "Default folder")
  /// loco:6960b7decf8ffcd3950d2706
  public static let synchroInProgress = KDriveLocalizable.tr("Localizable", "synchroInProgress", fallback: "your files are syncing")
  /// loco:698b0a88dee0bf9fb206a692
  public static let synchronizationSettings = KDriveLocalizable.tr("Localizable", "synchronizationSettings", fallback: "Sync")
  /// loco:6960b7fd4e868a099e022dc5
  public static let synchroPaused = KDriveLocalizable.tr("Localizable", "synchroPaused", fallback: "synchronization is paused")
  /// loco:6960f0917cb01bc78104ed32
  public static let synchroStatusInProgressDescription = KDriveLocalizable.tr("Localizable", "synchroStatusInProgressDescription", fallback: "Your recent files are being updated.")
  /// loco:6960f01471cc26128d040b12
  public static let synchroStatusInProgressTitle = KDriveLocalizable.tr("Localizable", "synchroStatusInProgressTitle", fallback: "Sync in progress")
  /// loco:6960f77abfc1ab365409ead2
  public static let synchroStatusOfflineDescription = KDriveLocalizable.tr("Localizable", "synchroStatusOfflineDescription", fallback: "Your downloaded files will remain accessible.\nSyncing will resume automatically as soon as you reconnect.")
  /// loco:6960f75e46598388a60c3022
  public static let synchroStatusOfflineTitle = KDriveLocalizable.tr("Localizable", "synchroStatusOfflineTitle", fallback: "Offline")
  /// loco:6960f0d67c633959570799d2
  public static let synchroStatusPausedDescription = KDriveLocalizable.tr("Localizable", "synchroStatusPausedDescription", fallback: "Sync has been temporarily stopped.")
  /// loco:6960f0b8ef5d3700b0018933
  public static let synchroStatusPausedTitle = KDriveLocalizable.tr("Localizable", "synchroStatusPausedTitle", fallback: "Synchronization on pause")
  /// loco:6960efeed6dfdcb3af05e2d2
  public static let synchroStatusUpToDateDescription = KDriveLocalizable.tr("Localizable", "synchroStatusUpToDateDescription", fallback: "Your files are accessible and synced.")
  /// loco:6960ef1d538ef75e5a0ad3e2
  public static let synchroStatusUpToDateTitle = KDriveLocalizable.tr("Localizable", "synchroStatusUpToDateTitle", fallback: "No activity in progress")
  /// loco:6960b7a6cf8ffcd3950d2704
  public static let synchroUpToDate = KDriveLocalizable.tr("Localizable", "synchroUpToDate", fallback: "your files are up to date")
  /// loco:698a085329fb169f6605ac62
  public static let syncInProgressTooltip = KDriveLocalizable.tr("Localizable", "syncInProgressTooltip", fallback: "Sync")
  /// loco:698b0555781f2782a70727c2
  public static let syncModeApplying = KDriveLocalizable.tr("Localizable", "syncModeApplying", fallback: "Your new sync mode is being applied…")
  /// loco:698b1593acd7caac53091c62
  public static let syncRules = KDriveLocalizable.tr("Localizable", "syncRules", fallback: "Sync rules")
  /// loco:69cb7b4436165087ff055e92
  public static let syncShortStatusError = KDriveLocalizable.tr("Localizable", "syncShortStatusError", fallback: "An error occurred")
  /// loco:69ca840f10c2c8213703f4f2
  public static let syncShortStatusIdle = KDriveLocalizable.tr("Localizable", "syncShortStatusIdle", fallback: "Last sync was successful")
  /// loco:69ca84317f5583d81f03c7f2
  public static let syncShortStatusPaused = KDriveLocalizable.tr("Localizable", "syncShortStatusPaused", fallback: "Sync is paused")
  /// loco:69ca84494136086fe60cebf2
  public static let syncShortStatusRunning = KDriveLocalizable.tr("Localizable", "syncShortStatusRunning", fallback: "Sync is running")
  /// loco:698a08137065b2ad54014e72
  public static let syncSuccessTooltip = KDriveLocalizable.tr("Localizable", "syncSuccessTooltip", fallback: "Synced")
  /// loco:699db0830c3ab713a500b433
  public static let systemErrorFileOrDirectoryCorruptedDescription = KDriveLocalizable.tr("Localizable", "systemErrorFileOrDirectoryCorruptedDescription", fallback: "A file or folder in your sync folder appears to be corrupted.\nSync has been paused. Please check your files and try again.")
  /// loco:699db071d52f7cbccc0b3b53
  public static let systemErrorFileOrDirectoryCorruptedTitle = KDriveLocalizable.tr("Localizable", "systemErrorFileOrDirectoryCorruptedTitle", fallback: "Corrupted file detected")
  /// loco:68a70be4b749277aa1081dc2
  public static let tabTitleActivities = KDriveLocalizable.tr("Localizable", "tabTitleActivities", fallback: "Activity")
  /// loco:68a705225b0066f86e001d52
  public static let tabTitleHome = KDriveLocalizable.tr("Localizable", "tabTitleHome", fallback: "Home")
  /// loco:68a70c659c53feed83039c42
  public static let tabTitleStorage = KDriveLocalizable.tr("Localizable", "tabTitleStorage", fallback: "Storage")
  /// loco:69aae4283f8ce335cf0e1842
  public static let titleConflictIndividualResolution = KDriveLocalizable.tr("Localizable", "titleConflictIndividualResolution", fallback: "Individual handling")
  /// loco:6a2a67aa51ff4812670b0532
  public static let titleManageSynchronization = KDriveLocalizable.tr("Localizable", "titleManageSynchronization", fallback: "Manage synchronization")
  /// loco:69eb7b41376492d2de0d0242
  ///  * Empty search state subtitle when no result matches the user query in SearchSheetView.
  public static let tryDifferentSearchTerm = KDriveLocalizable.tr("Localizable", "tryDifferentSearchTerm", fallback: "Try a different search term")
  /// loco:69eb809ce1364c763a050862
  ///  * Empty search state subtitle in SearchSheetView before the user enters a query.
  public static let typeToStartSearching = KDriveLocalizable.tr("Localizable", "typeToStartSearching", fallback: "Type to start searching")
  /// loco:6981e8f0b024a7b4e00f7262
  public static let unavailableContentNoActivityDescription = KDriveLocalizable.tr("Localizable", "unavailableContentNoActivityDescription", fallback: "Your files are accessible and synced.")
  /// loco:6981e8f0f994e5f7bc040692
  public static let unavailableContentNoActivityTitle = KDriveLocalizable.tr("Localizable", "unavailableContentNoActivityTitle", fallback: "No recent activity")
  /// loco:698c7819acb0e0a2a0061c62
  public static let unexpectedErrorTeachingTipContent = KDriveLocalizable.tr("Localizable", "unexpectedErrorTeachingTipContent", fallback: "Please try again in a few moments.\nIf the problem persists, please contact support.")
  /// loco:698c7802bc26955c81077d42
  public static let unexpectedErrorTeachingTipTitle = KDriveLocalizable.tr("Localizable", "unexpectedErrorTeachingTipTitle", fallback: "An unexpected error occurred")
  /// loco:698b112a6dcfa5bb030c2f32
  public static let untilTomorrow = KDriveLocalizable.tr("Localizable", "untilTomorrow", fallback: "Until tomorrow")
  /// loco:698af3afefd229ca780c59e2
  public static func updateAvailable(_ p1: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "updateAvailable", String(describing: p1), fallback: "kDrive %@ available")
  }
  /// loco:6a017a9746a40dd2910b7424
  public static let updateDialogDescription = KDriveLocalizable.tr("Localizable", "updateDialogDescription", fallback: "Installation takes less than a minute.\nYour synchronization will resume automatically at the end.")
  /// loco:6a017a9746a40dd2910b7428
  public static let updateDialogIgnoreVersion = KDriveLocalizable.tr("Localizable", "updateDialogIgnoreVersion", fallback: "Ignore this version")
  /// loco:6a017a9746a40dd2910b7427
  public static let updateDialogInstallNow = KDriveLocalizable.tr("Localizable", "updateDialogInstallNow", fallback: "Install now")
  /// loco:6a017a9746a40dd2910b7426
  public static let updateDialogRemindLater = KDriveLocalizable.tr("Localizable", "updateDialogRemindLater", fallback: "Remind me later")
  /// loco:6a017a9746a40dd2910b7425
  public static let updateDialogSeeWhatsNew = KDriveLocalizable.tr("Localizable", "updateDialogSeeWhatsNew", fallback: "See what’s new")
  /// loco:6a017a9746a40dd2910b7423
  public static func updateDialogSubtitle(_ p1: Any, _ p2: Any) -> String {
    return KDriveLocalizable.tr("Localizable", "updateDialogSubtitle", String(describing: p1), String(describing: p2), fallback: "Version %@ · You are using %@")
  }
  /// loco:6a017a9746a40dd2910b7422
  public static let updateDialogTitle = KDriveLocalizable.tr("Localizable", "updateDialogTitle", fallback: "Update available")
  /// loco:69d904f84d8c60bd1f0c9342
  public static let updateRequiredDescription = KDriveLocalizable.tr("Localizable", "updateRequiredDescription", fallback: "A new version of kDrive is required to continue.\nPlease update the application to access your files and resume synchronization.")
  /// loco:69d903e2d570d224db097582
  public static let updateRequiredTitle = KDriveLocalizable.tr("Localizable", "updateRequiredTitle", fallback: "Update required")
  /// loco:698aec0b7bde6b6260001c02
  public static let updateSettings = KDriveLocalizable.tr("Localizable", "updateSettings", fallback: "Update")
  /// loco:6a031b29945d3f97240ff954
  public static let userExclusionAppListHeaderDescription = KDriveLocalizable.tr("Localizable", "userExclusionAppListHeaderDescription", fallback: "Exclude certain apps from synchronization.")
  /// loco:698b579544510089bf0fecf2
  public static let userExclusionFileListDescription = KDriveLocalizable.tr("Localizable", "userExclusionFileListDescription", fallback: "Add files to exclude from sync.")
  /// loco:698b57bdb14da22c560da082
  public static let userExclusionFileListHeader = KDriveLocalizable.tr("Localizable", "userExclusionFileListHeader", fallback: "Custom exclusion rules")
  /// loco:6a031a88cfe46dc82b0c8162
  public static let userExclusionFileListHeaderDescription = KDriveLocalizable.tr("Localizable", "userExclusionFileListHeaderDescription", fallback: "Exclude certain file types from synchronization.")
  /// loco:698b1713c1e8210103081e12
  public static let viewSourceCode = KDriveLocalizable.tr("Localizable", "viewSourceCode", fallback: "View source code")
}
// swiftlint:enable explicit_type_interface function_parameter_count identifier_name line_length
// swiftlint:enable nesting type_body_length type_name vertical_whitespace_opening_braces

// MARK: - Implementation Details

extension KDriveLocalizable {
  private static func tr(_ table: String, _ key: String, _ args: CVarArg..., fallback value: String) -> String {
    let format = BundleToken.bundle.localizedString(forKey: key, value: value, table: table)
    return String(format: format, locale: Locale.current, arguments: args)
  }
}

// swiftlint:disable convenience_type
private final class BundleToken {
  static let bundle: Bundle = {
    #if SWIFT_PACKAGE
    return Bundle.module
    #else
    return Bundle(for: BundleToken.self)
    #endif
  }()
}
// swiftlint:enable convenience_type
