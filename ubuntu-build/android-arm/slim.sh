#!/bin/bash
# slim.sh ROOT : remove the system apps that have no use in this guest from an unpacked system image (v16).
# Kept on purpose: phone + telecom (the framework and System UI look them up), the contacts and download
# providers, KeyChain, CompanionDeviceManager, the package installer and the AOSP launcher (it draws Recents).
set -e
cd "$1/system"
rm -rf app/{Bluetooth,BluetoothMidiService,EasterEgg,LiveWallpapersPicker,NfcNci,PrintSpooler,SimAppDialog} \
  app/{SecureElement,PrintRecommendationService,CameraExtensionsProxy,BasicDreams,WallpaperBackup,BookmarkProvider,CtsShimPrebuilt} \
  priv-app/{Traceur,ManagedProvisioning,StatementService,CalendarProvider,BuiltInPrintService,BackupRestoreConfirmation} \
  priv-app/{DynamicSystemInstallationService,MmsService,LocalTransport,SharedStorageBackup,CtsShimPrivPrebuilt} \
  product/app/{Camera2,Calendar,QuickSearchBox,PhotoTable,Browser2} product/priv-app/{Contacts,OneTimeInitializer} \
  system_ext/app/WAPPushManager system_ext/priv-app/Provision
