Add-Type -AssemblyName System.Windows.Forms
$procs = @(Get-Process notepad++ -ErrorAction SilentlyContinue | Where-Object { $_.MainWindowHandle -ne 0 })
if ($procs.Count -eq 0) { Write-Output "no N++ window"; exit 1 }
Add-Type @"
using System;
using System.Runtime.InteropServices;
public class K2 {
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr h);
}
"@
[K2]::SetForegroundWindow($procs[0].MainWindowHandle) | Out-Null
Start-Sleep -Milliseconds 800
[System.Windows.Forms.SendKeys]::SendWait(" ")
Start-Sleep -Milliseconds 300
[System.Windows.Forms.SendKeys]::SendWait("{BS}")
Start-Sleep -Seconds 3
Get-Content "$env:APPDATA\Notepad++\plugins\config\MarkdownNative.log" | Select-String '2026-12-28' | Select-Object -Last 12 | ForEach-Object { $_.Line }
