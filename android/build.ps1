# NASCAR Rumble Android: satu skrip untuk build APK dan memasangnya ke HP.
# Jalankan dari folder android di dalam repo ini.

$work = 'C:\rumble'
$repo = Split-Path $PSScriptRoot -Parent
$src  = "$work\src"
$sdl  = "$work\SDL-release-3.2.8"
$apk  = "$work\apk"
$sdk  = "$env:LOCALAPPDATA\Android\Sdk"
$adb  = "$sdk\platform-tools\adb.exe"
$pkg  = 'com.flagie.rumble'

function Fail($msg) { Write-Host $msg -ForegroundColor Red; exit 1 }
function Save($path, $text) { [IO.File]::WriteAllText($path, $text) }

if (-not (Test-Path "$repo\src\app\app.c")) { Fail 'Source engine tidak ketemu. Unduh seluruh repo, lalu jalankan dari folder android.' }
if (-not (Test-Path "$sdk\ndk\27.2.12479018")) { Fail 'Pasang NDK 27.2.12479018 lewat SDK Manager.' }
if (-not (Test-Path "$sdk\cmake\3.22.1")) { Fail 'Pasang CMake 3.22.1 lewat SDK Manager.' }
foreach ($f in 'android_main.c', 'CMakeLists.txt') {
    if (-not (Test-Path (Join-Path $PSScriptRoot $f))) { Fail "File $f tidak ada di folder skrip." }
}
if (-not $env:JAVA_HOME -or -not (Test-Path "$env:JAVA_HOME\bin\java.exe")) {
    $env:JAVA_HOME = "$env:ProgramFiles\Android\Android Studio\jbr"
}
if (-not (Test-Path "$env:JAVA_HOME\bin\java.exe")) { Fail 'Java tidak ketemu. Pasang Android Studio atau set JAVA_HOME.' }

if (-not (Test-Path $adb)) { Fail 'adb tidak ketemu. Pasang Android SDK Platform-Tools.' }

# Salin source ke path pendek supaya tidak kena batas panjang path Windows
New-Item -ItemType Directory -Force $work | Out-Null
if (Test-Path $src) { Remove-Item $src -Recurse -Force }
robocopy $repo $src /E /XD "$repo\android" "$repo\.git" /NFL /NDL /NJH /NJS | Out-Null
if ($LASTEXITCODE -ge 8) { Fail 'Gagal menyalin source.' }

if (-not (Test-Path "$sdl\android-project")) {
    Write-Host 'Mengunduh SDL3...'
    [Net.ServicePointManager]::SecurityProtocol = 'Tls12'
    $ProgressPreference = 'SilentlyContinue'
    Invoke-WebRequest 'https://github.com/libsdl-org/SDL/archive/refs/tags/release-3.2.8.zip' -OutFile "$work\sdl.zip" -UseBasicParsing
    Expand-Archive "$work\sdl.zip" $work -Force
    if (-not (Test-Path "$sdl\android-project")) { Fail 'Gagal mengunduh SDL3. Cek internet lalu jalankan lagi.' }
}

if (Test-Path $apk) { Remove-Item $apk -Recurse -Force }
Copy-Item "$sdl\android-project" $apk -Recurse
$jni = "$apk\app\jni"
Remove-Item "$jni\src" -Recurse -Force
Copy-Item (Join-Path $PSScriptRoot 'android_main.c') $jni
Copy-Item (Join-Path $PSScriptRoot 'CMakeLists.txt') $jni -Force

$sdlF = $sdl.Replace('\', '/')
$srcF = $src.Replace('\', '/')
$g = [IO.File]::ReadAllText("$apk\app\build.gradle")
$g = $g.Replace('minSdkVersion 21', "minSdkVersion 28`n        applicationId '$pkg'`n        ndkVersion '27.2.12479018'")
$g = $g.Replace('"-DANDROID_PLATFORM=android-19"', "`"-DANDROID_PLATFORM=android-28`", `"-DSDL_SRC=$sdlF`", `"-DNR_SRC=$srcF`", `"-DCMAKE_BUILD_TYPE=Release`"")
$g = $g.Replace("path 'jni/CMakeLists.txt'", "path 'jni/CMakeLists.txt'`n                    version '3.22.1'")
Save "$apk\app\build.gradle" $g
$strings = "$apk\app\src\main\res\values\strings.xml"
Save $strings ([IO.File]::ReadAllText($strings).Replace('>Game<', '>NASCAR Rumble<'))
Save "$apk\local.properties" ("sdk.dir=" + $sdk.Replace('\', '/'))

Write-Host 'Membangun APK (pertama kali bisa lama)...'
Push-Location $apk
& .\gradlew.bat assembleDebug -PBUILD_WITH_CMAKE 2>&1 | Tee-Object "$PSScriptRoot\build-log.txt"
$code = $LASTEXITCODE
Pop-Location
if ($code -ne 0) { Fail 'GAGAL membangun APK. Kirim file build-log.txt.' }
$out = "$apk\app\build\outputs\apk\debug\app-debug.apk"
Copy-Item $out "$PSScriptRoot\NascarRumble.apk" -Force

Write-Host "APK jadi: $PSScriptRoot\NascarRumble.apk" -ForegroundColor Green
$line = & $adb devices | Select-String "`tdevice$" | Select-Object -First 1
if (-not $line) { Write-Host 'HP tidak tersambung. Salin APK ke HP lalu pasang manual.'; exit 0 }
$env:ANDROID_SERIAL = $line.Line.Split("`t")[0]
& $adb install -r $out
if ($LASTEXITCODE -ne 0) { Fail 'Gagal memasang APK.' }

& $adb shell am start -n "$pkg/org.libsdl.app.SDLActivity"
Write-Host 'SELESAI. Game dibuka di HP.' -ForegroundColor Green
