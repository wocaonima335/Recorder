param(
  [int]$ColorIntervalMs = 900,
  [int]$DurationMs = 15000,
  [switch]$TopMost
)
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
$colors = @(
  [System.Drawing.Color]::Red,
  [System.Drawing.Color]::Lime,
  [System.Drawing.Color]::Blue,
  [System.Drawing.Color]::Yellow
)
$script:colorIndex = 0
$form = New-Object System.Windows.Forms.Form
$form.FormBorderStyle = [System.Windows.Forms.FormBorderStyle]::SizableToolWindow
$form.StartPosition = [System.Windows.Forms.FormStartPosition]::Manual
$form.Location = New-Object System.Drawing.Point(30, 30)
$form.Size = New-Object System.Drawing.Size(240, 220)
$form.TopMost = [bool]$TopMost
$form.ShowInTaskbar = $true
$form.Text = 'CodexColorBox'
$form.BackColor = $colors[$script:colorIndex]
$timer = New-Object System.Windows.Forms.Timer
$timer.Interval = $ColorIntervalMs
$timer.Add_Tick({
  $script:colorIndex = ($script:colorIndex + 1) % $colors.Count
  $form.BackColor = $colors[$script:colorIndex]
})
$closeTimer = New-Object System.Windows.Forms.Timer
$closeTimer.Interval = $DurationMs
$closeTimer.Add_Tick({
  $closeTimer.Stop()
  $form.Close()
})
$timer.Start()
$closeTimer.Start()
[void]$form.ShowDialog()
