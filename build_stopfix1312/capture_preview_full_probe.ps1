Add-Type -AssemblyName System.Drawing
Add-Type @"
using System;
using System.Runtime.InteropServices;
public static class Win32 {
  [DllImport("user32.dll", SetLastError=true)] public static extern bool EnumWindows(EnumWindowsProc lpEnumFunc, IntPtr lParam);
  public delegate bool EnumWindowsProc(IntPtr hWnd, IntPtr lParam);
  [DllImport("user32.dll", SetLastError=true)] public static extern int GetWindowText(IntPtr hWnd, System.Text.StringBuilder text, int count);
  [DllImport("user32.dll", SetLastError=true)] public static extern bool IsWindowVisible(IntPtr hWnd);
  [DllImport("user32.dll", SetLastError=true)] public static extern uint GetWindowThreadProcessId(IntPtr hWnd, out uint processId);
  [DllImport("user32.dll", SetLastError=true)] public static extern bool GetWindowRect(IntPtr hWnd, out RECT rect);
  public struct RECT { public int Left; public int Top; public int Right; public int Bottom; }
}
"@
function Capture-HashSamples([Win32+RECT]$Rect, [string]$ArtifactDir, [string]$Prefix, [int]$SampleCount, [int]$SampleIntervalMs) {
  New-Item -ItemType Directory -Path $ArtifactDir -Force | Out-Null
  Get-ChildItem $ArtifactDir -Filter ("{0}-*.png" -f $Prefix) -ErrorAction SilentlyContinue | Remove-Item -Force
  $samples = @()
  for ($index = 1; $index -le $SampleCount; $index++) {
    $shot = Join-Path $ArtifactDir ("{0}-{1}.png" -f $Prefix, $index)
    Save-Crop $Rect $shot
    $hash = (Get-FileHash $shot -Algorithm MD5).Hash
    $samples += [pscustomobject]@{
      Index = $index
      Hash = $hash
      Path = $shot
    }
    if ($index -lt $SampleCount) {
      Start-Sleep -Milliseconds $SampleIntervalMs
    }
  }
  return $samples
}
function Write-HashSeriesReport([string]$Label, $Samples, [int]$StartupPairsToIgnore) {
  foreach ($sample in $Samples) {
    Write-Host ("{0}_hash_{1}={2}" -f $Label, $sample.Index, $sample.Hash)
  }

  $changedPairs = 0
  $changedPairsAfterStartup = 0
  for ($index = 1; $index -lt $Samples.Count; $index++) {
    $changed = $Samples[$index - 1].Hash -ne $Samples[$index].Hash
    if ($changed) {
      $changedPairs++
      if ($index -gt $StartupPairsToIgnore) {
        $changedPairsAfterStartup++
      }
    }
    Write-Host ("{0}_change_{1}_{2}={3}" -f $Label, $Samples[$index - 1].Index, $Samples[$index].Index, $changed)
  }

  $uniqueHashes = @($Samples.Hash | Select-Object -Unique).Count
  $postStartupSamples = @($Samples | Select-Object -Skip $StartupPairsToIgnore)
  $postStartupUniqueHashes = @($postStartupSamples.Hash | Select-Object -Unique).Count
  $hasSustainedUpdates = ($changedPairsAfterStartup -ge 2) -or ($postStartupUniqueHashes -ge 3)

  Write-Host ("{0}_startup_pairs_ignored={1}" -f $Label, $StartupPairsToIgnore)
  Write-Host ("{0}_changed_pairs={1}" -f $Label, $changedPairs)
  Write-Host ("{0}_changed_pairs_after_startup={1}" -f $Label, $changedPairsAfterStartup)
  Write-Host ("{0}_unique_hashes={1}" -f $Label, $uniqueHashes)
  Write-Host ("{0}_unique_hashes_after_startup={1}" -f $Label, $postStartupUniqueHashes)
  Write-Host ("{0}_has_sustained_updates={1}" -f $Label, [bool]$hasSustainedUpdates)
}
function Get-AppWindow([int]$ProcessId) {
  $script:result = $null
  $script:candidates = @()
  $delegate = [Win32+EnumWindowsProc]{
    param($hWnd, $lParam)
    [uint32]$windowProcessId = 0
    [void][Win32]::GetWindowThreadProcessId($hWnd, [ref]$windowProcessId)
    if ($windowProcessId -ne $ProcessId) { return $true }
    $sb = New-Object System.Text.StringBuilder 256
    [void][Win32]::GetWindowText($hWnd, $sb, $sb.Capacity)
    $title = $sb.ToString()
    $rect = New-Object 'Win32+RECT'
    if (-not [Win32]::GetWindowRect($hWnd, [ref]$rect)) { return $true }
    $width = $rect.Right - $rect.Left
    $height = $rect.Bottom - $rect.Top
    $visible = [Win32]::IsWindowVisible($hWnd)
    $candidate = [pscustomobject]@{
      Handle = ('0x{0:X}' -f $hWnd.ToInt64())
      Title = $title
      Visible = $visible
      Width = $width
      Height = $height
      Area = $width * $height
      Rect = $rect
    }
    $script:candidates += $candidate
    if ($visible -and $width -ge 320 -and $height -ge 240) {
      $script:result = $candidate
      return $false
    }
    return $true
  }
  [void][Win32]::EnumWindows($delegate, [IntPtr]::Zero)
  if ($script:result) { return $script:result }
  return $script:candidates |
    Sort-Object -Property @{ Expression = 'Visible'; Descending = $true }, @{ Expression = 'Area'; Descending = $true } |
    Select-Object -First 1
}

function Wait-AppWindow([int]$ProcessId, [int]$TimeoutMs = 12000, [int]$PollMs = 250) {
  $deadline = (Get-Date).AddMilliseconds($TimeoutMs)
  $lastCandidate = $null
  while ((Get-Date) -lt $deadline) {
    $candidate = Get-AppWindow -ProcessId $ProcessId
    if ($candidate) {
      if ($candidate.Visible -and $candidate.Width -ge 320 -and $candidate.Height -ge 240) {
        return $candidate
      }
      $lastCandidate = $candidate
    }
    Start-Sleep -Milliseconds $PollMs
  }
  if ($lastCandidate) {
    Write-Host ("window candidate timeout: handle={0} title='{1}' visible={2} size={3}x{4}" -f $lastCandidate.Handle, $lastCandidate.Title, $lastCandidate.Visible, $lastCandidate.Width, $lastCandidate.Height)
  }
  return $null
}
function Save-Crop($rect, $path) {
  $width = $rect.Right - $rect.Left
  $height = $rect.Bottom - $rect.Top
  $bmp = New-Object System.Drawing.Bitmap $width, $height
  $g = [System.Drawing.Graphics]::FromImage($bmp)
  $g.CopyFromScreen($rect.Left, $rect.Top, 0, 0, $bmp.Size)
  $bmp.Save($path, [System.Drawing.Imaging.ImageFormat]::Png)
  $g.Dispose(); $bmp.Dispose()
}
function Get-PreviewCropRect($windowRect) {
  $windowWidth = $windowRect.Right - $windowRect.Left
  $windowHeight = $windowRect.Bottom - $windowRect.Top
  $rect = New-Object 'Win32+RECT'
  $rect.Left = $windowRect.Left + [int]($windowWidth * 0.52)
  $rect.Top = $windowRect.Top + [int]($windowHeight * 0.42)
  $rect.Right = $windowRect.Left + [int]($windowWidth * 0.82)
  $rect.Bottom = $windowRect.Top + [int]($windowHeight * 0.72)
  return $rect
}

$sampleCount = 6
$sampleIntervalMs = 950
$startupPairsToIgnore = 1
$artifactDir = 'build_stopfix1312\\preview-probe-artifacts'
$logPath = 'build_stopfix1312\\bandicam.log'
if (Test-Path $logPath) { Remove-Item $logPath -Force }
$overlay = Start-Process powershell -WindowStyle Hidden -ArgumentList '-ExecutionPolicy','Bypass','-File','build_stopfix1312\\preview_overlay_full.ps1' -PassThru
$env:BANDICAM_AUTOTEST_SCENARIO='start_then_open_screen_only'
$env:BANDICAM_AUTOTEST_QUIT_MS='9000'
$proc = Start-Process 'build_stopfix1312\\appbandicam.exe' -WorkingDirectory 'build_stopfix1312' -PassThru
try {
  $win = Wait-AppWindow -ProcessId $proc.Id -TimeoutMs 12000 -PollMs 250
  if (-not $win) { throw 'window not found' }
  Write-Host ("window_found handle={0} title='{1}' size={2}x{3}" -f $win.Handle, $win.Title, $win.Width, $win.Height)
  $crop = Get-PreviewCropRect $win.Rect
  $samples = Capture-HashSamples -Rect $crop -ArtifactDir $artifactDir -Prefix 'preview-full' -SampleCount $sampleCount -SampleIntervalMs $sampleIntervalMs
  Write-HashSeriesReport -Label 'full' -Samples $samples -StartupPairsToIgnore $startupPairsToIgnore
}
finally {
  if (-not $proc.HasExited) { $proc.WaitForExit(12000) | Out-Null; if (-not $proc.HasExited) { $proc.Kill(); $proc.WaitForExit() } }
  if (-not $overlay.HasExited) { $overlay.WaitForExit(8000) | Out-Null; if (-not $overlay.HasExited) { $overlay.Kill(); $overlay.WaitForExit() } }
  Remove-Item Env:BANDICAM_AUTOTEST_SCENARIO -ErrorAction SilentlyContinue
  Remove-Item Env:BANDICAM_AUTOTEST_QUIT_MS -ErrorAction SilentlyContinue
}
