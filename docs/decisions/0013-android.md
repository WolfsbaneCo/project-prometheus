# 0013: The Android app

- **Status:** Accepted, first version (0.6.0): GBA and Game Boy games; laid out for phones in 0.7.0. N64 and PSP to follow.
- **Date:** 2026-11-30
- **Owner's ask:** "Start building the Android version. And make sure it's compatible with the PC version. So I could log out in the Android version and resume from the PC and vice versa."
- **Then (0.7.0):** "Debug the android version, redesign the layout for maximum gaming experience, all the menu and options should be easy to understand. Take reference from existing emulators for Android"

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
| Screens | the TV-style library and menus | the phone layout (`app_phone.cpp`, below): sizes in dp, lists of rows, a bottom bar |
| Back | Backspace (Esc switches fullscreen) | Android's Back, trapped so it opens the menu |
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

## The phone layout (0.7.0)

0.6.0 ran the computer's screens on the phone: made for a TV across the room and a controller, they were small and fiddly under a finger, and the game only made sense sideways. 0.7.0 gives the phone its own layout, taken from the Android emulators players already know. The reference was **Lemuroid** (open source, the best-liked of them: [GitHub](https://github.com/swordfish90/lemuroid), [F-Droid](https://f-droid.org/en/packages/com.swordfish.lemuroid/)); reviews of GBA emulators for Android (such as [Android Central's](https://androidcentral.com/best-game-boy-game-boy-advance-emulators-android)) praise the same things in the others: the game first, controls where the thumbs are, a short menu, settings that say what they do.

- **Sizes in dp**, Android's density-independent pixels (the screen's density from SDL), so a button or a row is the same size under the finger on any phone; rows at least 56 dp tall, Android's touch target is 48. The phone's notches and rounded corners are kept clear (SDL's safe area).
- **Taps on finger-up, drags scroll.** A list follows the finger; a tap acts only if the finger hardly moved, so scrolling never presses a row by accident.
- **The library:** **Continue playing** with the last game at the top (Lemuroid's home does the same); the games as tiles with their console as a coloured label and **Resume** where there is a resume point; **Add games** floating at the bottom (in the top bar when sideways, where a floating button would sit on the short row of games); a bottom bar with the app's four places (Games, Play online, Back up, Settings), as Android apps have.
- **Playing upright or sideways**, as the player holds the phone (or locked either way in Settings). Upright, the picture is at the top, as wide as the screen, and the controls have the space below it, laid out from the bottom up where the thumbs rest, as Lemuroid does: Start and Select at the bottom, the D-pad and A/B just above, L and R over them, and the app's two buttons (fast-forward, menu) in the corners under the picture. Sideways, the picture fills the height and the controls sit see-through over its sides: the clusters in the bottom corners, L and R above them, the app's buttons in the top corners.
- **Two clusters**, as in Lemuroid: the D-pad with L and Select on the left, A/B (tilted as a thumb rests, A higher) with R and Start on the right. Sizes in dp (the D-pad about 145 dp across), smaller on a short screen; Settings makes them 0.85 to 1.3 times as big and fainter or solider.
- **The menu** is a page, not a dialog: the game's name and "Paused" at the top, **Resume** first and biggest, then save states (a slot picker on the row: "<  Slot 1  >"), the settings, link play, reset and **Quit to library**. Only what a phone uses: no fullscreen, window or controller-seat rows (those are the computer's). A note says what save states and quitting do, since quitting keeps the moment too.
- **Settings** in plain words, with short notes on what they do: touch control size and visibility, vibrate on press (a 12 ms buzz, Lemuroid's "haptic feedback"), orientation, the controller's buttons, and the app's other places; **How to play** is a page of short answers.
- **Messages** appear where they cover neither the picture nor a control: upright between the app's buttons and the controls, sideways at the top between the app's buttons, elsewhere at the bottom as Android's own do.
- **Back** goes back a page; on the library it sends the app to the background, as Android apps do (it isn't closed).
- The computer's screens are unchanged: the phone layout is only on Android (or `P64_PHONE=1` on a computer, to try it).

## Touch controls

They press the same buttons a controller does, for player 1, with several fingers at once. The D-pad takes eight directions from the angle of the thumb (with a small dead centre), so a thumb rolls between them; a finger that slides from one button onto another moves the press, as on a handheld. Fast-forward and the menu are taps (sliding onto them does nothing). Shown on Android; once a controller button or a key is pressed they step aside until the next touch. Clicks Android makes from those touches are ignored (they would otherwise reach the menus).

## How it is built and checked

- `apps/prometheus64/android`: Gradle (8.14, Android Gradle plugin 8.10), SDL's Java sources from SDL's own release (3.4.8, the version the app is built with), the native code from the repository's CMake build (`ANDROID`: the app becomes a library; the cores get `lib` names). 64-bit ARM, Android 8.0 and later.
- CI (`.github/workflows/android.yml`, called by the main CI; the main CI with `only: android` runs it alone): builds the APK, checks it holds SDL's and the app's entry points and the cores with their libretro entry points, and runs the app in an Android emulator (x86_64, Android 14) three times, a public-domain GBA test program sideways and upright and the library upright, with the screenshots and log in the job's output. Releases publish the APK beside the installer.
- **What the emulator showed** (and is now handled): right after an install Android closes the activity and opens it again (a change of the app's asset paths, which no manifest can opt out of); SDL refused to start twice in one process and the app closed. The activity sets SDL's `SDL_ANDROID_ALLOW_RECREATE_ACTIVITY` before SDL starts, so it carries on. After that: OpenGL ES 3.0, the bundled files copied out, the GBA core loaded, the sound device opened (low latency), the test program drawn with the touch controls over it.
- On Linux: the whole app built with clang and libc++ (the NDK's compiler and library) to catch what Android's C++ library lacks (it has no `clock_cast`: file times go through `file_clock::to_sys`); the ARM64 GBA core built and run under qemu; the touch controls' geometry tested (`touch_tests`: both ways up, short and tall phones, the same size in dp at any density); every phone screen looked at upright and sideways (`P64_PHONE=1`); OpenGL ES drawing compared with desktop OpenGL; resuming PC → phone → PC → phone through a stand-in for Google Drive.
- **The signing key.** An Android update installs over the app only when it is signed with the same key. CI signs with the project's key when the repository has it as secrets (`ANDROID_KEYSTORE`, base64, `ANDROID_KEYSTORE_PASSWORD`, `ANDROID_KEY_ALIAS`, `ANDROID_KEY_PASSWORD`); until then each build has a throwaway key, and moving to the next version means uninstalling first (which removes the app's folder on the phone, saves included: Drive brings them back).

## Not done

- **A real phone.** Nothing has run on one yet. Two things to watch there: gpSP's ARM64 recompiler (under qemu on Linux it fails an early CPU test that the PC build passes: gpSP's own unmodified ARM64 build does the same, so it is gpSP's or qemu's, to be seen on a phone; games normally run on it in RetroArch), and Google's sign-in going through the phone's browser (the same loopback address as on a computer).
- **N64 and PSP on Android:** their cores (Mupen64Plus-Next and PPSSPP both have Android builds) need building for ARM64 with OpenGL ES, and N64 touch controls (a stick, C buttons).
- **Saving a key file from the phone** (the group's owner saves it on a computer); adding one works.
- **Two games on one phone** (a local link) is built in but untried; side by side on a phone is small.
