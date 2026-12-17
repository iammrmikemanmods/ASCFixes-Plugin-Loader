@echo off
setlocal
cd /d "%~dp0"
where cl >nul 2>nul
if errorlevel 1 (
 for /f "usebackq tokens=*" %%i in (`"%ProgramFiles(x86)%\Microsoft Visual Studio\Installer\vswhere.exe" -latest -products * -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath`) do call "%%i\VC\Auxiliary\Build\vcvars64.bat"
)
where cl >nul || exit /b 1
if not exist work mkdir work
if not exist release\ACSFixes\plugins mkdir release\ACSFixes\plugins
set opts=/nologo /utf-8 /std:c++17 /EHsc /MT /O2 /W4 /DNDEBUG /DUNICODE /D_UNICODE /DNOMINMAX /DWIN32_LEAN_AND_MEAN /DIMGUI_IMPL_WIN32_DISABLE_GAMEPAD /Iinclude /Ivendor\imgui /Fowork\
set linkflags=/INCREMENTAL:NO /DYNAMICBASE /NXCOMPAT /OPT:REF /OPT:ICF
if /i "%~1"=="tests" goto :tests
cl %opts% /LD src\bootstrap\boot.cpp bcrypt.lib /Fe:release\version.dll /link %linkflags% /DEF:src\bootstrap\version.def /IMPLIB:work\version.lib || exit /b 1
set gui=work\imgui.obj work\imgui_draw.obj work\imgui_tables.obj work\imgui_widgets.obj work\imgui_impl_dx11.obj work\imgui_impl_win32.obj
if /i "%~1"=="quick" if exist work\imgui.lib goto :core
cl %opts% /MP4 /c vendor\imgui\*.cpp || exit /b 1
lib /nologo /out:work\imgui.lib %gui% || exit /b 1
:core
if /i "%~1"=="vendor" exit /b 0
cl %opts% /LD /MP4 src\loader\*.cpp work\imgui.lib d3d11.lib dxgi.lib user32.lib /Fe:release\ACSFixes\ACSFixes-PluginLoader.dll /link %linkflags% /IMPLIB:work\loader.lib || exit /b 1
cl %opts% /LD src\plugin\ACSFixes.cpp user32.lib /Fe:release\ACSFixes\plugins\ACSFixes.dll /link %linkflags% /IMPLIB:work\fixes.lib || exit /b 1
copy /y config\loader.ini release\ACSFixes\loader.ini >nul || exit /b 1
copy /y vendor\imgui\LICENSE.txt release\ACSFixes\ImGui-LICENSE.txt >nul || exit /b 1
if /i "%~1"=="build-only" exit /b 0
:tests
call tests\run.cmd || exit /b 1
