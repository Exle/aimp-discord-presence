param(
  [switch]$Clean,
  [switch]$AllowDirty
)

$ErrorActionPreference = 'Stop'
# Native stderr (cmake progress lines) must not become a terminating error.
# PS 7.3+ honours this preference; PS 5.1 has no such variable and ignores it.
$PSNativeCommandUseErrorActionPreference = $false
$Repo = Split-Path -Parent $PSScriptRoot
Set-Location $Repo

$timings = [ordered]@{}
function Invoke-Phase([string]$Name, [scriptblock]$Body) {
  $sw = [System.Diagnostics.Stopwatch]::StartNew()
  Write-Host "`n=== $Name ==="
  & $Body
  $sw.Stop()
  $timings[$Name] = $sw.Elapsed
  Write-Host ("--- {0}: {1:mm\:ss\.f}" -f $Name, $sw.Elapsed)
}
function Assert-Ok([string]$What) {
  if ($LASTEXITCODE -ne 0) { throw "$What failed with exit code $LASTEXITCODE" }
}
function Get-GitOutput([string]$What, [scriptblock]$Call) {
  $raw = & $Call
  Assert-Ok $What
  $line = $raw | Select-Object -First 1
  if ($null -eq $line) { $line = '' }
  $trimmed = "$line".Trim()
  if ($trimmed -eq '') { throw "$What returned empty output" }
  return $trimmed
}

$BuildDir  = Join-Path $Repo 'build'
$DllPath   = Join-Path $Repo 'output\Release\aimp_discordPresence\x64\aimp_discordPresence.dll'
$Total     = [System.Diagnostics.Stopwatch]::StartNew()

Invoke-Phase 'preflight' {
  if (-not (Get-Command git -ErrorAction SilentlyContinue)) {
    throw 'git not found on PATH (required for dirty-tree guard and version stamp)'
  }
  $rawStatus = & git status --porcelain
  Assert-Ok 'git status --porcelain'
  $script:DirtyLines = @($rawStatus) | Where-Object { $_ -match '\S' }
  $script:IsDirty = $script:DirtyLines.Count -gt 0
  if ($script:IsDirty) {
    $firstFew = ($script:DirtyLines | Select-Object -First 5) -join '; '
    if (-not $AllowDirty) {
      throw "working tree is dirty ($($script:DirtyLines.Count) entries: $firstFew) - commit/stash changes or re-run with -AllowDirty"
    }
    Write-Warning "working tree is dirty ($($script:DirtyLines.Count) entries: $firstFew); stamped DLL will carry the -dirty suffix"
  }
}

Invoke-Phase 'configure' {
  if ($Clean -and (Test-Path $BuildDir)) {
    Remove-Item -Recurse -Force $BuildDir
    Write-Host 'clean: removed build/'
  }
  $cache = Join-Path $BuildDir 'CMakeCache.txt'
  $headFile = Join-Path $BuildDir '.release-head'
  $script:Head = Get-GitOutput 'git rev-parse HEAD (configure)' { git rev-parse HEAD }
  $configuredHead = if (Test-Path $headFile) { "$((Get-Content $headFile -Raw))".Trim() } else { '' }
  if ((-not (Test-Path $cache)) -or ($configuredHead -ne $script:Head)) {
    & cmake -B $BuildDir -A x64 -DAUTOVERSIONING=ON
    Assert-Ok 'cmake configure'
  } else {
    Write-Host 'configure: cache current for HEAD, skipping (ZERO_CHECK re-runs cmake if CMakeLists changed)'
  }
}

Invoke-Phase 'build' {
  & cmake --build $BuildDir --config Release --parallel
  Assert-Ok 'cmake build'
  if (-not (Test-Path $DllPath)) { throw "expected DLL missing: $DllPath" }
  Write-Host "dll: $DllPath"
}

Invoke-Phase 'test' {
  # Tests run through the CTest registry, the same registry CI uses.
  # No hardcoded exe list: every add_test target runs here, and
  # --no-tests=error fails the phase if the registry is empty.
  & ctest --test-dir $BuildDir -C Release --output-on-failure --no-tests=error
  Assert-Ok 'ctest (Release)'
}

Invoke-Phase 'stamp' {
  $verPath = Join-Path $Repo 'src\product.version'
  $ver = @((Get-Content $verPath) | Where-Object { $_ -match '\S' })
  if ($ver.Count -lt 3) {
    throw "src/product.version: expected at least 3 non-blank lines, found $($ver.Count)"
  }
  $buildNum = Get-GitOutput 'git rev-list --count HEAD' { git rev-list --count HEAD }
  $sha = Get-GitOutput 'git rev-parse --short HEAD' { git rev-parse --short HEAD }
  $version = "$($ver[0].Trim()).$($ver[1].Trim()).$($ver[2].Trim()).$buildNum"
  $dirtySuffix = if ($script:IsDirty) { '-dirty' } else { '' }
  $stamped = Join-Path (Split-Path $DllPath) "aimp_discordPresence-$version-$sha$dirtySuffix.dll"
  Copy-Item -Force $DllPath $stamped
  Write-Host "version: $version sha: $sha"
  if ($script:IsDirty) { Write-Host 'dirty tree: stamped name carries the -dirty suffix' }
  Write-Host "stamped: $stamped"
  $script:Head | Set-Content (Join-Path $BuildDir '.release-head') -NoNewline
  $script:StampedDll = $stamped
}

$Total.Stop()
Write-Host "`n=== timing summary ==="
foreach ($k in $timings.Keys) {
  if ($timings[$k] -is [timespan]) { Write-Host ("  {0,-10} {1:mm\:ss\.f}" -f $k, $timings[$k]) }
}
Write-Host ("  {0,-10} {1:mm\:ss\.f}" -f 'total', $Total.Elapsed)
Write-Host "`nrelease ok: $($script:StampedDll)"
