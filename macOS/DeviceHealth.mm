// The Mac's protection settings for the Obsidian desktop app's device checks (PM-5705).
//
// Rules for every read here: run as the signed-in user, read only, never spawn a process or a shell, never ask
// for permission, and read only the fixed sources below. Each read mirrors the osquery table named beside it, so
// the results agree with Fleet's macOS baseline. A read that fails, throws or finds nothing is left unknown.
//
// This file builds without ARC (binding.gyp gives -fobjc-arc to C sources only), so ownership is manual.

#import "DeviceHealth.h"

#import <CoreFoundation/CoreFoundation.h>
#import <DiskArbitration/DiskArbitration.h>
#import <Foundation/Foundation.h>

#include <climits>
#include <cstring>
#include <dlfcn.h>
#include <sys/mount.h>

extern "C" int csr_get_active_config(uint32_t *config);

namespace {

// Loads a system framework's code once and keeps it: Objective-C classes can't be unloaded safely.
CFBundleRef LoadFramework(CFStringRef path) {
  CFURLRef url = CFURLCreateWithFileSystemPath(kCFAllocatorDefault, path, kCFURLPOSIXPathStyle, true);
  if (url == nullptr) {
    return nullptr;
  }
  CFBundleRef bundle = CFBundleCreate(kCFAllocatorDefault, url);
  CFRelease(url);
  if (bundle == nullptr) {
    return nullptr;
  }
  if (!CFBundleLoadExecutable(bundle)) {
    CFRelease(bundle);
    return nullptr;
  }
  return bundle;
}

Maybe<bool> BoolFrom(CFPropertyListRef value) {
  Maybe<bool> result;
  if (value == nullptr) {
    return result;
  }
  if (CFGetTypeID(value) == CFBooleanGetTypeID()) {
    result.known = true;
    result.value = CFBooleanGetValue((CFBooleanRef)value);
  } else if (CFGetTypeID(value) == CFNumberGetTypeID()) {
    long long number = 0;
    if (CFNumberGetValue((CFNumberRef)value, kCFNumberLongLongType, &number)) {
      result.known = true;
      result.value = number != 0;
    }
  }
  return result;
}

Maybe<long long> NumberFrom(CFPropertyListRef value) {
  Maybe<long long> result;
  if (value != nullptr && CFGetTypeID(value) == CFNumberGetTypeID()) {
    result.known = CFNumberGetValue((CFNumberRef)value, kCFNumberLongLongType, &result.value);
  }
  return result;
}

// osquery `disk_encryption` (filevault_status), on the volume that holds the user's data: the startup data
// volume where the system and data are split (macOS 10.15 and later), otherwise the startup volume.
Maybe<bool> ReadFileVault() {
  Maybe<bool> result;
  static CFBundleRef diskManagement =
      LoadFramework(CFSTR("/System/Library/PrivateFrameworks/DiskManagement.framework"));
  if (diskManagement == nullptr) {
    return result;
  }

  struct statfs volume;
  const char *dataVolume = "/System/Volumes/Data";
  if (statfs(dataVolume, &volume) != 0 || strcmp(volume.f_mntonname, dataVolume) != 0) {
    if (statfs("/", &volume) != 0) {
      return result;
    }
  }
  if (strncmp(volume.f_mntfromname, "/dev/", 5) != 0) {
    return result;
  }

  Class managerClass = NSClassFromString(@"DMManager");
  Class apfsClass = NSClassFromString(@"DMAPFS");
  SEL sharedManager = @selector(sharedManager);
  SEL initWithManager = @selector(initWithManager:);
  SEL isFileVaultEnabled = @selector(isFileVaultEnabled:enabled:);
  if (managerClass == nil || apfsClass == nil || ![managerClass respondsToSelector:sharedManager] ||
      ![apfsClass instancesRespondToSelector:initWithManager] ||
      ![apfsClass instancesRespondToSelector:isFileVaultEnabled]) {
    return result;
  }

  DASessionRef session = DASessionCreate(kCFAllocatorDefault);
  if (session == nullptr) {
    return result;
  }
  DADiskRef disk = DADiskCreateFromBSDName(kCFAllocatorDefault, session, volume.f_mntfromname + 5);
  if (disk == nullptr) {
    CFRelease(session);
    return result;
  }

  id manager = [managerClass performSelector:sharedManager];
  id apfs = manager == nil ? nil : [[apfsClass alloc] performSelector:initWithManager withObject:manager];
  if (apfs != nil) {
    char isEnabled = 0;
    int (*call)(id, SEL, DADiskRef, char *) =
        (int (*)(id, SEL, DADiskRef, char *))[apfs methodForSelector:isFileVaultEnabled];
    if (call(apfs, isFileVaultEnabled, disk, &isEnabled) == 0) {
      result.known = true;
      result.value = isEnabled != 0;
    }
    [apfs release];
  }

  CFRelease(disk);
  CFRelease(session);
  return result;
}

int FirewallStateFromProfiler(NSString *state) {
  if ([state isEqualToString:@"spfirewall_globalstate_allow_all"]) {
    return 0;
  }
  if ([state isEqualToString:@"spfirewall_globalstate_limit_connections"]) {
    return 1;
  }
  if ([state isEqualToString:@"spfirewall_globalstate_block_all"]) {
    return 2;
  }
  return -1;
}

// osquery `alf` (global_state). Until macOS 15 it is in com.apple.alf.plist; from macOS 15 that file is gone and
// System Information's firewall report holds it, read in process through SPSupport as osquery does.
Maybe<int> ReadFirewall() {
  Maybe<int> result;
  if ([[NSProcessInfo processInfo] operatingSystemVersion].majorVersion < 15) {
    NSDictionary *alf = [NSDictionary dictionaryWithContentsOfFile:@"/Library/Preferences/com.apple.alf.plist"];
    Maybe<long long> state = NumberFrom((CFPropertyListRef)[alf objectForKey:@"globalstate"]);
    if (state.known && state.value >= 0 && state.value <= 2) {
      result.known = true;
      result.value = (int)state.value;
    }
    return result;
  }

  static CFBundleRef spSupport = LoadFramework(CFSTR("/System/Library/PrivateFrameworks/SPSupport.framework"));
  Class documentClass = NSClassFromString(@"SPDocument");
  SEL reportForDataType = @selector(reportForDataType:);
  if (spSupport == nullptr || documentClass == nil || ![documentClass instancesRespondToSelector:reportForDataType]) {
    return result;
  }
  id document = [[documentClass alloc] init];
  if (document == nil) {
    return result;
  }
  NSDictionary *report = [document performSelector:reportForDataType withObject:@"SPFirewallDataType"];
  if ([report isKindOfClass:[NSDictionary class]]) {
    NSArray *items = [report objectForKey:@"_items"];
    NSDictionary *settings = [items isKindOfClass:[NSArray class]] ? [items lastObject] : nil;
    NSString *state = [settings isKindOfClass:[NSDictionary class]] ? [settings objectForKey:@"spfirewall_globalstate"]
                                                                     : nil;
    int value = [state isKindOfClass:[NSString class]] ? FirewallStateFromProfiler(state) : -1;
    if (value >= 0) {
      result.known = true;
      result.value = value;
    }
  }
  [document release];
  return result;
}

// What `spctl --status` reports: Gatekeeper's assessments are on. SecAssessmentControl is exported by the
// Security framework but has no header in the SDK, so it is looked up when called: a macOS without it leaves
// Gatekeeper unknown instead of stopping this module from loading.
Maybe<bool> ReadGatekeeper() {
  Maybe<bool> result;
  typedef Boolean (*AssessmentControl)(CFStringRef, void *, CFErrorRef *);
  AssessmentControl control = (AssessmentControl)dlsym(RTLD_DEFAULT, "SecAssessmentControl");
  if (control == nullptr) {
    return result;
  }
  CFBooleanRef status = nullptr;
  CFErrorRef error = nullptr;
  if (control(CFSTR("ui-status"), &status, &error) && status != nullptr) {
    result.known = true;
    result.value = CFBooleanGetValue(status);
  }
  if (error != nullptr) {
    CFRelease(error);
  }
  return result;
}

// osquery `sip_config`: the active configuration, 0 when nothing is relaxed.
Maybe<uint32_t> ReadSystemIntegrityProtection() {
  Maybe<uint32_t> result;
  uint32_t config = 0;
  if (csr_get_active_config(&config) == 0) {
    result.known = true;
    result.value = config;
  }
  return result;
}

// osquery `screenlock` (grace_period), from MobileKeyBag as osquery reads it. -1 when no password is needed.
Maybe<long long> ReadScreenLockGracePeriod() {
  Maybe<long long> result;
  static CFBundleRef mobileKeyBag =
      LoadFramework(CFSTR("/System/Library/PrivateFrameworks/MobileKeyBag.framework"));
  if (mobileKeyBag == nullptr) {
    return result;
  }
  typedef NSDictionary *(*GetGracePeriod)(NSDictionary *);
  GetGracePeriod getGracePeriod =
      (GetGracePeriod)CFBundleGetFunctionPointerForName(mobileKeyBag, CFSTR("MKBDeviceGetGracePeriod"));
  if (getGracePeriod == nullptr) {
    return result;
  }
  NSDictionary *gracePeriod = getGracePeriod(@{});
  if (![gracePeriod isKindOfClass:[NSDictionary class]]) {
    return result;
  }
  NSNumber *seconds = [gracePeriod objectForKey:@"GracePeriod"];
  if ([seconds isKindOfClass:[NSNumber class]]) {
    result.known = true;
    result.value = [seconds integerValue] == INT_MAX ? -1 : [seconds longLongValue];
  }
  return result;
}

// osquery `preferences` / `managed_policies` for com.apple.screensaver idleTime: a value an MDM profile forces,
// otherwise the user's own for this Mac (the screen saver keeps it per host).
Maybe<long long> ReadScreenSaverIdleTime() {
  CFStringRef key = CFSTR("idleTime");
  CFStringRef domain = CFSTR("com.apple.screensaver");
  CFPropertyListRef value = CFPreferencesAppValueIsForced(key, domain)
                                ? CFPreferencesCopyAppValue(key, domain)
                                : CFPreferencesCopyValue(key, domain, kCFPreferencesCurrentUser,
                                                         kCFPreferencesCurrentHost);
  Maybe<long long> result = NumberFrom(value);
  if (value != nullptr) {
    CFRelease(value);
  }
  return result;
}

// The display sleep timer of each power source, as `pmset -g` shows it, from IOKit's power management.
Maybe<std::vector<long long>> ReadDisplaySleepMinutes() {
  Maybe<std::vector<long long>> result;
  typedef CFDictionaryRef (*CopyActivePMPreferences)(void);
  CopyActivePMPreferences copyPreferences =
      (CopyActivePMPreferences)dlsym(RTLD_DEFAULT, "IOPMCopyActivePMPreferences");
  if (copyPreferences == nullptr) {
    return result;
  }
  CFDictionaryRef preferences = copyPreferences();
  if (preferences == nullptr) {
    return result;
  }
  if (CFGetTypeID(preferences) == CFDictionaryGetTypeID()) {
    NSDictionary *sources = (NSDictionary *)preferences;
    for (id source in sources) {
      NSDictionary *settings = [sources objectForKey:source];
      if (![settings isKindOfClass:[NSDictionary class]]) {
        continue;
      }
      Maybe<long long> minutes = NumberFrom((CFPropertyListRef)[settings objectForKey:@"Display Sleep Timer"]);
      if (minutes.known) {
        result.value.push_back(minutes.value);
      }
    }
    result.known = !result.value.empty();
  }
  CFRelease(preferences);
  return result;
}

// osquery `managed_policies` and `preferences` for com.apple.SoftwareUpdate. CFPreferences answers an
// MDM-forced value first, then the Mac's own setting in /Library/Preferences.
Maybe<bool> ReadSoftwareUpdate(CFStringRef key) {
  CFPropertyListRef value = CFPreferencesCopyAppValue(key, CFSTR("com.apple.SoftwareUpdate"));
  Maybe<bool> result = BoolFrom(value);
  if (value != nullptr) {
    CFRelease(value);
  }
  return result;
}

// One read never stops the others: an exception from a private framework leaves that setting unknown.
template <typename T>
Maybe<T> Guarded(Maybe<T> (*read)()) {
  @try {
    @autoreleasepool {
      return read();
    }
  } @catch (NSException *exception) {
    return Maybe<T>();
  }
}

Maybe<bool> ReadAutomaticDownload() { return ReadSoftwareUpdate(CFSTR("AutomaticDownload")); }
Maybe<bool> ReadAutomaticallyInstallMacOSUpdates() {
  return ReadSoftwareUpdate(CFSTR("AutomaticallyInstallMacOSUpdates"));
}
Maybe<bool> ReadCriticalUpdateInstall() { return ReadSoftwareUpdate(CFSTR("CriticalUpdateInstall")); }
Maybe<bool> ReadConfigDataInstall() { return ReadSoftwareUpdate(CFSTR("ConfigDataInstall")); }

}  // namespace

DeviceHealthSettings ReadDeviceHealthSettings() {
  DeviceHealthSettings settings;
  settings.fileVault = Guarded(ReadFileVault);
  settings.firewallGlobalState = Guarded(ReadFirewall);
  settings.gatekeeper = Guarded(ReadGatekeeper);
  settings.systemIntegrityProtectionConfig = Guarded(ReadSystemIntegrityProtection);
  settings.screenLockGracePeriod = Guarded(ReadScreenLockGracePeriod);
  settings.screenSaverIdleTime = Guarded(ReadScreenSaverIdleTime);
  settings.displaySleepMinutes = Guarded(ReadDisplaySleepMinutes);
  settings.automaticDownload = Guarded(ReadAutomaticDownload);
  settings.automaticallyInstallMacOSUpdates = Guarded(ReadAutomaticallyInstallMacOSUpdates);
  settings.criticalUpdateInstall = Guarded(ReadCriticalUpdateInstall);
  settings.configDataInstall = Guarded(ReadConfigDataInstall);
  return settings;
}
