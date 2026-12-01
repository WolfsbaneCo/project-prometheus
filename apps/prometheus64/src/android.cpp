#include "android.hpp"

#include <SDL3/SDL.h>
#include <SDL3/SDL_system.h>
#include <jni.h>
#include <sys/system_properties.h>

#include <cctype>
#include <fstream>

namespace p64::android {

uint32_t g_pick_event = 0;  // the SDL event type picked files arrive as (pick_files)

namespace {

std::string property(const char* name) {
  char value[PROP_VALUE_MAX] = {};
  __system_property_get(name, value);
  return value;
}

}  // namespace

std::filesystem::path storage_dir() {
  if (const char* ext = SDL_GetAndroidExternalStoragePath()) return std::filesystem::path(ext);  // Android paths are UTF-8
  if (const char* in = SDL_GetAndroidInternalStoragePath()) return std::filesystem::path(in);
  return ".";
}

bool extract_assets(const std::filesystem::path& dir, std::string& error) {
  static const char* kFiles[] = {"fonts/FiraSans-Regular.ttf", "fonts/FiraSans-SemiBold.ttf", "fonts/OFL.txt",
                                 "icon.png", "cacert.pem"};
  for (const char* name : kFiles) {
    size_t size = 0;
    void* data = SDL_LoadFile(name, &size);  // a relative path is read from the app's assets
    if (!data) {
      error = std::string("the app is missing ") + name;
      return false;
    }
    const auto out = dir / name;
    std::error_code ec;
    if (!std::filesystem::exists(out, ec) || std::filesystem::file_size(out, ec) != size) {
      std::filesystem::create_directories(out.parent_path(), ec);
      std::ofstream f(out, std::ios::binary | std::ios::trunc);
      f.write(static_cast<const char*>(data), static_cast<std::streamsize>(size));
    }
    SDL_free(data);
  }
  return true;
}

std::string device_name() {
  std::string maker = property("ro.product.manufacturer"), model = property("ro.product.model");
  if (!maker.empty()) maker[0] = static_cast<char>(std::toupper(static_cast<unsigned char>(maker[0])));
  if (model.rfind(maker, 0) == 0) maker.clear();  // "Google Pixel 8" rather than "Google Google Pixel 8"
  std::string name = maker.empty() ? model : maker + " " + model;
  return name.empty() ? "Android" : name.substr(0, 40);
}

void pick_files(uint32_t event, int code, bool multiple, const std::filesystem::path& dest) {
  g_pick_event = event;
  std::error_code ec;
  std::filesystem::create_directories(dest, ec);
  auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
  auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
  if (!env || !activity) return;
  jclass cls = env->GetObjectClass(activity);
  jmethodID pick = env->GetStaticMethodID(cls, "pickFiles", "(IZLjava/lang/String;)V");
  if (pick) {
    jstring where = env->NewStringUTF(dest.string().c_str());
    env->CallStaticVoidMethod(cls, pick, static_cast<jint>(code), static_cast<jboolean>(multiple), where);
    env->DeleteLocalRef(where);
  }
  if (env->ExceptionCheck()) env->ExceptionClear();
  env->DeleteLocalRef(cls);
  env->DeleteLocalRef(activity);
}

namespace {
// Calls one of PrometheusActivity's static methods taking an int (or nothing, when `sig` is "()V").
void call_activity(const char* method, const char* sig, int arg) {
  auto* env = static_cast<JNIEnv*>(SDL_GetAndroidJNIEnv());
  auto activity = static_cast<jobject>(SDL_GetAndroidActivity());
  if (!env || !activity) return;
  jclass cls = env->GetObjectClass(activity);
  if (jmethodID m = env->GetStaticMethodID(cls, method, sig)) {
    if (sig[1] == ')') {
      env->CallStaticVoidMethod(cls, m);
    } else {
      env->CallStaticVoidMethod(cls, m, static_cast<jint>(arg));
    }
  }
  if (env->ExceptionCheck()) env->ExceptionClear();
  env->DeleteLocalRef(cls);
  env->DeleteLocalRef(activity);
}
}  // namespace

void vibrate(int milliseconds) { call_activity("vibrate", "(I)V", milliseconds); }
void move_to_background() { call_activity("moveToBackground", "()V", 0); }
void set_orientation(int mode) { call_activity("setOrientationMode", "(I)V", mode); }

}  // namespace p64::android

// Called by PrometheusActivity (Java) once the picked files are copied: hands them to the app's main
// loop as an SDL event.
extern "C" JNIEXPORT void JNICALL Java_com_wolfsbane_prometheus_PrometheusActivity_nativeFilesPicked(JNIEnv* env, jclass,
                                                                                                   jint code, jstring paths) {
  const char* text = paths ? env->GetStringUTFChars(paths, nullptr) : nullptr;
  SDL_Event e{};
  e.type = p64::android::g_pick_event;
  e.user.code = code;
  e.user.data1 = SDL_strdup(text ? text : "");
  if (text) env->ReleaseStringUTFChars(paths, text);
  if (e.type) SDL_PushEvent(&e);
}
