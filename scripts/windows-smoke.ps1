# Starts the app, plays through both exercises with UI Automation and fails on a crash.
$ErrorActionPreference = 'Stop'
Set-Location (Join-Path $PSScriptRoot '..')
Add-Type -AssemblyName UIAutomationClient, UIAutomationTypes, System.Windows.Forms, System.Drawing
New-Item -ItemType Directory -Force build\screens | Out-Null

function Shot($name) {
    $b = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
    $bmp = New-Object System.Drawing.Bitmap $b.Width, $b.Height
    [System.Drawing.Graphics]::FromImage($bmp).CopyFromScreen($b.Location, [System.Drawing.Point]::Empty, $b.Size)
    $bmp.Save((Join-Path (Get-Location) "build\screens\$name.png"))
}
$app = Start-Process build\PitchTrainer.exe -PassThru
Start-Sleep 5
if ($app.HasExited) { throw "exited with $($app.ExitCode)" }
Shot '1-start'
$app.Refresh()
$window = [System.Windows.Automation.AutomationElement]::FromHandle($app.MainWindowHandle)
function Press($name) {
    $by = New-Object System.Windows.Automation.PropertyCondition ([System.Windows.Automation.AutomationElement]::NameProperty), $name
    $el = $window.FindFirst([System.Windows.Automation.TreeScope]::Descendants, $by)
    if (-not $el) { throw "no control named $name" }
    $el.GetCurrentPattern([System.Windows.Automation.InvokePattern]::Pattern).Invoke()
}
Press 'Start'; Start-Sleep 3; Shot '2-sing'
Press 'Intervals'; Start-Sleep 1
Press 'Start'; Start-Sleep 3; Shot '3-interval'
Press 'Perfect 5th'; Start-Sleep -Milliseconds 500; Shot '4-answer'
if ($app.HasExited) { throw "exited with $($app.ExitCode)" }
$app.CloseMainWindow() | Out-Null
if (-not $app.WaitForExit(5000)) { throw 'did not close' }
if ($app.ExitCode -ne 0) { throw "exited with $($app.ExitCode)" }
