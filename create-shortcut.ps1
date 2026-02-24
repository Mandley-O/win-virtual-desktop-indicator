$ws = New-Object -ComObject WScript.Shell
$startupPath = [System.IO.Path]::Combine($env:APPDATA, "Microsoft\Windows\Start Menu\Programs\Startup\DesktopNameDisplay.lnk")
$sc = $ws.CreateShortcut($startupPath)
$sc.TargetPath = Join-Path $PSScriptRoot "DesktopNameDisplay.exe"
$sc.WorkingDirectory = $PSScriptRoot
$sc.Description = "Virtual Desktop Name Display"
$sc.Save()
Write-Host "Startup shortcut created at: $startupPath"
