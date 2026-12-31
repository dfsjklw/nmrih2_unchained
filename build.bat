@echo off
rem Builds everything into .\files (core and mods) and "NMRiH2 Unchained.exe", and runs the tests.
rem   build            builds and tests everything
rem   build unit       runs the tests without game code; works beside "build core"
rem   build unit 1, 2  runs one half, so both halves can run at once
rem   build core       builds and tests dsound.dll and the C++ mods
rem   build launcher   builds the exe; needs core first
rem   build release    packs the result into "NMRiH2 Unchained.zip"; needs Python
rem   build plugins    packs each mod in plugins into build\plugins; needs core first
setlocal
cd /d "%~dp0"
if "%1"=="launcher" goto launcher
if "%1"=="release" goto release
if "%1"=="plugins" goto plugins
if not exist plugins\source-movement\mod.ini (echo Run "git submodule update --init" first & exit /b 1)
set "PATH=%ProgramFiles(x86)%\Microsoft Visual Studio\Installer;%PATH%"
for /f "usebackq delims=" %%i in (`vswhere.exe -latest -products * -property installationPath`) do set "VS=%%i"
call "%VS%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist build mkdir build
if not exist build\unit mkdir build\unit
for %%d in (files\core files\mods build\obj) do if not exist %%d mkdir %%d
set FLAGS=/nologo /std:c++20 /O2 /W4 /EHsc /MT /DNOMINMAX /DUNICODE /D_UNICODE /utf-8 /I. /Fobuild\
if "%1"=="core" goto core
if "%1"=="natives" goto natives
set "FLAGS=%FLAGS:/Fobuild\=/Fobuild\unit\%"
set LIBS=shlwapi.lib user32.lib gdi32.lib gdiplus.lib ole32.lib advapi32.lib
if not exist build\luau.lib call :luau || exit /b 1
if "%2"=="2" goto unit2
cl %FLAGS% /Ithird_party\luau\VM\include /Ithird_party\luau\Compiler\include tests\test_movement.cpp /Fe:build\test_movement.exe /link build\luau.lib || exit /b 1
cl %FLAGS% tests\test_model.cpp /Fe:build\test_model.exe /link %LIBS% || exit /b 1
build\test_model.exe "plugins\hatsune-miku\models\Hatsune Miku" build\model.png || exit /b 1
build\test_movement.exe plugins\source-movement\shared || exit /b 1
cl %FLAGS% tests\test_names.cpp /Fe:build\test_names.exe || exit /b 1
build\test_names.exe . || exit /b 1
cl %FLAGS% tests\test_lang.cpp /Fe:build\test_lang.exe /link user32.lib shlwapi.lib || exit /b 1
build\test_lang.exe || exit /b 1
cl %FLAGS% tests\test_docs.cpp /Fe:build\test_docs.exe || exit /b 1
build\test_docs.exe . || exit /b 1
cl %FLAGS% tests\test_console.cpp /Fe:build\test_console.exe /link %LIBS% || exit /b 1
build\test_console.exe || exit /b 1
cl %FLAGS% tests\test_source.cpp /Fe:build\test_source.exe /link %LIBS% || exit /b 1
if not exist build\src mkdir build\src
build\test_source.exe auto build\src nmo_cabin nms_notld de_dust2 || exit /b 1
if "%2"=="1" goto unit3
:unit2
if not exist build\luau.lib call :luau || exit /b 1
cl %FLAGS% /Ithird_party\luau\VM\include /Ithird_party\luau\Compiler\include tests\test_script.cpp /Fe:build\test_script.exe /link build\luau.lib || exit /b 1
build\test_script.exe build\scripttest . || exit /b 1
cl %FLAGS% /Ithird_party\luau\VM\include /Ithird_party\luau\Compiler\include tests\test_sandbox.cpp /Fe:build\test_sandbox.exe /link build\luau.lib || exit /b 1
del /q build\sandbox?.* 2>nul
for %%k in (2 3 4) do start "" /b cmd /c ".\build\test_sandbox.exe build\sandboxtest%%k %%k >build\sandbox%%k.log 2>&1 && (echo ok>build\sandbox%%k.tmp) || (echo failed>build\sandbox%%k.tmp) & move /y build\sandbox%%k.tmp build\sandbox%%k.done >nul"
set FAILED=
build\test_sandbox.exe build\sandboxtest1 1 || set FAILED=1
for %%k in (2 3 4) do call :part sandbox %%k
if defined FAILED exit /b 1
if "%2"=="2" exit /b 0
:unit3
cl %FLAGS% tests\test_progress.cpp /Fe:build\test_progress.exe /link shlwapi.lib || exit /b 1
build\test_progress.exe build\progresstest core\tables.json tests\answer_shapes.json || exit /b 1
cl %FLAGS% tests\test_progression.cpp /Fe:build\test_progression.exe /link shlwapi.lib || exit /b 1
build\test_progression.exe build\progressiontest core\tables.json tests\answer_shapes.json || exit /b 1
cl %FLAGS% tests\test_custom_difficulty.cpp /Fe:build\test_custom_difficulty.exe || exit /b 1
build\test_custom_difficulty.exe || exit /b 1
cl %FLAGS% tests\test_net.cpp /Fe:build\test_net.exe || exit /b 1
build\test_net.exe || exit /b 1
cl %FLAGS% tests\test_steamnet.cpp /Fe:build\test_steamnet.exe || exit /b 1
build\test_steamnet.exe || exit /b 1
cl %FLAGS% tests\test_share.cpp /Fe:build\test_share.exe || exit /b 1
rem slow ones, so they run side by side
del /q build\share?.* 2>nul
for %%k in (2 3) do start "" /b cmd /c ".\build\test_share.exe build\sharetest%%k %%k >build\share%%k.log 2>&1 && (echo ok>build\share%%k.tmp) || (echo failed>build\share%%k.tmp) & move /y build\share%%k.tmp build\share%%k.done >nul"
set FAILED=
build\test_share.exe build\sharetest1 1 || set FAILED=1
call :part share 2
call :part share 3
if defined FAILED exit /b 1
cl %FLAGS% tests\test_picture.cpp /Fe:build\test_picture.exe /link %LIBS% || exit /b 1
build\test_picture.exe build || exit /b 1
if "%1"=="unit" exit /b 0
:core
rem luau is somebody else's code: built once, without our warnings
if not exist build\luau.lib call :luau || exit /b 1
set FLAGS=/nologo /std:c++20 /O2 /W4 /EHsc /MT /DNOMINMAX /DUNICODE /D_UNICODE /utf-8 /I. /Fobuild\
set LIBS=shlwapi.lib user32.lib gdi32.lib gdiplus.lib ole32.lib advapi32.lib
del /q build\half.* 2>nul
start "" /b cmd /c ".\build.bat natives >build\half.log 2>&1 && (echo ok>build\half.tmp) || (echo failed>build\half.tmp) & move /y build\half.tmp build\half.done >nul"
set FAILED=
for %%m in (console scripting) do call :feature %%m
call :half || set FAILED=1
if defined FAILED exit /b 1
set OBJS=build\obj\console.obj build\obj\scripting.obj build\luau.lib
cl %FLAGS% /LD core\core.cpp core\forward.cpp %OBJS% /Fe:build\dsound.dll /link /Brepro /DEF:core\dsound.def %LIBS% || exit /b 1
copy /y build\dsound.dll files\core\ >nul || exit /b 1
copy /y core\maps.txt files\core\ >nul && copy /y core\tables.json files\core\ >nul || exit /b 1
if exist files\core\lang rmdir /s /q files\core\lang
xcopy /e /i /q /y core\lang files\core\lang >nul || exit /b 1
if exist files\mods rmdir /s /q files\mods
xcopy /e /i /q /y mods files\mods >nul || exit /b 1
copy /y docs\scripting.html files\core >nul || exit /b 1
copy /y build\native\progression.dll files\mods\progression\mod.dll >nul || exit /b 1
copy /y build\native\custom-difficulty.dll files\mods\custom-difficulty\mod.dll >nul || exit /b 1
cl %FLAGS% tests\test_core.cpp %OBJS% /Fe:build\test_core.exe /link %LIBS% || exit /b 1
for %%r in (testroot testroot2) do (
  if exist build\%%r rmdir /s /q build\%%r
  xcopy /e /i /q /y files\mods build\%%r\mods >nul || exit /b 1
  xcopy /e /i /q /y examples build\%%r\mods >nul || exit /b 1
  robocopy plugins build\%%r\mods /e /xd .git src kz /xf .git .gitignore .gitattributes build.bat README.md >nul
  for %%m in (source-maps all-runners) do copy /y build\native\%%m.dll build\%%r\mods\%%m\mod.dll >nul || exit /b 1
  copy /y core\maps.txt build\%%r\ >nul || exit /b 1
)
start "" /b cmd /c ".\build\test_core.exe "%~dp0build\testroot2" 2 >build\half.log 2>&1 && (echo ok>build\half.tmp) || (echo failed>build\half.tmp) & move /y build\half.tmp build\half.done >nul"
set FAILED=
build\test_core.exe "%~dp0build\testroot" 1 || set FAILED=1
call :half || set FAILED=1
if defined FAILED exit /b 1
if "%1"=="core" exit /b 0
:launcher
dotnet build tests\launcher -c Release -o build\launchertest --nologo -v q || exit /b 1
if not exist files\core\dsound.dll (echo Run "build core" first & exit /b 1)
rem links go before the folder, or the files behind them go too
for %%l in (Engine NMRiH2\Content NMRiH2\Plugins) do if exist build\launchertest\game\%%l rmdir build\launchertest\game\%%l
if exist build\launchertest\game rmdir /s /q build\launchertest\game
if exist build\launchertest\files rmdir /s /q build\launchertest\files
xcopy /e /i /q /y files build\launchertest\files >nul || exit /b 1
echo test>build\launchertest\TESTROOT
build\launchertest\test.exe || exit /b 1
dotnet publish launcher -c Release -o build\launcher --nologo -v q || exit /b 1
rem windows won't overwrite an open launcher but lets us rename it
del /q *.exe.old 2>nul
if exist "NMRiH2 Unchained.exe" move /y "NMRiH2 Unchained.exe" "NMRiH2 Unchained.%RANDOM%.exe.old" >nul
copy /y "build\launcher\NMRiH2 Unchained.exe" . >nul || exit /b 1
echo Built "NMRiH2 Unchained.exe"
exit /b 0

rem no models or other files we have no right to share
:release
if not exist "NMRiH2 Unchained.exe" (echo Run "build" first & exit /b 1)
if exist build\release rmdir /s /q build\release
xcopy /e /i /q /y files build\release\files >nul || exit /b 1
xcopy /e /i /q /y docs build\release\docs >nul || exit /b 1
xcopy /e /i /q /y examples build\release\examples >nul || exit /b 1
for %%f in ("NMRiH2 Unchained.exe" README.md LICENSE.md) do copy /y %%f build\release\ >nul || exit /b 1
if not exist build\release\licenses mkdir build\release\licenses
copy /y third_party\luau\LICENSE.txt "build\release\licenses\Luau.txt" >nul || exit /b 1
copy /y third_party\luau\lua_LICENSE.txt "build\release\licenses\Lua.txt" >nul || exit /b 1
copy /y launcher\art\OFL.txt "build\release\licenses\Chivo Mono.txt" >nul || exit /b 1
python sdk\pack.py || exit /b 1
echo Packed "NMRiH2 Unchained.zip"
exit /b 0

rem what is committed, minus what .gitattributes keeps out, plus the dll
:plugins
if exist build\plugins rmdir /s /q build\plugins
mkdir build\plugins
for /d %%m in (plugins\*) do if exist %%m\.git call :plugin %%~nxm || exit /b 1
exit /b 0
:plugin
set "DLL="
if exist plugins\%1\src (
  mkdir build\plugins\%1
  copy /y build\native\%1.dll build\plugins\%1\mod.dll >nul || exit /b 1
  set "DLL=--add-file=../../build/plugins/%1/mod.dll"
)
git -C plugins\%1 archive --format=zip --prefix=%1/ %DLL% -o ..\..\build\plugins\%1.zip HEAD || exit /b 1
echo Packed build\plugins\%1.zip
exit /b 0

:natives
set FLAGS=/nologo /std:c++20 /O2 /W4 /EHsc /MT /DNOMINMAX /DUNICODE /D_UNICODE /utf-8 /I.
set LIBS=shlwapi.lib user32.lib gdi32.lib gdiplus.lib ole32.lib advapi32.lib
if not exist build\native mkdir build\native
for %%m in (native\progression native\custom-difficulty plugins\source-maps\src plugins\all-runners\src) do call :native %%m || exit /b 1
exit /b 0
:native
set "M=%1"
set "M=%M:native\=%"
set "M=%M:plugins\=%"
set "M=%M:\src=%"
cl %FLAGS% /Fobuild\native\%M%.obj /LD %1\mod.cpp /Fe:build\native\%M%.dll /link /Brepro %LIBS% || exit /b 1
exit /b 0
:part
if not exist build\%1%2.done (ping -n 2 127.0.0.1 >nul & goto part)
type build\%1%2.log
findstr /b ok build\%1%2.done >nul || set FAILED=1
exit /b 0
:half
if not exist build\half.done (ping -n 2 127.0.0.1 >nul & goto half)
type build\half.log
set HALF=1
findstr /b ok build\half.done >nul && set HALF=0
del /q build\half.*
if "%HALF%"=="0" exit /b 0
exit /b 1
:luau
if not exist build\luau mkdir build\luau
set LU=third_party\luau
cl /nologo /MP4 /c /std:c++20 /O2 /EHsc /MT /W0 /DNDEBUG /DNOMINMAX /utf-8 /D_CRT_SECURE_NO_WARNINGS /I%LU%\VM\include /I%LU%\VM\src /I%LU%\Compiler\include /I%LU%\Ast\include /I%LU%\Common\include /I%LU%\Bytecode\include /Fobuild\luau\ %LU%\VM\src\*.cpp %LU%\Compiler\src\*.cpp %LU%\Ast\src\*.cpp %LU%\Common\src\*.cpp %LU%\Bytecode\src\*.cpp >build\luau\log.txt || (type build\luau\log.txt & exit /b 1)
lib /nologo /out:build\luau.lib build\luau\*.obj || exit /b 1
exit /b 0
:feature
cl %FLAGS% /c /Ithird_party\luau\VM\include /Ithird_party\luau\Compiler\include /Fobuild\obj\%1.obj engine\%1\mod.cpp || (set FAILED=1& exit /b 1)
exit /b 0
