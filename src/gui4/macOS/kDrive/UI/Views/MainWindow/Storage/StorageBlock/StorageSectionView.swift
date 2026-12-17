/*
 Infomaniak kDrive - Desktop
 Copyright (C) 2023-2026 Infomaniak Network SA

 This program is free software: you can redistribute it and/or modify
 it under the terms of the GNU General Public License as published by
 the Free Software Foundation, either version 3 of the License, or
 (at your option) any later version.

 This program is distributed in the hope that it will be useful,
 but WITHOUT ANY WARRANTY; without even the implied warranty of
 MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
 GNU General Public License for more details.

 You should have received a copy of the GNU General Public License
 along with this program.  If not, see <http://www.gnu.org/licenses/>.
 */

import InfomaniakDI
import kDriveCore
import kDriveCoreUI
import kDriveResources
import SwiftUI

struct StorageSectionView: View {
    enum StorageData: Sendable {
        case loading
        case data(usedBytes: Int64, availableBytes: Int64)
    }

    let title: String
    let storageData: StorageData
    let items: [StorageItem]
    let isLocalStorage: Bool

    var drive: UIDrive?
    var showStorageButtonLabel = false
    var showVolumeNotFound = false
    /// Called when the user taps the retry button of the volume-not-found state, `nil` hides the button.
    var onRetry: (@Sendable () -> Void)?

    private func byteCountFormat() -> ByteCountFormatStyle.Style {
        return isLocalStorage ? .file : .memory
    }

    private var retryAction: IKContentUnavailableView.Action? {
        guard let onRetry else { return nil }
        // Trailing closure instead of passing `onRetry` directly: avoids a spurious Sendable
        // conversion warning when the struct's MainActor isolation is inferred from View.
        return IKContentUnavailableView.Action(title: KDriveLocalizable.buttonRetry) { onRetry() }
    }

    private var logo: Image? {
        switch drive?.currentPlan {
        case .kDriveStandAlone:
            return KDriveResources.kdriveStandAloneLogo.swiftUIImage
        case .myKSuite:
            return KDriveResources.myKsuiteLogo.swiftUIImage
        case .myKSuitePlus:
            return KDriveResources.myKsuitePlusLogo.swiftUIImage
        case .kSuitePro:
            return KDriveResources.ksuiteProLogo.swiftUIImage
        case .none:
            return nil
        }
    }

    var body: some View {
        IKSection {
            VStack {
                HStack {
                    Text(title)
                        .bold()
                        .frame(alignment: .leading)

                    if !isLocalStorage, let logo {
                        logo
                            .resizable()
                            .scaledToFit()
                            .accessibilityLabel(Text(drive?.packDisplayName ?? ""))
                            .frame(height: AppIconSize.iconSize20.height, alignment: .leading)
                    }

                    Spacer()

                    if !showVolumeNotFound {
                        switch storageData {
                        case .loading:
                            ProgressView()
                                .progressViewStyle(.circular)
                                .controlSize(.small)
                        case .data(let usedBytes, let availableBytes):
                            if !showVolumeNotFound && (!showStorageButtonLabel || isLocalStorage) {
                                Text(KDriveLocalizable.storageUsageLabel(
                                    usedBytes.formatted(ByteCountFormatStyle.byteCount(style: byteCountFormat())),
                                    availableBytes.formatted(ByteCountFormatStyle.byteCount(style: byteCountFormat()))
                                ))
                                .foregroundStyle(.secondary)
                            }
                        }
                    }

                    if !isLocalStorage, let drive, drive.isAdmin {
                        Button {
                            @InjectService var nodeURLGenerator: NodeURLGenerator
                            let url = nodeURLGenerator.upsellURL(forDriveId: drive.driveId, offer: drive.upsellOffer)
                            NSWorkspace.shared.open(url)
                        } label: {
                            HStack {
                                if showStorageButtonLabel {
                                    Text(KDriveLocalizable.buttonUpgradeSubscription)
                                        .foregroundStyle(ColorToken.Action.primary.asColor)
                                }

                                KDriveResources.cartAdd.swiftUIImage
                                    .foregroundStyle(ColorToken.Action.primary.asColor)
                            }
                        }
                        .buttonStyle(.borderless)
                        .help(KDriveLocalizable.buttonUpgradeSubscription)
                        .accessibilityLabel(Text(KDriveLocalizable.buttonUpgradeSubscription))
                    }
                }

                if showVolumeNotFound {
                    IKContentUnavailableView(
                        image: KDriveResources.volumeStrokeDots.swiftUIImage,
                        imageMaxWidth: 100,
                        title: KDriveLocalizable.storageMissingDiskMacOSTitle,
                        subtitle: KDriveLocalizable.storageMissingDiskMacOSDescription,
                        action: retryAction
                    )
                    .frame(maxWidth: .infinity)
                } else {
                    StorageBarView(items: items, byteCountFormatStyle: byteCountFormat())

                    ForEach(items) { item in
                        StorageItemCell(item: item, byteCountFormatStyle: byteCountFormat())
                    }
                }
            }
        }
    }
}

#Preview("Local storage") {
    IKForm {
        StorageSectionView(
            title: "Mac",
            storageData: .data(usedBytes: 63_000_000_000, availableBytes: 250_000_000_000),
            items: [
                StorageItem(title: "First Storage Item", color: .blue, usedBytes: 13_000_000_000),
                StorageItem(title: "Second Storage Item", color: .purple, usedBytes: 50_000_000_000)
            ],
            isLocalStorage: true
        )
    }
}

#Preview("Local storage, missing disk") {
    IKForm {
        StorageSectionView(
            title: "Mac",
            storageData: .data(usedBytes: 63_000_000_000, availableBytes: 250_000_000_000),
            items: [
                StorageItem(title: "First Storage Item", color: .blue, usedBytes: 13_000_000_000),
                StorageItem(title: "Second Storage Item", color: .purple, usedBytes: 50_000_000_000)
            ],
            isLocalStorage: true,
            showVolumeNotFound: true
        ) {}
    }
}

#Preview("Remote storage") {
    IKForm {
        StorageSectionView(
            title: "My subscription",
            storageData: .data(usedBytes: 55_000_000_000, availableBytes: 6_597_069_766_656),
            items: [
                StorageItem(title: "First Storage Item", color: .blue, usedBytes: 13_000_000_000),
                StorageItem(title: "Second Storage Item", color: .purple, usedBytes: 22_000_000_000)
            ],
            isLocalStorage: false,
            drive: UIDrive(
                dbId: 1,
                driveId: 1,
                name: "My kDrive",
                isAdmin: true,
                hexColor: nil,
                upsellOffer: UpsellOffer(plan: .myKSuitePlus, url: URLConstants.myKSuiteUpgrade),
                currentPlan: .myKSuitePlus
            )
        )
    }
}

#Preview("Remote storage full") {
    IKForm {
        StorageSectionView(
            title: "My subscription",
            storageData: .data(usedBytes: 6_600_000_000_000, availableBytes: 6_597_069_766_656),
            items: [
                StorageItem(title: "First Storage Item", color: .blue, usedBytes: 13_000_000_000),
                StorageItem(title: "Second Storage Item", color: .purple, usedBytes: 22_000_000_000)
            ],
            isLocalStorage: false,
            drive: UIDrive(
                dbId: 1,
                driveId: 1,
                name: "My kDrive",
                isAdmin: true,
                hexColor: nil,
                upsellOffer: UpsellOffer(plan: .myKSuitePlus, url: URLConstants.myKSuiteUpgrade),
                currentPlan: .myKSuite
            ),
            showStorageButtonLabel: true
        )
    }
}
