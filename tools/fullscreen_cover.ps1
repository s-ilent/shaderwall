<#
Fullscreen occlusion test presenter.

Creates one opaque borderless fullscreen window on the primary monitor so the
wallpaper's occlusion pause can be exercised. The window is deliberately NOT a
tool window, not layered and not transparent, because swocclusion::opaque_candidate
rejects those styles as valid occluders.

Run it from a terminal, leave it up while the wallpaper is running, then press
Escape or close it with Alt+F4. Windows may refuse to hand focus to a process
started in the background, so start this from a window you can click.

    powershell -ExecutionPolicy Bypass -File tools\fullscreen_cover.ps1
#>
param(
    [int]$Seconds = 0,
    [ValidateSet('primary', 'secondary')][string]$Monitor = 'primary'
)
Add-Type -AssemblyName System.Windows.Forms
Add-Type -AssemblyName System.Drawing
$screens = [System.Windows.Forms.Screen]::AllScreens
$screen = if ($Monitor -eq 'primary') { [System.Windows.Forms.Screen]::PrimaryScreen }
          elseif ($screens.Count -gt 1) { ($screens | Where-Object { $_ -ne [System.Windows.Forms.Screen]::PrimaryScreen } | Select-Object -First 1) }
          else { [System.Windows.Forms.Screen]::PrimaryScreen }
$form = New-Object System.Windows.Forms.Form
$form.FormBorderStyle = 'None'
$form.StartPosition = 'Manual'
$form.Bounds = $screen.Bounds
$form.BackColor = 'Black'
$form.ShowInTaskbar = $true
$form.Text = 'ShaderWall occlusion cover'
$form.KeyPreview = $true
$form.Add_KeyDown({ if ($_.KeyCode -eq 'Escape') { $form.Close() } })
$form.Show()
$form.Activate()
$deadline = if ($Seconds -gt 0) { [DateTime]::UtcNow.AddSeconds($Seconds) } else { [DateTime]::MaxValue }
while (-not $form.IsDisposed -and [DateTime]::UtcNow -lt $deadline) {
    [System.Windows.Forms.Application]::DoEvents()
    Start-Sleep -Milliseconds 50
}
if (-not $form.IsDisposed) { $form.Close() }
Write-Output 'cover closed'
