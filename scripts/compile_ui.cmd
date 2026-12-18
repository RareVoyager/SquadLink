@echo off
setlocal
rem Build Qt 6 Widgets desktop executable: dist\SquadLink.exe
cd /d "%~dp0.."

call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
set "PATH=%QTROOT%\bin;%PATH%"
set "I=%QTROOT%\include"
set "L=%QTROOT%\lib"

rcc.exe resources\resources.qrc -o build\resources.cpp || exit /b 1
rc.exe /nologo /fo build\app.res resources\app.rc || exit /b 1

cl.exe /nologo /EHsc /permissive- /Zc:__cplusplus /O2 /DNDEBUG /DQT_NO_DEBUG ^
    /DUNICODE /D_UNICODE /DQT_WIDGETS_LIB /DQT_GUI_LIB /DQT_CORE_LIB /MD /utf-8 /std:c++17 ^
    /I"%I%" /I"%I%\QtCore" /I"%I%\QtGui" /I"%I%\QtWidgets" /Ibuild /Fo:build\ ^
    src\ui\Main.cpp build\resources.cpp ^
    /link /SUBSYSTEM:WINDOWS /OPT:REF /OPT:ICF /LIBPATH:"%L%" ^
    /OUT:dist\SquadLink.exe build\app.res ^
    Qt6Widgets.lib Qt6Gui.lib Qt6Core.lib Qt6EntryPoint.lib crypt32.lib user32.lib shell32.lib || exit /b 1

windeployqt.exe --release --no-compiler-runtime --no-translations --no-opengl-sw ^
    --no-system-d3d-compiler --no-system-dxc-compiler --no-ffmpeg ^
    --skip-plugin-types generic,networkinformation,tls,iconengines ^
    --exclude-plugins qgif,qjpeg,qsvg --no-patchqt dist\SquadLink.exe || exit /b 1
