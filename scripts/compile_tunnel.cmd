@echo off
setlocal
rem Build native WireGuardNT bridge DLL: dist\SquadTunnel.dll
cd /d "%~dp0.."

call "%VSROOT%\VC\Auxiliary\Build\vcvars64.bat" >nul || exit /b 1
if not exist build mkdir build
if not exist dist mkdir dist

cl.exe /nologo /std:c++17 /utf-8 /O2 /W3 /GS /guard:cf /MT /LD /DSODIUM_STATIC ^
    /I"deps\sodium\libsodium\include" /I"deps\wireguard-nt\include" ^
    /Fo:build\Tunnel.obj src\tunnel\Tunnel.cpp ^
    /link /OUT:dist\SquadTunnel.dll /IMPLIB:build\SquadTunnel.lib ^
    /GUARD:CF /DYNAMICBASE /NXCOMPAT ^
    "deps\sodium\libsodium\x64\Release\v143\static\libsodium.lib" advapi32.lib bcrypt.lib || exit /b 1
