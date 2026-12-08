// Smoke test for the device health read (PM-5705): on macOS it resolves every setting as its documented type or
// null, in good time, and never throws; elsewhere it isn't exported. A CI runner's values are whatever its image
// has set, so they are printed, not asserted.
const assert = require("assert");
const utils = require("./index.js");

if (process.platform !== "darwin") {
  assert.strictEqual(utils.getMacDeviceHealthSettings, undefined);
  console.log("getMacDeviceHealthSettings: not exported on", process.platform);
  process.exit(0);
}

const booleans = [
  "fileVault",
  "gatekeeper",
  "automaticDownload",
  "automaticallyInstallMacOSUpdates",
  "criticalUpdateInstall",
  "configDataInstall",
];
const numbers = ["firewallGlobalState", "systemIntegrityProtectionConfig", "screenLockGracePeriod", "screenSaverIdleTime"];

const timeout = setTimeout(() => {
  console.error("getMacDeviceHealthSettings did not resolve within 30 s");
  process.exit(1);
}, 30_000);

const started = Date.now();
utils.getMacDeviceHealthSettings().then((settings) => {
  clearTimeout(timeout);
  console.log(`getMacDeviceHealthSettings (${Date.now() - started} ms):`, JSON.stringify(settings, null, 2));
  for (const key of booleans) {
    assert.ok(settings[key] === null || typeof settings[key] === "boolean", `${key} is a boolean or null`);
  }
  for (const key of numbers) {
    assert.ok(settings[key] === null || Number.isInteger(settings[key]), `${key} is an integer or null`);
  }
  assert.ok(
    settings.displaySleepMinutes === null ||
      (Array.isArray(settings.displaySleepMinutes) && settings.displaySleepMinutes.every(Number.isInteger)),
    "displaySleepMinutes is a list of integers or null"
  );
  assert.deepStrictEqual(Object.keys(settings).sort(), [...booleans, ...numbers, "displaySleepMinutes"].sort());
  // System Integrity Protection reads through a syscall every macOS answers.
  assert.notStrictEqual(settings.systemIntegrityProtectionConfig, null, "SIP is readable");
});
