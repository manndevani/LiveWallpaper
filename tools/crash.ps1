# crash.ps1 - reads where a crash report says livewall stopped.
#
#   .\tools\crash.ps1 crash-20261206-140322-engine.txt          a report (crashes\ in %APPDATA%\livewall)
#   .\tools\crash.ps1 -Where livewall.exe+0x1A2B3               just the place
#   .\tools\crash.ps1 ... -Exe path\to\livewall.exe             the exe of that version (default build\)
#
# Needs the livewall.pdb built with that exact exe, next to it (build.bat makes
# both; each release keeps its pdb in livewall-<version>-symbols.zip).
# A full look (all threads, variables) needs the .dmp in a debugger instead:
# open it in Visual Studio or WinDbg with the same pdb.
param([string]$Report = '', [string]$Where = '', [string]$Exe = '')

if (-not $Exe) { $Exe = Join-Path $PSScriptRoot '..\build\livewall.exe' }
$Exe = (Resolve-Path $Exe).Path
if ($Report) {
    if (-not (Test-Path $Report)) { $Report = Join-Path $env:APPDATA "livewall\crashes\$Report" }
    $text = Get-Content $Report -Raw -Encoding UTF8
    $text
    if ($text -match '(?m)^Where: (\S+)') { $Where = $Matches[1] }
}
if ($Where -notmatch '^livewall\.(exe|scr)\+0x([0-9A-Fa-f]+)$') {
    "Not in livewall itself ($Where): look at the .dmp in a debugger."
    exit 1
}
$offset = [Convert]::ToUInt64($Matches[2], 16)

Add-Type @"
using System; using System.Runtime.InteropServices; using System.Text;
public static class Sym {
    [DllImport("dbghelp.dll", CharSet=CharSet.Unicode)] public static extern bool SymInitializeW(IntPtr p, string path, bool invade);
    [DllImport("dbghelp.dll")] public static extern uint SymSetOptions(uint o);
    [DllImport("dbghelp.dll", CharSet=CharSet.Unicode)] public static extern ulong SymLoadModuleExW(IntPtr p, IntPtr f, string image, string mod, ulong b, uint size, IntPtr data, uint flags);
    [DllImport("dbghelp.dll", CharSet=CharSet.Unicode)] static extern bool SymFromAddrW(IntPtr p, ulong a, out ulong disp, byte[] info);
    [DllImport("dbghelp.dll", CharSet=CharSet.Unicode)] static extern bool SymGetLineFromAddrW64(IntPtr p, ulong a, out uint disp, ref LINE l);
    [DllImport("dbghelp.dll")] public static extern bool SymCleanup(IntPtr p);
    [StructLayout(LayoutKind.Sequential)] struct LINE { public uint Size; public IntPtr Key; public uint Line; public IntPtr File; public ulong Address; }
    public static string Name(IntPtr p, ulong a) {
        var info = new byte[88 + 2 * 512];
        BitConverter.GetBytes(88).CopyTo(info, 0);       // SizeOfStruct
        BitConverter.GetBytes(512).CopyTo(info, 80);     // MaxNameLen
        ulong disp;
        if (!SymFromAddrW(p, a, out disp, info)) return null;
        int len = BitConverter.ToInt32(info, 76);
        return Encoding.Unicode.GetString(info, 84, len * 2) + "+0x" + disp.ToString("X");
    }
    public static string Line(IntPtr p, ulong a) {
        var l = new LINE(); l.Size = (uint)Marshal.SizeOf(typeof(LINE)); uint d;
        if (!SymGetLineFromAddrW64(p, a, out d, ref l)) return null;
        return Marshal.PtrToStringUni(l.File) + ":" + l.Line;
    }
}
"@

$h = [IntPtr]0x4C57 # any number names the session
[void][Sym]::SymSetOptions(0x2 -bor 0x10) # SYMOPT_UNDNAME | SYMOPT_LOAD_LINES
if (-not [Sym]::SymInitializeW($h, (Split-Path $Exe), $false)) { throw 'dbghelp did not start' }
$base = [Sym]::SymLoadModuleExW($h, [IntPtr]::Zero, $Exe, $null, 0x140000000, 0, [IntPtr]::Zero, 0)
if (-not $base) { [void][Sym]::SymCleanup($h); throw "could not load $Exe" }
$name = [Sym]::Name($h, $base + $offset)
$line = [Sym]::Line($h, $base + $offset)
[void][Sym]::SymCleanup($h)
if (-not $name) { "No symbols for $Exe (is livewall.pdb of the same build next to it?)"; exit 1 }
"In: $name"
if ($line) { "At: $line" }
