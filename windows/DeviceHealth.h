#pragma once
#include <string>
#include <vector>

// Device health readings for Windows (PM-5706). Every read here works for a standard user with no prompt, and none
// starts a process: security software flags an app that starts PowerShell, cmd or reg.exe. The caller decides what
// each reading means; this file only reports what Windows says, or why it could not be read.

// One registry value the caller asks for. hive is "HKLM" or "HKCU"; key has no leading hive.
struct RegistryValueRequest {
    std::string hive;
    std::string key;
    std::string name;
};

// A missing value has isPresent false and no error. A value that could not be read has an error.
struct RegistryValueReading {
    RegistryValueRequest request;
    bool isPresent = false;
    bool isNumber = false;
    double number = 0;
    std::string text;
    std::string error;
};

struct SecurityProductReading {
    std::string name;
    // ON, OFF, SNOOZED, EXPIRED or UNKNOWN (WSC_SECURITY_PRODUCT_STATE)
    std::string state;
    bool isSignatureUpToDate = false;
};

struct DeviceHealthReadings {
    // System.Volume.BitLockerProtection of the system drive, when the shell reports one.
    bool hasBitLockerProtection = false;
    int bitLockerProtection = 0;
    std::string bitLockerError;

    // GOOD, NOT_MONITORED, POOR, SNOOZE or UNKNOWN (WSC_SECURITY_PROVIDER_HEALTH); empty when not read.
    std::string firewallHealth;
    std::string firewallError;

    bool hasAntivirusProducts = false;
    std::vector<SecurityProductReading> antivirusProducts;
    std::string antivirusError;

    std::vector<RegistryValueReading> registryValues;
};

// Blocking: call it off the JavaScript thread. Initialises COM on the calling thread for the duration of the call.
DeviceHealthReadings ReadDeviceHealth(const std::vector<RegistryValueRequest>& registryValues);
