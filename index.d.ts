export interface AudioProcessResult {
  success: boolean;
  error: string | null;
  code?: number;
  domain?: string;
  processes: string[];
}

export interface RenderProcessInfo {
  /** The executable's file name, e.g. `ms-teams.exe`. */
  processName: string;
  processId: number;
  /** `IMMDevice::GetId()` of the render endpoint the session plays on (Windows). */
  deviceId?: string;
  /** The endpoint's friendly name, e.g. `Headset Earphone (Jabra Evolve2 65)` (Windows). */
  deviceName?: string;
  /** The session's current peak level, 0..1; absent when the session has no meter (Windows). */
  peak?: number;
  isActive?: boolean;
}

export interface RenderProcessResult {
  success: boolean;
  error: string | null;
  code?: number;
  domain?: string;
  processes: RenderProcessInfo[];
}

export interface RenderDevice {
  deviceId: string;
  deviceName: string;
}

export interface DefaultRenderDeviceResult {
  success: boolean;
  /** `'unsupported'` on macOS and Linux. */
  error: string | null;
  code?: number;
  /** The default speaker (`eConsole`), null when there is none. */
  console: RenderDevice | null;
  /** The default communications speaker (`eCommunications`), null when there is none. */
  communications: RenderDevice | null;
}

/**
 * The Mac's protection settings, read as the signed-in user for the desktop app's device checks (PM-5705). Each
 * read mirrors an osquery table without running osquery: nothing is spawned and nothing asks for permission. A
 * setting is null when it couldn't be read.
 */
export interface MacDeviceHealthSettings {
  /** FileVault is on for the startup data volume (osquery `disk_encryption`). */
  fileVault: boolean | null;
  /** Application Firewall: 0 off, 1 on, 2 block all incoming (osquery `alf.global_state`). */
  firewallGlobalState: number | null;
  /** Gatekeeper assessments are on, as `spctl --status` reports. */
  gatekeeper: boolean | null;
  /** The active `csr-active-config`; 0 when System Integrity Protection is fully on (osquery `sip_config`). */
  systemIntegrityProtectionConfig: number | null;
  /** Seconds after the screen saver starts or the display sleeps before a password is needed; -1 when none is. */
  screenLockGracePeriod: number | null;
  /** `com.apple.screensaver` `idleTime` for this Mac, in seconds; 0 is never. */
  screenSaverIdleTime: number | null;
  /** Display sleep of each power source, in minutes; 0 is never. */
  displaySleepMinutes: number[] | null;
  /** `com.apple.SoftwareUpdate` settings, MDM-managed values first. */
  automaticDownload: boolean | null;
  automaticallyInstallMacOSUpdates: boolean | null;
  criticalUpdateInstall: boolean | null;
  configDataInstall: boolean | null;
}

export function getRunningInputAudioProcesses(): string[];
export function getProcessesAccessingMicrophoneWithResult(): AudioProcessResult;
/** Active, unmuted render sessions. Windows only; macOS and Linux answer an empty list. */
export function getProcessesAccessingSpeakersWithResult(): RenderProcessResult;
/** The default render devices. Windows only; macOS and Linux answer `{ success: false, error: 'unsupported' }`. */
export function getDefaultRenderDevice(): DefaultRenderDeviceResult;

export const INFO_ERROR_CODE: number;
export const ERROR_DOMAIN: string;

/** macOS only. */
export const makeKeyAndOrderFront: ((...args: unknown[]) => unknown) | undefined;
/** macOS only. */
export const startMonitoringMic: ((...args: unknown[]) => unknown) | undefined;
/** macOS only. */
export const stopMonitoringMic: ((...args: unknown[]) => unknown) | undefined;
/** macOS only: reads on a worker thread, so it never holds up the event loop. */
export const getMacDeviceHealthSettings: (() => Promise<MacDeviceHealthSettings>) | undefined;
