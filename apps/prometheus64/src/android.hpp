// What the Android app does differently from the computer one (built on Android only). The rest of
// the app is the same code: SDL runs it in an Android activity (android/: PrometheusActivity).
//
// - Files: the library (Memories) and the games live in the app's own folder on the phone's shared
//   storage (Android/data/<app>/files), which a computer sees over USB; settings and keys in the
//   app's private folder, as on a computer.
// - The fonts, the icon and the certificates for HTTPS come inside the app (its assets), and are
//   copied out once, since the app reads them as files.
// - Games, saves to import and key files are picked with Android's own file picker; what is picked
//   is copied into the app's folders (Android hands out a temporary link, not a path).
#pragma once

#include <cstdint>
#include <filesystem>
#include <string>

namespace p64::android {

// The app's folder on shared storage (Memories and Games go here).
std::filesystem::path storage_dir();

// Copies the app's bundled files (fonts, icon, certificates) to `dir`, as the computer app has them
// next to the program. False with `error` if one is missing.
bool extract_assets(const std::filesystem::path& dir, std::string& error);

// "Samsung SM-S918B": the device's maker and model, for Drive's record of which device saved.
std::string device_name();

// Opens Android's file picker. The files picked are copied into `dest` under their own names; then an
// SDL user event of type `event` and code `code` arrives, with data1 the copied paths, one per line
// (freed with SDL_free), or an empty string if nothing was picked.
void pick_files(uint32_t event, int code, bool multiple, const std::filesystem::path& dest);

}  // namespace p64::android
