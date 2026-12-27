# Build the native front end from an existing Windows dependency cache.
# Example: .\nova\win-setup\build-local-windows.ps1 -MacRoot C:\src\nova-macos
# Rime (include\rime_api.h and lib64\rime.lib) must already be staged.
[CmdletBinding()]
param(
    [Parameter(Mandatory)][string] $MacRoot,
    [string] $DependencyRoot = "$PSScriptRoot\..\..\build\nova-upstream",
    [string] $PlatformToolset,
    [string] $VCToolsVersion,
    [string] $WindowsSDKVersion
)

$ErrorActionPreference = 'Stop'
$root = (Resolve-Path "$PSScriptRoot\..\..").Path
$cache = (Resolve-Path -LiteralPath $DependencyRoot).Path
$shared = (Resolve-Path -LiteralPath $MacRoot).Path
$config = @{}
foreach ($line in Get-Content -LiteralPath "$PSScriptRoot\versions.bat") {
    if ($line -match '^set "([A-Z_]+)=(.*)"$') { $config[$Matches[1]] = $Matches[2] }
}
$version = [version] $config.FILE_VERSION
if ($version.Revision -lt 0) { throw 'FILE_VERSION must have four numeric components.' }
$boost = Join-Path $cache ('boost\boost-' + $config.BOOST_VER.Replace('_', '.'))
$locator = "${env:ProgramFiles(x86)}\Microsoft Visual Studio\Installer\vswhere.exe"
$vs = & $locator -latest -products '*' -requires Microsoft.VisualStudio.Component.VC.Tools.x86.x64 -property installationPath
if (!$vs) { throw 'Visual Studio C++ tools missing.' }
$msbuild = "$vs\MSBuild\Current\Bin\MSBuild.exe"
if (!$PlatformToolset) {
    $PlatformToolset = $config.PLATFORM_TOOLSET
    if (Test-Path "$vs\MSBuild\Microsoft\VC\*\Platforms\x64\PlatformToolsets\v145") {
        $PlatformToolset = 'v145'
    }
}
if (!$WindowsSDKVersion) {
    $kits = "${env:ProgramFiles(x86)}\Windows Kits\10\Include"
    $WindowsSDKVersion = $config.SDKVER
    if (!(Test-Path "$kits\$WindowsSDKVersion\um\windows.h")) {
        # Prefer the closest newer SDK if the pinned release is unavailable.
        $installed = @(Get-ChildItem -Directory $kits |
            Where-Object { Test-Path "$($_.FullName)\um\windows.h" } |
            Sort-Object { [version] $_.Name })
        if (!$installed.Count) { throw 'Windows SDK headers missing.' }
        $WindowsSDKVersion = $installed |
            Where-Object { [version] $_.Name -ge [version] $config.SDKVER } |
            Select-Object -First 1 -ExpandProperty Name
        if (!$WindowsSDKVersion) { $WindowsSDKVersion = $installed[-1].Name }
    }
}
$atl = "$cache\atl\Headers\Contents\VC\Tools\MSVC"
if (!$VCToolsVersion -and (Test-Path $atl)) {
    $VCToolsVersion = Get-ChildItem -Directory $atl |
        Where-Object { Test-Path "$vs\VC\Tools\MSVC\$($_.Name)" } |
        Sort-Object { [version] $_.Name } | Select-Object -Last 1 -ExpandProperty Name
}
foreach ($path in @("$root\lib64\rime.lib", "$root\include\rime_api.h", "$boost\boost\version.hpp", $msbuild)) {
    if (!(Test-Path -LiteralPath $path)) { throw "Missing $path" }
}

function Copy-ChangedFile([string] $Source, [string] $Target) {
    if (!(Test-Path -LiteralPath $Target) -or
        (Get-FileHash -LiteralPath $Source).Hash -ne (Get-FileHash -LiteralPath $Target).Hash) {
        Copy-Item -LiteralPath $Source -Destination $Target
    }
}

# Patch a generated copy so the shared checkout remains untouched.
$stage = "$root\build\native-frontend"
foreach ($area in 'src','include') {
    New-Item -ItemType Directory -Path "$stage\nova-ui\$area","$root\nova-ui\$area" -Force | Out-Null
    Get-ChildItem -File "$shared\nova-ui\$area" | Where-Object { $_.Extension -in '.cc','.h' } |
        Copy-Item -Destination "$stage\nova-ui\$area"
}
git -C $root apply --directory=build/native-frontend/nova-ui "$PSScriptRoot\nova-ui-windows.patch"
if ($LASTEXITCODE) { throw 'The Windows UI patch did not apply.' }
foreach ($area in 'src','include') {
    foreach ($file in Get-ChildItem -File "$stage\nova-ui\$area") {
        Copy-ChangedFile $file.FullName "$root\nova-ui\$area\$($file.Name)"
    }
}
Copy-ChangedFile "$PSScriptRoot\inc\afxres.h" "$root\include\afxres.h"
$config.BOOST_ROOT = [System.Security.SecurityElement]::Escape($boost)
$config.NOVA_APP_VERSION = $version.ToString()
$props = Get-Content -Raw -LiteralPath "$root\weasel.props.template"
foreach ($key in $config.Keys) { $props = $props.Replace('$' + $key, $config[$key]) }
Set-Content "$stage\weasel.props" -Value $props -NoNewline -Encoding UTF8
Copy-ChangedFile "$stage\weasel.props" "$root\weasel.props"

foreach ($platform in 'x64','Win32') {
    $arch = if ($platform -eq 'x64') { 'x64' } else { 'x86' }
    $bits = if ($platform -eq 'x64') { '64' } else { '32' }
    $projects = if ($platform -eq 'x64') { 'weasel.sln' } else {
        'WeaselTSF\WeaselTSF.vcxproj','WeaselSetup\WeaselSetup.vcxproj'
    }
    $includes = "$atl\$VCToolsVersion\atlmfc\include"
    $libraries = "$cache\atl\$arch\Contents\VC\Tools\MSVC\$VCToolsVersion\atlmfc\lib\$arch;$boost\stage$bits\lib"
    $extra = @"
<Project xmlns="http://schemas.microsoft.com/developer/msbuild/2003">
  <ItemDefinitionGroup>
    <ClCompile><AdditionalIncludeDirectories>$([Security.SecurityElement]::Escape($includes));%(AdditionalIncludeDirectories)</AdditionalIncludeDirectories></ClCompile>
    <Link><AdditionalLibraryDirectories>$([Security.SecurityElement]::Escape($libraries));%(AdditionalLibraryDirectories)</AdditionalLibraryDirectories></Link>
  </ItemDefinitionGroup>
</Project>
"@
    Set-Content "$stage\local$bits.props" -Value $extra -Encoding UTF8
    $options = @('/nologo','/v:minimal','/m:4','/t:Build','/p:Configuration=Release',
        "/p:Platform=$platform", "/p:PlatformToolset=$PlatformToolset",
        "/p:WindowsTargetPlatformVersion=$WindowsSDKVersion",
        "/p:ForceImportBeforeCppTargets=$stage\local$bits.props")
    if ($VCToolsVersion) { $options += "/p:VCToolsVersion=$VCToolsVersion" }
    if ($platform -eq 'Win32') { $options += "/p:SolutionDir=$root/" }
    foreach ($project in $projects) {
        & $msbuild "$root\$project" @options
        if ($LASTEXITCODE) { throw "Build failed for $project ($platform)" }
    }
}

foreach ($binary in 'NovaServer.exe','WeaselDeployer.exe','NovaPlugins.exe','weaselx64.dll','weasel.dll','WeaselSetup.exe') {
    $info = (Get-Item -LiteralPath "$root\output\$binary").VersionInfo
    if ($info.FileVersion -ne $version.ToString() -or $info.ProductVersion -ne $config.PRODUCT_VERSION) {
        throw "Unexpected version for $binary ($($info.FileVersion) / $($info.ProductVersion))"
    }
    Write-Output "$binary $($info.FileVersion)"
}
