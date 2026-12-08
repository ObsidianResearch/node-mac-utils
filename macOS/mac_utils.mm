#import <AppKit/AppKit.h>
#import <Foundation/Foundation.h>
#import "AudioProcessMonitor.h"
#import "DeviceHealth.h"
#import "MicrophoneUsageMonitor.h"
#include <napi.h>

static MicrophoneUsageMonitor *monitor = nil;
static Napi::ThreadSafeFunction ts_fn;

// Takes the output of BrowserWindow.getNativeWindowHandle
// (which is a NSView* to the contentView of the window),
// finds the associated window and calls `makeKeyAndOrderFront`
// on it so that it's visible and focused without activating
// its application.
void MakeKeyAndOrderFront(const Napi::CallbackInfo &info) {
  NSView **contentViewPointer =
      reinterpret_cast<NSView **>(info[0].As<Napi::Buffer<NSView **>>().Data());
  NSView *contentView = *contentViewPointer;
  [[contentView window] makeKeyAndOrderFront:nil];
}

// Gets a list of processes that are accessing input (microphone) - original interface
Napi::Value GetRunningInputAudioProcesses(const Napi::CallbackInfo& info) {
  Napi::Env env = info.Env();

  NSError *error = nil;
  NSArray<NSString *> *processes = [AudioProcessMonitor getRunningInputAudioProcesses:&error];

  Napi::Array result = Napi::Array::New(env);
  for (NSUInteger i = 0; i < [processes count]; i++) {
    NSString *process = [processes objectAtIndex:i];
    result.Set(i, Napi::String::New(env, [process UTF8String]));
  }

  return result;
}

// Gets processes accessing microphone with structured result
Napi::Value GetProcessesAccessingMicrophoneWithResult(const Napi::CallbackInfo& info) {
  Napi::Env env = info.Env();

  struct AudioProcessResult result = [AudioProcessMonitor getProcessesAccessingMicrophoneWithResult];

  // Create a JavaScript object to represent the AudioProcessResult
  Napi::Object resultObj = Napi::Object::New(env);
  if (!result.success) {
    // Set error information
    resultObj.Set("success", Napi::Boolean::New(env, false));
    resultObj.Set("error", Napi::String::New(env, [result.error.localizedDescription UTF8String]));
    resultObj.Set("code", Napi::Number::New(env, result.error.code));
    resultObj.Set("domain", Napi::String::New(env, [result.error.domain UTF8String]));
    resultObj.Set("processes", Napi::Array::New(env));
  } else {
    // Set success information
    resultObj.Set("success", Napi::Boolean::New(env, true));
    resultObj.Set("error", env.Null());

    // Convert processes array
    Napi::Array processesArray = Napi::Array::New(env);
    for (NSUInteger i = 0; i < [result.processes count]; i++) {
        NSString *process = [result.processes objectAtIndex:i];
        processesArray.Set(i, Napi::String::New(env, [process UTF8String]));
    }
    resultObj.Set("processes", processesArray);
  }

  return resultObj;
}

// Start monitoring microphone usage
Napi::Value StartMonitoringMic(const Napi::CallbackInfo& info) {
  Napi::Env env = info.Env();
  Napi::HandleScope scope(env);

  if (info.Length() < 1 || !info[0].IsFunction()) {
    Napi::TypeError::New(env, "Expected a callback function").ThrowAsJavaScriptException();
    return env.Null();
  }

  @try {
    ts_fn = Napi::ThreadSafeFunction::New(
      env,
      info[0].As<Napi::Function>(),
      "MicListener",
      0,
      1,
      []( Napi::Env ) {
        // clean up any resources allocated and passed to the callback 
        // In our case the micState bool is deallocated in the callback 
      }
    );

    // Create and start the monitor
    monitor = [[MicrophoneUsageMonitor alloc] init];
    [monitor startMonitoring:^(BOOL microphoneActive, NSError *error) {
      // Define a struct to hold both the boolean and error
      struct CallbackData {
        bool micActive;
        NSError* error;

        CallbackData(bool active, NSError* err) : micActive(active), error([err retain]) {}
        ~CallbackData() {
          if (error) {
            [error release];
          }
        }
      };

      auto callback = [](Napi::Env env, Napi::Function js_callback, void* data) {

        if (!data) {
          NSLog(@"🎤 Error: data is null");
          return;
        }

        // Cast the void* back to our CallbackData struct
        CallbackData* cbData = static_cast<CallbackData*>(data);

        if (!cbData) {
          NSLog(@"🎤 Error: cbData is null after cast");
          return;
        }

        if (cbData->error != nil) {
          NSString* errorDesc = [cbData->error localizedDescription];
          const char* errorStr = nil;

          if (errorDesc != nil) {
            errorStr = [errorDesc UTF8String];
          }

          Napi::Error err;
          if (errorStr != nil) {
            err = Napi::Error::New(env, errorStr);
          } else {
            err = Napi::Error::New(env, "Unknown error occurred");
          }
          err.Set("code", Napi::Number::New(env, cbData->error.code));
          err.Set("domain", Napi::String::New(env, [cbData->error.domain UTF8String]));

          js_callback.Call({ Napi::Boolean::New(env, cbData->micActive), err.Value() });
        } else {
          js_callback.Call({Napi::Boolean::New(env, cbData->micActive), env.Null()});
        }

        // Clean up
        delete cbData;
      };

      // Create and pass the data to BlockingCall
      CallbackData* data = new CallbackData{static_cast<bool>(microphoneActive), error};

      ts_fn.BlockingCall(data, callback);
    }];

    return Napi::Boolean::New(env, true);
  } @catch (NSException *exception) {
    Napi::Error::New(env, "Exception occurred while starting monitoring").ThrowAsJavaScriptException();
    return env.Null();
  }
}

// Stop monitoring microphone usage
Napi::Value StopMonitoringMic(const Napi::CallbackInfo& info) {
  Napi::Env env = info.Env();

  if (monitor) {
    [monitor stopMonitoring];
    monitor = nil;
  }

  if (ts_fn) {
    ts_fn.Release();
  }

  return env.Undefined();
}

// No-op implementation for getRenderProcessesWithResult (Windows-only feature)
Napi::Value GetRenderProcessesWithResult(const Napi::CallbackInfo& info) {
  Napi::Env env = info.Env();

  // Return same structure as Windows version for consistency
  Napi::Object resultObj = Napi::Object::New(env);
  resultObj.Set("success", Napi::Boolean::New(env, true));
  resultObj.Set("error", env.Null());
  resultObj.Set("processes", Napi::Array::New(env));

  return resultObj;
}

// Reads the Mac's protection settings for the desktop app's device checks (PM-5705) on a worker thread, so the
// reads never hold up the caller's event loop. Resolves an object with each setting, null where it couldn't be read.
class DeviceHealthWorker : public Napi::AsyncWorker {
 public:
  DeviceHealthWorker(Napi::Env env, Napi::Promise::Deferred deferred)
      : Napi::AsyncWorker(env), deferred_(deferred) {}

  void Execute() override {
    @autoreleasepool {
      settings_ = ReadDeviceHealthSettings();
    }
  }

  void OnOK() override {
    Napi::Env env = Env();
    Napi::Object result = Napi::Object::New(env);
    result.Set("fileVault", BooleanOrNull(env, settings_.fileVault));
    result.Set("firewallGlobalState", NumberOrNull(env, settings_.firewallGlobalState));
    result.Set("gatekeeper", BooleanOrNull(env, settings_.gatekeeper));
    result.Set("systemIntegrityProtectionConfig", NumberOrNull(env, settings_.systemIntegrityProtectionConfig));
    result.Set("screenLockGracePeriod", NumberOrNull(env, settings_.screenLockGracePeriod));
    result.Set("screenSaverIdleTime", NumberOrNull(env, settings_.screenSaverIdleTime));
    if (settings_.displaySleepMinutes.known) {
      Napi::Array minutes = Napi::Array::New(env, settings_.displaySleepMinutes.value.size());
      for (size_t i = 0; i < settings_.displaySleepMinutes.value.size(); i++) {
        minutes.Set(i, Napi::Number::New(env, (double)settings_.displaySleepMinutes.value[i]));
      }
      result.Set("displaySleepMinutes", minutes);
    } else {
      result.Set("displaySleepMinutes", env.Null());
    }
    result.Set("automaticDownload", BooleanOrNull(env, settings_.automaticDownload));
    result.Set("automaticallyInstallMacOSUpdates", BooleanOrNull(env, settings_.automaticallyInstallMacOSUpdates));
    result.Set("criticalUpdateInstall", BooleanOrNull(env, settings_.criticalUpdateInstall));
    result.Set("configDataInstall", BooleanOrNull(env, settings_.configDataInstall));
    deferred_.Resolve(result);
  }

  void OnError(const Napi::Error &error) override { deferred_.Reject(error.Value()); }

 private:
  static Napi::Value BooleanOrNull(Napi::Env env, const Maybe<bool> &value) {
    return value.known ? Napi::Boolean::New(env, value.value) : env.Null();
  }

  template <typename T>
  static Napi::Value NumberOrNull(Napi::Env env, const Maybe<T> &value) {
    return value.known ? Napi::Number::New(env, (double)value.value) : env.Null();
  }

  Napi::Promise::Deferred deferred_;
  DeviceHealthSettings settings_;
};

Napi::Value GetMacDeviceHealthSettings(const Napi::CallbackInfo &info) {
  Napi::Env env = info.Env();
  Napi::Promise::Deferred deferred = Napi::Promise::Deferred::New(env);
  DeviceHealthWorker *worker = new DeviceHealthWorker(env, deferred);
  worker->Queue();
  return deferred.Promise();
}

Napi::Object Init(Napi::Env env, Napi::Object exports) {
  exports.Set(Napi::String::New(env, "makeKeyAndOrderFront"),
              Napi::Function::New(env, MakeKeyAndOrderFront));

  exports.Set(Napi::String::New(env, "getRunningInputAudioProcesses"),
              Napi::Function::New(env, GetRunningInputAudioProcesses));

  exports.Set(Napi::String::New(env, "getProcessesAccessingMicrophoneWithResult"),
              Napi::Function::New(env, GetProcessesAccessingMicrophoneWithResult));

  exports.Set(Napi::String::New(env, "startMonitoringMic"),
              Napi::Function::New(env, StartMonitoringMic));

  exports.Set(Napi::String::New(env, "stopMonitoringMic"),
              Napi::Function::New(env, StopMonitoringMic));

  exports.Set(Napi::String::New(env, "getProcessesAccessingSpeakersWithResult"),
              Napi::Function::New(env, GetRenderProcessesWithResult));

  exports.Set(Napi::String::New(env, "getMacDeviceHealthSettings"),
              Napi::Function::New(env, GetMacDeviceHealthSettings));

  return exports;
}

NODE_API_MODULE(active_app, Init)
