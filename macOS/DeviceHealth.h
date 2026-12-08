#pragma once

#include <cstdint>
#include <vector>

// A value that may not have been read.
template <typename T>
struct Maybe {
  bool known = false;
  T value{};
};

// The Mac's protection settings, read as the signed-in user from a fixed list of sources (PM-5705). Each read
// mirrors one osquery table, without osquery: nothing is spawned and nothing asks for permission. A field is left
// unknown when its source could not be read.
struct DeviceHealthSettings {
  // FileVault on the startup data volume (osquery `disk_encryption`, DiskManagement's DMAPFS).
  Maybe<bool> fileVault;
  // Application Firewall global state: 0 off, 1 on, 2 block all incoming (osquery `alf`).
  Maybe<int> firewallGlobalState;
  // Gatekeeper assessments are on (what `spctl --status` reports).
  Maybe<bool> gatekeeper;
  // csr-active-config; 0 when System Integrity Protection is fully on (osquery `sip_config`).
  Maybe<uint32_t> systemIntegrityProtectionConfig;
  // Seconds after the screen saver starts or the display sleeps before a password is needed; -1 when none is
  // (osquery `screenlock`).
  Maybe<long long> screenLockGracePeriod;
  // com.apple.screensaver idleTime for this host, in seconds; 0 is never.
  Maybe<long long> screenSaverIdleTime;
  // Display sleep for each power source, in minutes; 0 is never.
  Maybe<std::vector<long long>> displaySleepMinutes;
  // com.apple.SoftwareUpdate, MDM-managed values included.
  Maybe<bool> automaticDownload;
  Maybe<bool> automaticallyInstallMacOSUpdates;
  Maybe<bool> criticalUpdateInstall;
  Maybe<bool> configDataInstall;
};

// Blocks for as long as the reads take; call it off the JavaScript thread.
DeviceHealthSettings ReadDeviceHealthSettings();
