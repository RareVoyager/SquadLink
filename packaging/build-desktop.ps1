# SPDX-License-Identifier: LicenseRef-MITNC-1.0
# Run from PowerShell 7 on Windows x64. The pinned tools stay in the project cache.
param([string]$QtRoot = $env:QTDIR)
$ErrorActionPreference = 'Stop'
Push-Location -LiteralPath (Split-Path -Parent $PSScriptRoot)
try {
    $tools = Join-Path $PWD '.cache/tools/portable'
    [IO.Directory]::CreateDirectory($tools) | Out-Null
    function Get-SquadBuildTool([string]$url, [string]$sha, [string]$expected) {
        $file = Join-Path $tools ($url.Split('/')[-1])
        if (!(Test-Path -LiteralPath $file)) {
            curl.exe --fail --location --retry 2 --proto '=https' --proto-redir '=https' --output $file $url
            if ($LASTEXITCODE) { throw "Download failed $url" }
        }
        if ((Get-FileHash -LiteralPath $file).Hash -ne $sha) { throw "SHA256 mismatch $file" }
        if (!(Test-Path -LiteralPath (Join-Path $tools $expected))) {
            tar.exe -xf $file -C $tools
            if ($LASTEXITCODE) { throw "Failed to unpack $file" }
        }
    }
    Get-SquadBuildTool 'https://ziglang.org/download/0.15.2/zig-x86_64-windows-0.15.2.zip' '3a0ed1e8799a2f8ce2a6e6290a9ff22e6906f8227865911fb7ddedc3cc14cb0c' 'zig-x86_64-windows-0.15.2/zig.exe'
    Get-SquadBuildTool 'https://download.libsodium.org/libsodium/releases/libsodium-1.0.22.tar.gz' 'adbdd8f16149e81ac6078a03aca6fc03b592b89ef7b5ed83841c086191be3349' 'libsodium-1.0.22/build.zig'
    Get-SquadBuildTool 'https://github.com/indygreg/apple-platform-rs/releases/download/apple-codesign/0.29.0/apple-codesign-0.29.0-x86_64-pc-windows-msvc.zip' '54bb500e2da7a8de02fcae0f331d1cac6e6d7173b4281042ff9c528ba3159aaa' 'apple-codesign-0.29.0-x86_64-pc-windows-msvc/rcodesign.exe'
    $zig = Join-Path $tools 'zig-x86_64-windows-0.15.2/zig.exe'
    $env:ZIG_GLOBAL_CACHE_DIR = Join-Path $tools 'cache'
    $env:ZIG_LOCAL_CACHE_DIR = Join-Path $tools 'local'
    $targets = [ordered]@{'linux-amd64'='x86_64-linux-musl';'macos-arm64'='aarch64-macos.12.0';'macos-x64'='x86_64-macos.12.0'}
    foreach ($platform in $targets.Keys) {
        $prefix = Join-Path $tools $platform
        $target = $targets[$platform]
        $dir = Join-Path $PWD "build/release/portable/$platform"
        [IO.Directory]::CreateDirectory($dir) | Out-Null
        Push-Location -LiteralPath (Join-Path $tools 'libsodium-1.0.22')
        try {
            & $zig build -j6 --prefix $prefix "-Dtarget=$target" -Doptimize=ReleaseSmall -Dstatic=true -Dshared=false -Dtest=false
            if ($LASTEXITCODE) { throw "libsodium build failed for $target" }
        } finally { Pop-Location }
        $programs = [ordered]@{}
        $flags = @()
        if ($platform -eq 'linux-amd64') {
            $flags += '-static'
            $programs['squadlink-link']='src/portable/LinuxLink.cpp'
            $programs['squadlink-sync']='server/sync.cpp'
            $programs['portable-tests']='tests/PortableTests.cpp'
            $programs['fixture']='tests/PortableFixture.cpp'
        }
        foreach ($exe in $programs.Keys) {
            Write-Output "Building $exe for $target"
            & $zig c++ -target $target -std=c++20 -Os -s -Wall -Wextra -Iserver -Isrc/portable "-I$prefix/include" $programs[$exe] "$prefix/lib/libsodium.a" @flags -o "$dir/$exe"
            if ($LASTEXITCODE) { throw "Build failed for $target" }
        }
    }
    # Use the same Qt resource compiler as the Windows target.
    if (!$QtRoot -and (Test-Path -LiteralPath 'build/release/CMakeCache.txt')) {
        $item = Select-String -LiteralPath 'build/release/CMakeCache.txt' -Pattern '^Qt6_DIR:PATH=(.+)$'
        if ($item) { $QtRoot = Join-Path $item.Matches[0].Groups[1].Value '../../..' }
    }
    if (!$QtRoot) { throw 'Specify -QtRoot <Qt 6.8 installation> or set QTDIR' }
    $rcc = Join-Path $QtRoot 'bin/rcc.exe'
    if (!(Test-Path -LiteralPath $rcc)) { throw "Missing Qt resource compiler: $rcc" }
    python.exe packaging/prepare-qt.py
    if ($LASTEXITCODE) { throw 'Qt SDK preparation failed' }

    $targetMap=[ordered]@{'linux-amd64'='x86_64-linux-gnu.2.35';'macos-arm64'='aarch64-macos.12.0';'macos-x64'='x86_64-macos.12.0'}

    $mac=Join-Path $tools 'qtmac'
    $sys=Join-Path $tools 'qtlinux/sysroot'
    $qtLinux=Join-Path $sys 'usr/include/x86_64-linux-gnu/qt6'
    $libs=Join-Path $sys 'usr/lib/x86_64-linux-gnu'
    $base=Join-Path $PWD 'build/release/qt'
    $qtModules=@('QtCore','QtGui','QtWidgets')
    [IO.Directory]::CreateDirectory($base) | Out-Null
    & $rcc --no-compress -o "$base/rcc.cpp" resources/resources.qrc
    if ($LASTEXITCODE) { throw 'Qt resource compiler failed' }
    foreach ($platform in $targetMap.Keys) {
        $target=$targetMap[$platform]
        $qtFlags=@('-target',$target,'-std=c++20','-fPIC','-O1','-DNDEBUG','-DQT_NO_DEBUG','-DQT_WIDGETS_LIB','-DQT_CORE_LIB','-DQT_GUI_LIB','-Wno-deprecated-declarations','-Iserver','-Isrc/core','-Isrc/ui','-Isrc/portable','-I.')
        if($platform -like 'macos-*'){
         $qtFlags+=@('-isystem',"$mac/include",'-isystem',"$tools/$platform/include")
         foreach($m in $qtModules){$qtFlags+='-isystem';$qtFlags+="$mac/include/$m"}
         $qtLibs=@("$mac/$platform/QtWidgets.dylib","$mac/$platform/QtGui.dylib","$mac/$platform/QtCore.dylib","$tools/$platform/lib/libsodium.a",'-Wl,-headerpad_max_install_names','-Wl,-rpath,@executable_path/../Frameworks')
        }else{
         $qtFlags+=@('-nostdinc++','-isystem',"$sys/usr/include/c++/12",'-isystem',"$sys/usr/include/x86_64-linux-gnu/c++/12",'-isystem',"$qtLinux",'-idirafter',"$sys/usr/include/x86_64-linux-gnu",'-idirafter',"$sys/usr/include")
         foreach($m in $qtModules){$qtFlags+='-isystem';$qtFlags+="$qtLinux/$m"}
         $qtLibs=@('-nostdlib++',"$libs/libQt6Widgets.so","$libs/libQt6Gui.so","$libs/libQt6Core.so","$libs/libstdc++.so","$libs/libgcc_s.so.1","$libs/libsodium.a",'-Wl,--allow-shlib-undefined')
        }
        $out=Join-Path $base $platform
        [IO.Directory]::CreateDirectory($out)|Out-Null

        $uiSources=@('src/core/Model.cpp','src/core/LobbyCode.cpp','src/portable/QtProfile.cpp','src/ui/Window.cpp',
                     'src/ui/GamePanel.cpp','src/ui/RoomService.cpp','src/ui/RoomAdmin.cpp',
                     'src/ui/HostDialog.cpp','src/ui/HostSync.cpp','src/ui/MemberDialog.cpp',
                     'src/portable/DesktopLink.cpp','src/ui/UnlockDialog.cpp','build/release/qt/rcc.cpp')
        $clientSources=$uiSources+@('src/portable/App.cpp','src/ui/Main.cpp')
        & $zig c++ @qtFlags @clientSources -s @qtLibs -o "$out/squadlink"
        if($LASTEXITCODE){throw "Qt client build failed for $platform"}
        if($platform -eq 'linux-amd64'){
            & $zig c++ @qtFlags @uiSources tests/QtDesktopTests.cpp @qtLibs -o "$out/QtDesktopTests"
            if($LASTEXITCODE){throw 'Qt test build failed'}
        }
    }
    python.exe packaging/package-desktop.py --rcodesign "$tools/apple-codesign-0.29.0-x86_64-pc-windows-msvc/rcodesign.exe"
    if ($LASTEXITCODE) { throw 'Packaging failed' }
    python.exe tests/VerifyDesktopPackages.py
    if ($LASTEXITCODE) { throw 'Package verification failed' }
} finally { Pop-Location }
