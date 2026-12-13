param(
    [Parameter(Mandatory = $true)][string]$Info,
    [Parameter(Mandatory = $true)][string]$Stage
)

$ErrorActionPreference = "Stop"

if (-not (Test-Path $Info)) {
    Write-Host "Python runtime info not found at $Info; skipping the bundle."
    exit 0
}

$lines = Get-Content -Path $Info
$runtime = if ($lines.Count -ge 1) { $lines[0].Trim() } else { "" }
$stdlib = if ($lines.Count -ge 2) { $lines[1].Trim() } else { "" }

if (-not $runtime -or -not $stdlib -or -not (Test-Path $stdlib)) {
    Write-Host "Python runtime or standard library is missing; skipping the bundle."
    exit 0
}

$dllPath = $runtime
if ([System.IO.Path]::GetExtension($dllPath) -ne ".dll") {
    $candidate = [System.IO.Path]::ChangeExtension($dllPath, ".dll")
    if (Test-Path $candidate) {
        $dllPath = $candidate
    } else {
        $match = Get-ChildItem ([System.IO.Path]::GetDirectoryName($dllPath)) `
            -Filter "python3*.dll" |
            Where-Object { $_.Name -match '^python3\d+\.dll$' } |
            Select-Object -First 1
        if (-not $match) {
            Write-Host "No Python DLL found near $runtime; skipping the bundle."
            exit 0
        }
        $dllPath = $match.FullName
    }
}

$dll = Get-Item $dllPath
$dllDir = $dll.DirectoryName
Copy-Item $dll.FullName $Stage -Force

foreach ($name in @("python3.dll", "vcruntime140.dll", "vcruntime140_1.dll")) {
    $path = Join-Path $dllDir $name
    if (Test-Path $path) {
        Copy-Item $path $Stage -Force
    }
}

$dlls = Join-Path $dllDir "DLLs"
if (Test-Path $dlls) {
    Copy-Item $dlls $Stage -Recurse -Force
}

$version = [System.IO.Path]::GetFileNameWithoutExtension($dll.Name)
$temp = Join-Path $env:TEMP "eg_python_stdlib"
if (Test-Path $temp) {
    Remove-Item $temp -Recurse -Force
}
Copy-Item $stdlib $temp -Recurse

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
