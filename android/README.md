# NASCAR Rumble Android (unofficial)

Android port of the NR Engine. No game data is included: you need your own
NASCAR Rumble (USA, SLUS-01068) disc image (`.bin`).

Requires an arm64 phone with Android 9 or newer.

## 1. Install the tools (once)
1. Install [Android Studio](https://developer.android.com/studio).
2. In **SDK Manager > SDK Tools**, tick **Show Package Details** and install
   **NDK 27.2.12479018** and **CMake 3.22.1**.

## 2. Build
1. Download this **whole repository** (Code > Download ZIP) and extract it.
   The engine source outside the `android` folder is needed.
2. In Android Studio choose **Open** and select the `android` folder.
3. Wait for the Gradle sync (needs internet; SDL3 is downloaded automatically).
4. **Build > Build APK(s)**, or press **Run** with your phone connected.

The APK is at `android/app/build/outputs/apk/debug/app-debug.apk`.

## 3. Play
- Press **Run** in Android Studio, or copy the APK to the phone and open it.
- On first launch, choose your `.bin` file. It is copied once into the app.

Uninstalling the app also deletes your saves.

Android port by Flagie. Engine by ChromusMaster, MIT License.
SDL3 and its Android project template: zlib License, see `LICENSE-SDL.txt`.
