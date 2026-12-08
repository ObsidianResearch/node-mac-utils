let platform_utils;

const noopPlatformUtils = {
  getRunningInputAudioProcesses: () => {
    return ["", ""];
  },
  getProcessesAccessingMicrophoneWithResult: () => {
    return {
      success: true,
      error: null,
      processes: ["", ""],
    };
  },
  getProcessesAccessingSpeakersWithResult: () => {
    return {
      success: true,
      error: null,
      processes: [],
    };
  },
  getDefaultRenderDevice: () => unsupportedDefaultRenderDevice(),
  readWindowsDeviceHealth: () => unsupportedWindowsDeviceHealth(),
};

// Windows only; macOS and Linux report it unsupported rather than throw.
function unsupportedDefaultRenderDevice() {
  return {
    success: false,
    error: "unsupported",
    console: null,
    communications: null,
  };
}

// Windows only; macOS and Linux report every reading unsupported rather than throw.
function unsupportedWindowsDeviceHealth() {
  const unsupported = { value: null, error: "unsupported" };
  return Promise.resolve({
    success: false,
    error: "unsupported",
    bitLockerProtection: unsupported,
    firewallHealth: unsupported,
    antivirusProducts: unsupported,
    registryValues: [],
  });
}

if (process.platform === "darwin") {
  platform_utils = require("bindings")("mac_utils.node");
} else if (process.platform === "win32") {
  platform_utils = require("bindings")("win_utils.node");
} else {
  console.log("node-mac-utils Unsupported platform:", process.platform);
  platform_utils = noopPlatformUtils;
}

module.exports = {
  // Common exports that work on all platforms
  getRunningInputAudioProcesses: platform_utils.getRunningInputAudioProcesses,
  getProcessesAccessingMicrophoneWithResult:
    platform_utils.getProcessesAccessingMicrophoneWithResult,
  getProcessesAccessingSpeakersWithResult:
    platform_utils.getProcessesAccessingSpeakersWithResult,
  // Windows only: macOS and Linux answer { success: false, error: 'unsupported' }
  getDefaultRenderDevice:
    platform_utils.getDefaultRenderDevice || unsupportedDefaultRenderDevice,
  // Windows only: macOS and Linux resolve { success: false, error: 'unsupported' }
  readWindowsDeviceHealth:
    platform_utils.readWindowsDeviceHealth || unsupportedWindowsDeviceHealth,
  INFO_ERROR_CODE: 1,
  ERROR_DOMAIN: "com.MicrophoneUsageMonitor",

  // Mac-specific exports
  ...(process.platform === "darwin"
    ? {
        makeKeyAndOrderFront: platform_utils.makeKeyAndOrderFront,
        startMonitoringMic: platform_utils.startMonitoringMic,
        stopMonitoringMic: platform_utils.stopMonitoringMic,
        getMacDeviceHealthSettings: platform_utils.getMacDeviceHealthSettings,
      }
    : {}),
};
