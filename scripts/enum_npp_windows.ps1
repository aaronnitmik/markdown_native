Add-Type @"
using System;
using System.Runtime.InteropServices;
using System.Text;
public class W {
  public delegate bool EnumWindowsProc(IntPtr h, IntPtr lp);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumWindowsProc cb, IntPtr lp);
  [DllImport("user32.dll")] public static extern int GetClassName(IntPtr h, StringBuilder sb, int max);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
  [DllImport("user32.dll")] public static extern IntPtr SendMessage(IntPtr h, uint msg, IntPtr wp, IntPtr lp);
}
"@
$procs = @(Get-Process notepad++ -ErrorAction SilentlyContinue | Select-Object -ExpandProperty Id)
# Enumerate BOTH top-level and child windows of the N++ main frames
Add-Type @"
using System;
using System.Runtime.InteropServices;
using System.Text;
public class W2 {
  public delegate bool EnumWindowsProc(IntPtr h, IntPtr lp);
  [DllImport("user32.dll")] public static extern bool EnumWindows(EnumWindowsProc cb, IntPtr lp);
  [DllImport("user32.dll")] public static extern bool EnumChildWindows(IntPtr parent, EnumWindowsProc cb, IntPtr lp);
  [DllImport("user32.dll")] public static extern int GetClassName(IntPtr h, StringBuilder sb, int max);
  [DllImport("user32.dll")] public static extern bool IsWindowVisible(IntPtr h);
  [DllImport("user32.dll")] public static extern uint GetWindowThreadProcessId(IntPtr h, out uint pid);
}
"@
$tops = New-Object System.Collections.ArrayList
$cb1 = [W2+EnumWindowsProc]{ param($h, $lp)
  $pid2 = [uint32]0
  [W2]::GetWindowThreadProcessId($h, [ref]$pid2) | Out-Null
  if ($procs -contains [int]$pid2) { [void]$tops.Add($h) }
  return $true
}
[W2]::EnumWindows($cb1, [IntPtr]::Zero) | Out-Null
foreach ($t in $tops) {
  $kids = New-Object System.Collections.ArrayList
  $cb2 = [W2+EnumWindowsProc]{ param($h, $lp)
    $sb = New-Object System.Text.StringBuilder 256
    [W2]::GetClassName($h, $sb, 256) | Out-Null
    [void]$kids.Add("$($sb.ToString()) vis=$([W2]::IsWindowVisible($h))")
    return $true
  }
  [W2]::EnumChildWindows($t, $cb2, [IntPtr]::Zero) | Out-Null
  "=== top-level children ($($kids.Count)):"
  $kids | ForEach-Object { "  $_" }
}

