# SPDX-License-Identifier: GPL-3.0-only
# For the hosted CI: starts the packaged editor in a real window and keeps
# pictures of the screen. Fails when the program ends by itself.
param([string]$Package, [string]$Pictures)
New-Item -ItemType Directory -Force $Pictures | Out-Null
Add-Type -AssemblyName System.Windows.Forms, System.Drawing
Add-Type @"
using System; using System.Runtime.InteropServices;
public static class Mouse {
  [DllImport("user32.dll")] public static extern bool SetCursorPos(int x, int y);
  [DllImport("user32.dll")] public static extern void mouse_event(uint f, uint x, uint y, uint d, IntPtr e);
  [DllImport("user32.dll")] public static extern bool GetWindowRect(IntPtr w, out Rect r);
  [DllImport("user32.dll")] public static extern bool SetForegroundWindow(IntPtr w);
  [DllImport("user32.dll")] public static extern bool MoveWindow(IntPtr w, int x, int y, int width, int height, bool draw);
  public struct Rect { public int Left, Top, Right, Bottom; }
  public static void Click(int x, int y) {
    SetCursorPos(x, y); System.Threading.Thread.Sleep(200);
    mouse_event(2, 0, 0, 0, IntPtr.Zero); System.Threading.Thread.Sleep(100);
    mouse_event(4, 0, 0, 0, IntPtr.Zero); System.Threading.Thread.Sleep(900);
  }
}
"@
function Keep([string]$name) {
  $area = [System.Windows.Forms.Screen]::PrimaryScreen.Bounds
  $picture = New-Object System.Drawing.Bitmap $area.Width, $area.Height
  [System.Drawing.Graphics]::FromImage($picture).CopyFromScreen(0, 0, 0, 0, $picture.Size)
  $picture.Save("$Pictures/$name.png")
}
# Uses the program for a while; false when it has gone meanwhile.
function Use-Editor($run, [string]$prefix) {
  $area = [System.Windows.Forms.Screen]::PrimaryScreen.WorkingArea
  $run.Refresh()
  if ($run.HasExited) { return $false }
  Keep "$prefix-1-start"
  $window = $run.MainWindowHandle
  [Mouse]::MoveWindow($window, 0, 0, $area.Width, $area.Height, $true) | Out-Null
  [Mouse]::SetForegroundWindow($window) | Out-Null
  Start-Sleep 2
  Keep "$prefix-2-fitted"
  if ($run.HasExited) { return $false }
  [Mouse]::Click(75, 45)
  Keep "$prefix-3-menu"
  [System.Windows.Forms.SendKeys]::SendWait("{ESC}"); Start-Sleep 1
  if ($run.HasExited) { return $false }
  [System.Windows.Forms.SendKeys]::SendWait("^n"); Start-Sleep 4
  Keep "$prefix-4-dialog"
  if ($run.HasExited) { return $false }
  [System.Windows.Forms.SendKeys]::SendWait("{ESC}"); Start-Sleep 2
  Keep "$prefix-5-closed"
  return -not $run.HasExited
}
$program = (Get-ChildItem -Recurse $Package -Filter eggbert-editor.exe | Select-Object -First 1).FullName
$world = "$Pictures/WORLD001.BLP"
Start-Process -Wait $program -ArgumentList "new", $world, "--game", "2"
if (-not (Test-Path $world)) { Write-Error "no world was made"; exit 1 }
$run = Start-Process -PassThru $program -ArgumentList $world `
  -RedirectStandardError "$Pictures/errors.txt" -RedirectStandardOutput "$Pictures/output.txt"
Start-Sleep 12
$fine = Use-Editor $run "a"
Get-Content "$Pictures/errors.txt", "$Pictures/output.txt" | Select-Object -Last 30
if ($fine) { Stop-Process $run; "The program was used and still ran."; exit 0 }
"The program ended with $($run.ExitCode)."
exit 1
