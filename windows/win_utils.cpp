#include <napi.h>
#include <windows.h>
#include <string>
#include <utility>
#include <vector>
#include "AudioProcessMonitor.h"
#include "DeviceHealth.h"

// Gets a list of processes that are accessing input (microphone) - original interface
Napi::Value GetRunningInputAudioProcesses(const Napi::CallbackInfo& info) {
  Napi::Env env = info.Env();

  try {
    std::vector<std::string> processes = GetAudioInputProcesses();

    Napi::Array result = Napi::Array::New(env);
    for (size_t i = 0; i < processes.size(); i++) {
      result.Set(i, Napi::String::New(env, processes[i]));
    }

    return result;
  } catch (const std::exception& e) {
    Napi::Error::New(env, e.what()).ThrowAsJavaScriptException();
    return env.Null();
  }
}

// Gets processes accessing microphone with structured result
Napi::Value GetProcessesAccessingMicrophoneWithResult(const Napi::CallbackInfo& info) {
  Napi::Env env = info.Env();

  try {
    AudioProcessResult result = GetProcessesAccessingMicrophoneWithResult();

    // Create a JavaScript object to represent the AudioProcessResult
    Napi::Object resultObj = Napi::Object::New(env);
    if (!result.success) {
      // Set error information
      resultObj.Set("success", Napi::Boolean::New(env, false));
      resultObj.Set("error", Napi::String::New(env, result.errorMessage));
      resultObj.Set("code", Napi::Number::New(env, result.errorCode));
      resultObj.Set("domain", Napi::String::New(env, "AudioProcessMonitor"));
      resultObj.Set("processes", Napi::Array::New(env));
    } else {
      // Set success information
      resultObj.Set("success", Napi::Boolean::New(env, true));
      resultObj.Set("error", env.Null());

      // Convert processes array
      Napi::Array processesArray = Napi::Array::New(env);
      for (size_t i = 0; i < result.processes.size(); i++) {
        processesArray.Set(i, Napi::String::New(env, result.processes[i]));
      }
      resultObj.Set("processes", processesArray);
    }

    return resultObj;
  } catch (const std::exception& e) {
    Napi::Error::New(env, e.what()).ThrowAsJavaScriptException();
    return env.Null();
  }
}

// Gets a list of processes that are using speakers/render devices
Napi::Value GetRenderProcessesWithResult(const Napi::CallbackInfo& info) {
  Napi::Env env = info.Env();

  try {
    RenderProcessResult result = GetRenderProcessesWithResult();

    // Create a JavaScript object to represent the RenderProcessResult
    Napi::Object resultObj = Napi::Object::New(env);
    if (!result.success) {
      // Set error information
      resultObj.Set("success", Napi::Boolean::New(env, false));
      resultObj.Set("error", Napi::String::New(env, result.errorMessage));
      resultObj.Set("code", Napi::Number::New(env, result.errorCode));
      resultObj.Set("domain", Napi::String::New(env, "RenderProcessMonitor"));
      resultObj.Set("processes", Napi::Array::New(env));
    } else {
      // Set success information
      resultObj.Set("success", Napi::Boolean::New(env, true));
      resultObj.Set("error", env.Null());

      // Convert processes array
      Napi::Array processesArray = Napi::Array::New(env);
      for (size_t i = 0; i < result.processes.size(); i++) {
        Napi::Object processObj = Napi::Object::New(env);
        processObj.Set("processName", Napi::String::New(env, result.processes[i].processName));
        processObj.Set("processId", Napi::Number::New(env, result.processes[i].processId));
        processObj.Set("deviceId", Napi::String::New(env, result.processes[i].deviceId));
        processObj.Set("deviceName", Napi::String::New(env, result.processes[i].deviceName));
        if (result.processes[i].hasPeak) {
          processObj.Set("peak", Napi::Number::New(env, result.processes[i].peak));
        }
        processObj.Set("isActive", Napi::Boolean::New(env, result.processes[i].isActive));
        processesArray.Set(i, processObj);
      }
      resultObj.Set("processes", processesArray);
    }

    return resultObj;
  } catch (const std::exception& e) {
    Napi::Error::New(env, e.what()).ThrowAsJavaScriptException();
    return env.Null();
  }
}

static Napi::Value RenderDeviceToJs(Napi::Env env, const RenderDeviceInfo& device) {
  if (device.deviceId.empty()) return env.Null();
  Napi::Object deviceObj = Napi::Object::New(env);
  deviceObj.Set("deviceId", Napi::String::New(env, device.deviceId));
  deviceObj.Set("deviceName", Napi::String::New(env, device.deviceName));
  return deviceObj;
}

// Gets the default render devices: { console, communications }, each { deviceId, deviceName } or null
Napi::Value GetDefaultRenderDevice(const Napi::CallbackInfo& info) {
  Napi::Env env = info.Env();

  try {
    DefaultRenderDeviceResult result = GetDefaultRenderDevice();

    Napi::Object resultObj = Napi::Object::New(env);
    if (!result.success) {
      resultObj.Set("success", Napi::Boolean::New(env, false));
      resultObj.Set("error", Napi::String::New(env, result.errorMessage));
      resultObj.Set("code", Napi::Number::New(env, result.errorCode));
      resultObj.Set("domain", Napi::String::New(env, "RenderProcessMonitor"));
      resultObj.Set("console", env.Null());
      resultObj.Set("communications", env.Null());
    } else {
      resultObj.Set("success", Napi::Boolean::New(env, true));
      resultObj.Set("error", env.Null());
      resultObj.Set("console", RenderDeviceToJs(env, result.console));
      resultObj.Set("communications", RenderDeviceToJs(env, result.communications));
    }

    return resultObj;
  } catch (const std::exception& e) {
    Napi::Error::New(env, e.what()).ThrowAsJavaScriptException();
    return env.Null();
  }
}

// { value, error }: value null and error null when Windows has no such reading.
static Napi::Object ReadingToJs(Napi::Env env, Napi::Value value, const std::string& error) {
  Napi::Object reading = Napi::Object::New(env);
  reading.Set("value", value);
  reading.Set("error", error.empty() ? env.Null() : Napi::String::New(env, error));
  return reading;
}

static Napi::Object DeviceHealthToJs(Napi::Env env, const DeviceHealthReadings& readings) {
  Napi::Object resultObj = Napi::Object::New(env);
  resultObj.Set("success", Napi::Boolean::New(env, true));
  resultObj.Set("error", env.Null());

  resultObj.Set("bitLockerProtection",
                ReadingToJs(env,
                            readings.hasBitLockerProtection
                                ? Napi::Number::New(env, readings.bitLockerProtection).As<Napi::Value>()
                                : env.Null(),
                            readings.bitLockerError));
  resultObj.Set("firewallHealth",
                ReadingToJs(env,
                            readings.firewallHealth.empty()
                                ? env.Null()
                                : Napi::String::New(env, readings.firewallHealth).As<Napi::Value>(),
                            readings.firewallError));

  Napi::Value products = env.Null();
  if (readings.hasAntivirusProducts) {
    Napi::Array productsArray = Napi::Array::New(env);
    for (size_t i = 0; i < readings.antivirusProducts.size(); i++) {
      const SecurityProductReading& product = readings.antivirusProducts[i];
      Napi::Object productObj = Napi::Object::New(env);
      productObj.Set("name", Napi::String::New(env, product.name));
      productObj.Set("state", Napi::String::New(env, product.state));
      productObj.Set("isSignatureUpToDate", Napi::Boolean::New(env, product.isSignatureUpToDate));
      productsArray.Set(i, productObj);
    }
    products = productsArray;
  }
  resultObj.Set("antivirusProducts", ReadingToJs(env, products, readings.antivirusError));

  Napi::Array registryArray = Napi::Array::New(env);
  for (size_t i = 0; i < readings.registryValues.size(); i++) {
    const RegistryValueReading& reading = readings.registryValues[i];
    Napi::Object valueObj = Napi::Object::New(env);
    valueObj.Set("hive", Napi::String::New(env, reading.request.hive));
    valueObj.Set("key", Napi::String::New(env, reading.request.key));
    valueObj.Set("name", Napi::String::New(env, reading.request.name));
    if (!reading.isPresent) {
      valueObj.Set("value", env.Null());
    } else if (reading.isNumber) {
      valueObj.Set("value", Napi::Number::New(env, reading.number));
    } else {
      valueObj.Set("value", Napi::String::New(env, reading.text));
    }
    valueObj.Set("error", reading.error.empty() ? env.Null() : Napi::String::New(env, reading.error));
    registryArray.Set(i, valueObj);
  }
  resultObj.Set("registryValues", registryArray);

  return resultObj;
}

// Reads on a libuv worker thread, so the shell, Security Center and registry calls never block the main process.
class DeviceHealthWorker : public Napi::AsyncWorker {
 public:
  DeviceHealthWorker(Napi::Env env, std::vector<RegistryValueRequest> requests)
      : Napi::AsyncWorker(env, "readWindowsDeviceHealth"),
        deferred_(Napi::Promise::Deferred::New(env)),
        requests_(std::move(requests)) {}

  Napi::Promise Promise() { return deferred_.Promise(); }

 protected:
  void Execute() override {
    try {
      readings_ = ReadDeviceHealth(requests_);
    } catch (const std::exception& e) {
      SetError(e.what());
    }
  }

  void OnOK() override { deferred_.Resolve(DeviceHealthToJs(Env(), readings_)); }

  void OnError(const Napi::Error& error) override { deferred_.Reject(error.Value()); }

 private:
  Napi::Promise::Deferred deferred_;
  std::vector<RegistryValueRequest> requests_;
  DeviceHealthReadings readings_;
};

static std::string StringProperty(const Napi::Object& object, const char* name) {
  Napi::Value value = object.Get(name);
  return value.IsString() ? value.As<Napi::String>().Utf8Value() : std::string();
}

// readWindowsDeviceHealth(registryValues: { hive, key, name }[]) => Promise<WindowsDeviceHealthResult>
Napi::Value ReadWindowsDeviceHealth(const Napi::CallbackInfo& info) {
  Napi::Env env = info.Env();

  std::vector<RegistryValueRequest> requests;
  if (info.Length() > 0 && info[0].IsArray()) {
    Napi::Array array = info[0].As<Napi::Array>();
    for (uint32_t i = 0; i < array.Length(); i++) {
      RegistryValueRequest request;
      Napi::Value item = array.Get(i);
      // A malformed entry keeps its place in the answer, with an empty hive that reads as "unsupported hive".
      if (item.IsObject()) {
        Napi::Object object = item.As<Napi::Object>();
        request.hive = StringProperty(object, "hive");
        request.key = StringProperty(object, "key");
        request.name = StringProperty(object, "name");
      }
      requests.push_back(request);
    }
  }

  DeviceHealthWorker* worker = new DeviceHealthWorker(env, std::move(requests));
  Napi::Promise promise = worker->Promise();
  worker->Queue();
  return promise;
}

// Initialize the module exports
Napi::Object Init(Napi::Env env, Napi::Object exports) {
  Napi::Value (*originalAudioProcessesFunc)(const Napi::CallbackInfo&) = GetRunningInputAudioProcesses;
  Napi::Value (*microphoneAccessFunc)(const Napi::CallbackInfo&) = GetProcessesAccessingMicrophoneWithResult;
  Napi::Value (*renderProcessesFunc)(const Napi::CallbackInfo&) = GetRenderProcessesWithResult;
  Napi::Value (*defaultRenderDeviceFunc)(const Napi::CallbackInfo&) = GetDefaultRenderDevice;

  exports.Set("getRunningInputAudioProcesses",
              Napi::Function::New(env, originalAudioProcessesFunc));
  exports.Set("getProcessesAccessingMicrophoneWithResult",
              Napi::Function::New(env, microphoneAccessFunc));
  exports.Set("getProcessesAccessingSpeakersWithResult",
              Napi::Function::New(env, renderProcessesFunc));
  exports.Set("getDefaultRenderDevice", Napi::Function::New(env, defaultRenderDeviceFunc));
  exports.Set("readWindowsDeviceHealth", Napi::Function::New(env, ReadWindowsDeviceHealth));

  return exports;
}

NODE_API_MODULE(win_utils, Init)