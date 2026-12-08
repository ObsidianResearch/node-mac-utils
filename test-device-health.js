// Smoke test for readWindowsDeviceHealth (PM-5706): it answers the documented shape, never rejects, and reads the
// registry. A CI runner is Windows Server, which has no Security Center, so the antivirus and firewall reads may carry
// an error there, and BitLocker may be off or unreported; those are passes. What a laptop reports is checked by hand.
const assert = require("assert");
const utils = require("./index.js");

const isWindows = process.platform === "win32";
const currentVersion = "SOFTWARE\\Microsoft\\Windows NT\\CurrentVersion";

const isReading = (reading) =>
  reading !== null &&
  typeof reading === "object" &&
  (reading.error === null || typeof reading.error === "string") &&
  (reading.value === null || reading.error === null);

async function main() {
  const health = await utils.readWindowsDeviceHealth([
    { hive: "HKLM", key: currentVersion, name: "CurrentBuildNumber" },
    { hive: "HKLM", key: currentVersion, name: "UBR" },
    { hive: "HKLM", key: currentVersion, name: "NoSuchValueForObsidian" },
    { hive: "HKXX", key: currentVersion, name: "UBR" },
  ]);
  console.log("readWindowsDeviceHealth:", JSON.stringify(health, null, 2));

  if (!isWindows) {
    const unsupported = { value: null, error: "unsupported" };
    assert.deepStrictEqual(health, {
      success: false,
      error: "unsupported",
      bitLockerProtection: unsupported,
      firewallHealth: unsupported,
      antivirusProducts: unsupported,
      registryValues: [],
    });
    console.log("device-health smoke test passed on", process.platform);
    return;
  }

  assert.strictEqual(
    health.success,
    true,
    `readWindowsDeviceHealth failed: ${health.error}`
  );
  assert.strictEqual(health.error, null);

  assert.ok(
    isReading(health.bitLockerProtection),
    "bitLockerProtection is a reading"
  );
  if (health.bitLockerProtection.value !== null) {
    assert.ok(
      Number.isInteger(health.bitLockerProtection.value),
      "bitLockerProtection is an integer"
    );
  }

  assert.ok(isReading(health.firewallHealth), "firewallHealth is a reading");
  if (health.firewallHealth.value !== null) {
    assert.ok(
      ["GOOD", "NOT_MONITORED", "POOR", "SNOOZE", "UNKNOWN"].includes(
        health.firewallHealth.value
      )
    );
  }

  assert.ok(
    isReading(health.antivirusProducts),
    "antivirusProducts is a reading"
  );
  for (const product of health.antivirusProducts.value || []) {
    assert.strictEqual(typeof product.name, "string");
    assert.ok(
      ["ON", "OFF", "SNOOZED", "EXPIRED", "UNKNOWN"].includes(product.state)
    );
    assert.strictEqual(typeof product.isSignatureUpToDate, "boolean");
  }

  const [build, ubr, missing, badHive] = health.registryValues;
  assert.strictEqual(
    health.registryValues.length,
    4,
    "one answer per requested value"
  );
  assert.deepStrictEqual(
    { hive: build.hive, key: build.key, name: build.name },
    { hive: "HKLM", key: currentVersion, name: "CurrentBuildNumber" },
    "each answer names the value it read"
  );
  assert.ok(
    typeof build.value === "string" && /^\d+$/.test(build.value),
    "REG_SZ reads as a string"
  );
  assert.strictEqual(build.error, null);
  assert.ok(Number.isInteger(ubr.value), "REG_DWORD reads as a number");
  assert.strictEqual(ubr.error, null);
  assert.deepStrictEqual(
    [missing.value, missing.error],
    [null, null],
    "a missing value is null with no error"
  );
  assert.deepStrictEqual(
    [badHive.value, badHive.error],
    [null, "unsupported hive"]
  );

  console.log("device-health smoke test passed on", process.platform);
}

main().catch((error) => {
  console.error(error);
  process.exit(1);
});
