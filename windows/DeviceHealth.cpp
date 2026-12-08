// DeviceHealth.cpp
//
// Reads the laptop's protection settings for the desktop app's device checks (PM-5706), as the signed-in user:
// - BitLocker through the shell property Explorer uses for its drive icons. Win32_EncryptableVolume (WMI) and
//   manage-bde both need an administrator, so a standard user would only ever see "unknown" through them.
// - Firewall health and the antivirus products from Windows Security Center, the source of the Windows Security app.
// - Registry values the caller names, through RegGetValueW.
// Nothing here starts a process or writes anything.

#include <windows.h>

#include <propsys.h>
#include <shobjidl.h>
#include <wscapi.h>
#include <iwscapi.h>
#include <cstdio>
#include <string>
#include <vector>
#include "DeviceHealth.h"

#pragma comment(lib, "Advapi32.lib")
#pragma comment(lib, "Ole32.lib")
#pragma comment(lib, "OleAut32.lib")
#pragma comment(lib, "Propsys.lib")
#pragma comment(lib, "Shell32.lib")

static std::wstring Utf8ToWide(const std::string& text) {
    if (text.empty()) return std::wstring();
    int size = MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), nullptr, 0);
    if (size <= 0) return std::wstring();
    std::wstring wide(size, L'\0');
    MultiByteToWideChar(CP_UTF8, 0, text.data(), static_cast<int>(text.size()), &wide[0], size);
    return wide;
}

// length in characters, without the terminating null; -1 for a null-terminated string.
static std::string WideToUtf8(const wchar_t* wide, int length) {
    if (!wide || length == 0) return "";
    int size = WideCharToMultiByte(CP_UTF8, 0, wide, length, nullptr, 0, nullptr, nullptr);
    if (size <= 0) return "";
    std::string text(size, '\0');
    WideCharToMultiByte(CP_UTF8, 0, wide, length, &text[0], size, nullptr, nullptr);
    if (length == -1 && !text.empty() && text.back() == '\0') text.pop_back();
    return text;
}

static std::string HresultError(const char* step, HRESULT hr) {
    char buffer[128];
    snprintf(buffer, sizeof(buffer), "%s failed: 0x%08lX", step, static_cast<unsigned long>(hr));
    return buffer;
}

static std::string Win32Error(LONG status) {
    if (status == ERROR_ACCESS_DENIED) return "access denied";
    char buffer[64];
    snprintf(buffer, sizeof(buffer), "win32 error %ld", status);
    return buffer;
}

// The system drive's System.Volume.BitLockerProtection. The shell answers VT_EMPTY for a drive with no BitLocker
// state (an edition or drive without BitLocker); that is left unread rather than called off.
static void ReadBitLockerProtection(DeviceHealthReadings& readings) {
    wchar_t windowsDirectory[MAX_PATH];
    UINT length = GetSystemWindowsDirectoryW(windowsDirectory, MAX_PATH);
    if (length < 2 || length >= MAX_PATH || windowsDirectory[1] != L':') {
        readings.bitLockerError = "system drive not found";
        return;
    }
    std::wstring drive(windowsDirectory, 2);
    drive += L"\\";

    PROPERTYKEY key;
    HRESULT hr = PSGetPropertyKeyFromName(L"System.Volume.BitLockerProtection", &key);
    if (FAILED(hr)) {
        readings.bitLockerError = HresultError("PSGetPropertyKeyFromName", hr);
        return;
    }

    IShellItem2* item = nullptr;
    hr = SHCreateItemFromParsingName(drive.c_str(), nullptr, IID_PPV_ARGS(&item));
    if (FAILED(hr) || !item) {
        readings.bitLockerError = HresultError("SHCreateItemFromParsingName", hr);
        return;
    }

    PROPVARIANT value;
    PropVariantInit(&value);
    hr = item->GetProperty(key, &value);
    if (FAILED(hr)) {
        readings.bitLockerError = HresultError("IShellItem2::GetProperty", hr);
    } else if (value.vt == VT_I4) {
        readings.hasBitLockerProtection = true;
        readings.bitLockerProtection = value.lVal;
    } else if (value.vt == VT_UI4) {
        readings.hasBitLockerProtection = true;
        readings.bitLockerProtection = static_cast<int>(value.ulVal);
    }
    PropVariantClear(&value);
    item->Release();
}

static const char* ProviderHealthName(WSC_SECURITY_PROVIDER_HEALTH health) {
    switch (health) {
        case WSC_SECURITY_PROVIDER_HEALTH_GOOD: return "GOOD";
        case WSC_SECURITY_PROVIDER_HEALTH_NOTMONITORED: return "NOT_MONITORED";
        case WSC_SECURITY_PROVIDER_HEALTH_POOR: return "POOR";
        case WSC_SECURITY_PROVIDER_HEALTH_SNOOZE: return "SNOOZE";
        default: return "UNKNOWN";
    }
}

typedef HRESULT(WINAPI* WscGetSecurityProviderHealthFunction)(DWORD, PWSC_SECURITY_PROVIDER_HEALTH);

// Security Center's own verdict on the firewall: GOOD when Windows Firewall, or a firewall registered in its place,
// is on for every network profile. wscapi.dll is loaded here rather than linked: Windows Server has none, and a
// linked import it lacks would stop the whole addon loading there.
static void ReadFirewallHealth(DeviceHealthReadings& readings) {
    HMODULE wscapi = LoadLibraryExW(L"wscapi.dll", nullptr, LOAD_LIBRARY_SEARCH_SYSTEM32);
    if (!wscapi) {
        readings.firewallError = "Security Center not available";
        return;
    }
    WscGetSecurityProviderHealthFunction getHealth = reinterpret_cast<WscGetSecurityProviderHealthFunction>(
        GetProcAddress(wscapi, "WscGetSecurityProviderHealth"));
    if (!getHealth) {
        readings.firewallError = "Security Center not available";
        FreeLibrary(wscapi);
        return;
    }

    WSC_SECURITY_PROVIDER_HEALTH health = WSC_SECURITY_PROVIDER_HEALTH_NOTMONITORED;
    HRESULT hr = getHealth(WSC_SECURITY_PROVIDER_FIREWALL, &health);
    FreeLibrary(wscapi);
    if (FAILED(hr)) {
        readings.firewallError = HresultError("WscGetSecurityProviderHealth", hr);
        return;
    }
    readings.firewallHealth = ProviderHealthName(health);
}

static const char* ProductStateName(WSC_SECURITY_PRODUCT_STATE state) {
    switch (state) {
        case WSC_SECURITY_PRODUCT_STATE_ON: return "ON";
        case WSC_SECURITY_PRODUCT_STATE_OFF: return "OFF";
        case WSC_SECURITY_PRODUCT_STATE_SNOOZED: return "SNOOZED";
        case WSC_SECURITY_PRODUCT_STATE_EXPIRED: return "EXPIRED";
        default: return "UNKNOWN";
    }
}

// Every antivirus product Security Center knows, with its state and whether its signatures are up to date: the same
// source as osquery's windows_security_products. Windows Server has no Security Center, so this fails there.
// A product that cannot be read fails the whole list, so a partial list is never mistaken for the full one.
static void ReadAntivirusProducts(DeviceHealthReadings& readings) {
    IWSCProductList* list = nullptr;
    HRESULT hr = CoCreateInstance(__uuidof(WSCProductList), nullptr, CLSCTX_INPROC_SERVER, __uuidof(IWSCProductList),
                                  reinterpret_cast<void**>(&list));
    if (FAILED(hr) || !list) {
        readings.antivirusError = HresultError("CoCreateInstance(WSCProductList)", hr);
        return;
    }

    std::vector<SecurityProductReading> products;
    LONG count = 0;
    hr = list->Initialize(WSC_SECURITY_PROVIDER_ANTIVIRUS);
    if (FAILED(hr)) {
        readings.antivirusError = HresultError("IWSCProductList::Initialize", hr);
    } else if (FAILED(hr = list->get_Count(&count))) {
        readings.antivirusError = HresultError("IWSCProductList::get_Count", hr);
    }

    for (LONG index = 0; readings.antivirusError.empty() && index < count; index++) {
        IWscProduct* product = nullptr;
        hr = list->get_Item(static_cast<ULONG>(index), &product);
        if (FAILED(hr) || !product) {
            readings.antivirusError = HresultError("IWSCProductList::get_Item", hr);
            break;
        }

        SecurityProductReading reading;
        BSTR name = nullptr;
        WSC_SECURITY_PRODUCT_STATE state = WSC_SECURITY_PRODUCT_STATE_OFF;
        WSC_SECURITY_SIGNATURE_STATUS signature = WSC_SECURITY_PRODUCT_OUT_OF_DATE;
        if (FAILED(hr = product->get_ProductName(&name))) {
            readings.antivirusError = HresultError("IWscProduct::get_ProductName", hr);
        } else if (FAILED(hr = product->get_ProductState(&state))) {
            readings.antivirusError = HresultError("IWscProduct::get_ProductState", hr);
        } else if (FAILED(hr = product->get_SignatureStatus(&signature))) {
            readings.antivirusError = HresultError("IWscProduct::get_SignatureStatus", hr);
        } else {
            reading.name = WideToUtf8(name, static_cast<int>(SysStringLen(name)));
            reading.state = ProductStateName(state);
            reading.isSignatureUpToDate = signature == WSC_SECURITY_PRODUCT_UP_TO_DATE;
            products.push_back(reading);
        }
        if (name) SysFreeString(name);
        product->Release();
    }
    list->Release();

    if (readings.antivirusError.empty()) {
        readings.hasAntivirusProducts = true;
        readings.antivirusProducts = products;
    }
}

static HKEY HiveFromName(const std::string& hive) {
    if (hive == "HKLM") return HKEY_LOCAL_MACHINE;
    if (hive == "HKCU") return HKEY_CURRENT_USER;
    return nullptr;
}

// A REG_SZ, REG_EXPAND_SZ (unexpanded) or REG_DWORD value, from the 64-bit view of the registry.
static RegistryValueReading ReadRegistryValue(const RegistryValueRequest& request) {
    RegistryValueReading reading;
    reading.request = request;
    HKEY hive = HiveFromName(request.hive);
    if (!hive) {
        reading.error = "unsupported hive";
        return reading;
    }

    const std::wstring key = Utf8ToWide(request.key);
    const std::wstring name = Utf8ToWide(request.name);
    const DWORD flags = RRF_RT_REG_SZ | RRF_RT_REG_EXPAND_SZ | RRF_RT_REG_DWORD | RRF_NOEXPAND | RRF_SUBKEY_WOW6464KEY;

    DWORD type = 0;
    DWORD size = 0;
    LONG status = RegGetValueW(hive, key.c_str(), name.c_str(), flags, &type, nullptr, &size);
    if (status == ERROR_FILE_NOT_FOUND) return reading;
    if (status != ERROR_SUCCESS) {
        reading.error = Win32Error(status);
        return reading;
    }

    if (type == REG_DWORD) {
        DWORD number = 0;
        size = sizeof(number);
        status = RegGetValueW(hive, key.c_str(), name.c_str(), flags, &type, &number, &size);
        if (status == ERROR_SUCCESS) {
            reading.isPresent = true;
            reading.isNumber = true;
            reading.number = static_cast<double>(number);
        }
    } else {
        std::vector<wchar_t> buffer(size / sizeof(wchar_t) + 1, L'\0');
        size = static_cast<DWORD>(buffer.size() * sizeof(wchar_t));
        status = RegGetValueW(hive, key.c_str(), name.c_str(), flags, &type, buffer.data(), &size);
        if (status == ERROR_SUCCESS) {
            reading.isPresent = true;
            reading.text = WideToUtf8(buffer.data(), -1);
        }
    }
    if (status == ERROR_FILE_NOT_FOUND) return reading;
    if (status != ERROR_SUCCESS) reading.error = Win32Error(status);
    return reading;
}

DeviceHealthReadings ReadDeviceHealth(const std::vector<RegistryValueRequest>& registryValues) {
    DeviceHealthReadings readings;
    for (const RegistryValueRequest& request : registryValues) {
        readings.registryValues.push_back(ReadRegistryValue(request));
    }

    // Single-threaded, as the shell's drive property handler expects. RPC_E_CHANGED_MODE means this thread already
    // joined the multithreaded apartment, where COM still reaches every object here, so the reads go ahead.
    HRESULT hr = CoInitializeEx(nullptr, COINIT_APARTMENTTHREADED);
    if (FAILED(hr) && hr != RPC_E_CHANGED_MODE) {
        const std::string error = HresultError("CoInitializeEx", hr);
        readings.bitLockerError = error;
        readings.firewallError = error;
        readings.antivirusError = error;
        return readings;
    }

    ReadBitLockerProtection(readings);
    ReadFirewallHealth(readings);
    ReadAntivirusProducts(readings);

    if (SUCCEEDED(hr)) CoUninitialize();
    return readings;
}
