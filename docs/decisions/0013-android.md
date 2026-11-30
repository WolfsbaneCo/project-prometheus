# 0013: The Android app

- **Status:** Accepted, first version (0.6.0): GBA and Game Boy games. N64 and PSP to follow.
- **Date:** 2026-11-30
- **Owner's ask:** "Start building the Android version. And make sure it's compatible with the PC version. So I could log out in the Android version and resume from the PC and vice versa."

## One app, two systems

The Android app is the computer app's own code, not a second program. SDL (which already runs the window, sound and controllers) runs it inside an Android activity; what differs is a few hundred lines:

| Part | Computer | Android |
|---|---|---|
| Drawing | OpenGL 3.3 core | OpenGL ES 3.0 (`gl.hpp`: the shaders get the ES header, BGRA frames are uploaded as they are and the texture swaps red and blue, 16-bit frames are widened to 8-bit colour, desktop-only state is skipped). Pixel for pixel the same picture (`P64_GLES=1` checks it on a computer) |
| The app | `ProjectPrometheus.exe` | `libmain.so`, loaded by `PrometheusActivity` (SDL's activity; `apps/prometheus64/android`), with SDL linked in whole (its Java side calls into it by name) |
| Cores | `cores\*.dll` next to the program | the app's own libraries (`libgpsp_libretro.so`, `libgambatte_libretro.so`), loaded by name; second copies for local links are in the app too, as Android loads no code the app didn't come with |
| GBA core's recompiler | x86 | gpSP's own ARM64 one (as its Android build uses) |
| Files | `Documents\Memories`, the games folder the player picks | `Android/data/com.wolfsbane.prometheus/files/Memories` and `.../Games` (seen from a computer over USB); games, saves to import and key files picked with Android's own picker and copied in (`android.cpp`, `PrometheusActivity.pickFiles`) |
| Fonts, icon | `assets` next to the program | inside the APK, copied out once at start |
| HTTPS | Windows' own TLS / OpenSSL | Mbed TLS, with Mozilla's certificates carried in the app (Android has no certificate file curl can read) |
| Controls | keyboard, controllers | touch controls (`touch.cpp`), controllers |
| Back | Esc | Android's Back, trapped so it opens the menu |
| Going away | closing the window | Android may close an app in the background at any time: the game's save, its resume point and the settings are written when it goes to the background, and the resume point goes up to Drive straight away |
| Device name for Drive | the computer's name | the phone's maker and model |

## Compatible with the PC: the same saves, and resuming anywhere

- **The same library and the same Drive folders.** The phone's library has the same layout as the computer's (`Memories/GBA/<game>/history`, `current`), and Drive backup is the same code with the same Google app registration, so both see the same **Memories › GBA** and **Memories › GB** folders and carry on from each other's in-game saves exactly as two computers do: history, conflicts and all.
- **Resume points** (`resume.cpp`), new for this, on the computer as well as the phone: when a GBA or Game Boy game is stopped (back to the library, the app closed, or the phone putting it away), the app keeps the exact moment: the emulator's save state, the game's own save from then, which core made it, on which device, and on top of which save (its content id). Drive backup carries the newest one between devices (`Memories/<console>/<game>/resume`). When the game starts next, on any device, it carries on from there, if:
  - the same emulator core made it (a save state loads only in the version that made it; the PC and the phone are built from the same pinned cores, so the same app version on both qualifies), and
  - the game's save in the library is still the one it was made on top of. A device that has played on since and saved in the game has newer progress, so the resume point is left alone and the game starts from its save, as before.
  A newer resume point that arrives from Drive while the game is still on its first screens restarts the game there (as a newer save already did).
- **Why save states can move between a PC and a phone:** gpSP's save state is the same on x86 and ARM64. Checked on Linux with gpSP built both ways (ARM64 run under qemu): a state made by either build loads in the other and goes on exactly as it would have (the same picture, byte-identical states).
- The N64 and PSP cores aren't in the Android app yet, so their resume points aren't made; their in-game saves sync as before between computers.

## Touch controls

See-through, over the sides of the picture (a phone held sideways shows a GBA picture in the middle with room either side): a D-pad that takes eight directions from the angle of the thumb (with a small dead centre) so a thumb rolls between them, A and B placed as on a GBA, L and R in the top corners (GBA only), Start and Select low in the middle. Several fingers at once; a finger that slides from one button onto another moves the press. They press the same buttons a controller does, for player 1. Shown on Android; once a controller button or a key is pressed they step aside until the next touch. Clicks Android makes from those touches are ignored (they would otherwise reach the menus). Messages move to the top of the screen while they are shown.

## How it is built and checked

- `apps/prometheus64/android`: Gradle (8.14, Android Gradle plugin 8.10), SDL's Java sources from SDL's own release (3.4.8, the version the app is built with), the native code from the repository's CMake build (`ANDROID`: the app becomes a library; the cores get `lib` names). 64-bit ARM, Android 8.0 and later.
- CI (`.github/workflows/android.yml`, called by the main CI; the main CI with `only: android` runs it alone): builds the APK, checks it holds SDL's and the app's entry points and the cores with their libretro entry points, and runs the app in an Android emulator (x86_64, Android 14) with a public-domain GBA test program, with the screenshot and log in the job's output. Releases publish the APK beside the installer.
- **What the emulator showed** (and is now handled): right after an install Android closes the activity and opens it again (a change of the app's asset paths, which no manifest can opt out of); SDL refused to start twice in one process and the app closed. The activity sets SDL's `SDL_ANDROID_ALLOW_RECREATE_ACTIVITY` before SDL starts, so it carries on. After that: OpenGL ES 3.0, the bundled files copied out, the GBA core loaded, the sound device opened (low latency), the test program drawn with the touch controls over it.
- On Linux: the whole app built with clang and libc++ (the NDK's compiler and library) to catch what Android's C++ library lacks (it has no `clock_cast`: file times go through `file_clock::to_sys`); the ARM64 GBA core built and run under qemu; the touch controls' geometry tested (`touch_tests`); OpenGL ES drawing compared with desktop OpenGL; resuming PC → phone → PC → phone through a stand-in for Google Drive.
- **The signing key.** An Android update installs over the app only when it is signed with the same key. CI signs with the project's key when the repository has it as secrets (`ANDROID_KEYSTORE`, base64, `ANDROID_KEYSTORE_PASSWORD`, `ANDROID_KEY_ALIAS`, `ANDROID_KEY_PASSWORD`); until then each build has a throwaway key, and moving to the next version means uninstalling first (which removes the app's folder on the phone, saves included: Drive brings them back).

## Not done

- **A real phone.** Nothing has run on one yet. Two things to watch there: gpSP's ARM64 recompiler (under qemu on Linux it fails an early CPU test that the PC build passes: gpSP's own unmodified ARM64 build does the same, so it is gpSP's or qemu's, to be seen on a phone; games normally run on it in RetroArch), and Google's sign-in going through the phone's browser (the same loopback address as on a computer).
- **N64 and PSP on Android:** their cores (Mupen64Plus-Next and PPSSPP both have Android builds) need building for ARM64 with OpenGL ES, and N64 touch controls (a stick, C buttons).
- **Saving a key file from the phone** (the group's owner saves it on a computer); adding one works.
- **Two games on one phone** (a local link) is built in but untried; side by side on a phone is small.
