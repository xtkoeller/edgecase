param(
    [string]$Version = "0.9.0",
    [string]$DefaultServer = "127.0.0.1:7777",
    [string]$ManifestUrl = "https://github.com/xtkoeller/edgecase/releases/latest/download/manifest.json",
    [string]$BuildDir = "build_win64_pkg",
    [string]$OutDir = "dist",
    [string]$ReuseDepsDir = "",
    [switch]$CleanBuildDir
)

$ErrorActionPreference = 'Stop'
$RepoRoot = (Resolve-Path (Join-Path $PSScriptRoot '..\..')).Path
$BuildPath = if ([System.IO.Path]::IsPathRooted($BuildDir)) { $BuildDir } else { Join-Path $RepoRoot $BuildDir }
$OutPath = if ([System.IO.Path]::IsPathRooted($OutDir)) { $OutDir } else { Join-Path $RepoRoot $OutDir }
$CleanVer = $Version.TrimStart('v', 'V')

if ($CleanBuildDir -and (Test-Path $BuildPath)) {
    Remove-Item -Recurse -Force $BuildPath
}

$cmakeArgs = @(
    '-S', $RepoRoot,
    '-B', $BuildPath,
    '-DEDGECASE_BUILD_APP=ON',
    '-DEDGECASE_BUILD_STUDIO=OFF',
    '-DEDGECASE_STATIC_MSVC_RUNTIME=ON',
    "-DEDGECASE_APP_VERSION=$CleanVer",
    "-DEDGECASE_DEFAULT_SERVER=$DefaultServer",
    "-DEDGECASE_UPDATE_MANIFEST_URL=$ManifestUrl"
)

if (-not [string]::IsNullOrWhiteSpace($ReuseDepsDir)) {
    $depsFull = if ([System.IO.Path]::IsPathRooted($ReuseDepsDir)) { $ReuseDepsDir } else { Join-Path $RepoRoot $ReuseDepsDir }
    if (Test-Path $depsFull) {
        $sdlSrc = Get-ChildItem $depsFull -Directory | Where-Object { $_.Name -like 'sdl3-src*' } | Select-Object -First 1
        $imguiSrc = Get-ChildItem $depsFull -Directory | Where-Object { $_.Name -like 'imgui-src*' } | Select-Object -First 1
        $jsonSrc = Get-ChildItem $depsFull -Directory | Where-Object { $_.Name -like 'nlohmann_json-src*' } | Select-Object -First 1
        if ($sdlSrc) { $cmakeArgs += "-DFETCHCONTENT_SOURCE_DIR_SDL3=$($sdlSrc.FullName)" }
        if ($imguiSrc) { $cmakeArgs += "-DFETCHCONTENT_SOURCE_DIR_IMGUI=$($imguiSrc.FullName)" }
        if ($jsonSrc) { $cmakeArgs += "-DFETCHCONTENT_SOURCE_DIR_NLOHMANN_JSON=$($jsonSrc.FullName)" }
    }
}

Write-Host "[package_win64] Configuring Edgecase v$CleanVer (Player Client, static /MT)..."
& cmake @cmakeArgs
if ($LASTEXITCODE -ne 0) { exit $LASTEXITCODE }

Write-Host "[package_win64] Building Release edgecase_app..."
$buildOut = & cmake --build $BuildPath --config Release --target edgecase_app -- /m 2>&1
$buildEc = $LASTEXITCODE
$projWarns = ($buildOut | Select-String -Pattern 'warning\s+[A-Z0-9]+:' | Where-Object { $_ -notmatch '_deps' })
Write-Host "[package_win64] BUILD_EC=$buildEc PROJECT_WARNINGS=$($projWarns.Count)"
if ($projWarns.Count -gt 0) {
    $projWarns | ForEach-Object { Write-Host $_ }
    exit 1
}
if ($buildEc -ne 0) {
    $buildOut | Select-Object -Last 40 | ForEach-Object { Write-Host $_ }
    exit $buildEc
}

$exePath = Join-Path $BuildPath 'Release\edgecase_app.exe'
if (-not (Test-Path $exePath)) {
    Write-Error "Expected binary missing at $exePath"
    exit 1
}

New-Item -ItemType Directory -Force -Path $OutPath | Out-Null
$stageDir = Join-Path $OutPath "stage-win64-$CleanVer"
if (Test-Path $stageDir) { Remove-Item -Recurse -Force $stageDir }
New-Item -ItemType Directory -Force -Path $stageDir | Out-Null

Copy-Item -LiteralPath $exePath -Destination (Join-Path $stageDir 'edgecase_app.exe')

$readme = @"
Edgecase v$CleanVer (Windows x64 Player Client)
===============================================

How to Play:
1. Extract this entire zip into a writable folder (e.g. Desktop\Edgecase).
2. Double-click edgecase_app.exe.
   Note: Because indie builds are unsigned, Windows SmartScreen may show a
   one-time warning. Click "More info" -> "Run anyway".
3. Press ESC (or click Play Online) to open the Online Browser, sign in or register
   your account, browse open games, and play 2-6P rollback matches!

Controls & Settings:
- Gamepads work plug-and-play (SDL3). Keyboard & controller bindings can be
  remapped anytime from the Controls menu.
- Your controls, server address, and saved login live in %APPDATA%\Edgecase\Edgecase
  so automatic updates never overwrite your settings.

Updates:
- Edgecase checks for updates automatically on launch. When a new version is
  out, open the Online menu and click "Update & Restart".
"@
Set-Content -LiteralPath (Join-Path $stageDir 'README.txt') -Value $readme -Encoding UTF8

$zipName = "Edgecase-$CleanVer-windows-x64.zip"
$zipPath = Join-Path $OutPath $zipName
if (Test-Path $zipPath) { Remove-Item -Force $zipPath }
Compress-Archive -Path (Join-Path $stageDir '*') -DestinationPath $zipPath -Force
Remove-Item -Recurse -Force $stageDir

$hash = (Get-FileHash -LiteralPath $zipPath -Algorithm SHA256).Hash.ToLowerInvariant()
Write-Host "[package_win64] Packaged: $zipPath"
Write-Host "[package_win64] SHA256:   $hash"
