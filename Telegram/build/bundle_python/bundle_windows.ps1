param(
    [Parameter(Mandatory = $true)][string]$Info,
    [Parameter(Mandatory = $true)][string]$Stage
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path $Info)) {
    Write-Host "Python runtime info not found at $Info; skipping the bundle."
    exit 0
}

$runtime = (Get-Content -Path $Info -TotalCount 1).Trim()
if (-not $runtime -or -not (Test-Path $runtime)) {
    Write-Host "Python runtime library not found; skipping the bundle."
    exit 0
}

$item = Get-Item $runtime
$searchDirs = @($item.DirectoryName, (Split-Path $item.DirectoryName -Parent))
$dll = $null
if ($item.Extension -eq ".dll") {
    $dll = $item
} else {
    $stem = [System.IO.Path]::GetFileNameWithoutExtension($item.Name)
    foreach ($dir in $searchDirs) {
        $candidate = Get-ChildItem $dir -Filter "$stem.dll" -ErrorAction SilentlyContinue |
            Select-Object -First 1
        if ($candidate) {
            $dll = $candidate
            break
        }
    }
}
if (-not $dll) {
    Write-Host "Python DLL for $runtime was not found; skipping the bundle."
    exit 0
}

$dllDir = $dll.DirectoryName
$root = $dllDir
$lib = Join-Path $root "Lib"
if (-not (Test-Path $lib)) {
    $root = Split-Path $dllDir -Parent
    $lib = Join-Path $root "Lib"
}
if (-not (Test-Path $lib)) {
    Write-Host "Python standard library was not found next to $($dll.FullName); skipping the bundle."
    exit 0
}

Copy-Item $dll.FullName $Stage -Force
foreach ($name in @("python3.dll", "vcruntime140.dll", "vcruntime140_1.dll")) {
    $path = Join-Path $dllDir $name
    if (Test-Path $path) {
        Copy-Item $path $Stage -Force
    }
}

$dlls = Join-Path $root "DLLs"
if (Test-Path $dlls) {
    Copy-Item $dlls $Stage -Recurse -Force
}

$version = [System.IO.Path]::GetFileNameWithoutExtension($dll.Name)
$temp = Join-Path $env:TEMP "eg_python_stdlib"
if (Test-Path $temp) {
    Remove-Item $temp -Recurse -Force
}
Copy-Item $lib $temp -Recurse

foreach ($dir in @(
        "test",
        "idlelib",
        "tkinter",
        "turtledemo",
        "site-packages",
        "ensurepip",
        "lib2to3",
        "dist-packages")) {
    $path = Join-Path $temp $dir
    if (Test-Path $path) {
        Remove-Item $path -Recurse -Force
    }
}

$zip = Join-Path $Stage "$version.zip"
if (Test-Path $zip) {
    Remove-Item $zip -Force
}
Compress-Archive -Path (Join-Path $temp "*") `
    -DestinationPath $zip `
    -CompressionLevel Optimal
Remove-Item $temp -Recurse -Force

Write-Host "Bundled Python runtime $($dll.Name) and $version.zip into $Stage"
