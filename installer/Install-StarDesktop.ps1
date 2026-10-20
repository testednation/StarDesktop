<#
 Installs / removes StarDesktop without any installer tool.
   Install-StarDesktop.ps1                install to %ProgramFiles%\StarDesktop, Start menu shortcut, uninstall entry
   Install-StarDesktop.ps1 -Uninstall    remove it (Explorer is put back as the shell if StarDesktop was registered as it)
   -Dir <folder>                         install somewhere else
   -Desktop                              also create a desktop shortcut
 Run it through install.bat (double-click). It asks for administrator rights itself.
 Expects the built program in the folder above this one: StarDesktop.exe (64-bit) and / or StarDesktop32.exe (32-bit).
#>
param(
    [switch]$Uninstall,
    [switch]$Desktop,
    [string]$Dir = (Join-Path $env:ProgramFiles 'StarDesktop')
)

$ErrorActionPreference = 'Stop'
$name = 'StarDesktop'
$uninstKey = 'HKLM:\SOFTWARE\Microsoft\Windows\CurrentVersion\Uninstall\StarDesktop'
$winlogon = 'Software\Microsoft\Windows NT\CurrentVersion\Winlogon'
$startMenu = Join-Path $env:ProgramData 'Microsoft\Windows\Start Menu\Programs'
$lnkStart = Join-Path $startMenu 'StarDesktop.lnk'
$lnkDesk = Join-Path ([Environment]::GetFolderPath('CommonDesktopDirectory')) 'StarDesktop.lnk'

function Test-Admin {
    $p = New-Object Security.Principal.WindowsPrincipal([Security.Principal.WindowsIdentity]::GetCurrent())
    return $p.IsInRole([Security.Principal.WindowsBuiltInRole]::Administrator)
}

if (-not (Test-Admin)) {
    $a = @('-NoProfile', '-ExecutionPolicy', 'Bypass', '-File', ('"' + $PSCommandPath + '"'), '-Dir', ('"' + $Dir + '"'))
    if ($Uninstall) { $a += '-Uninstall' }
    if ($Desktop) { $a += '-Desktop' }
    Start-Process -FilePath 'powershell.exe' -ArgumentList $a -Verb RunAs
    exit
}

function New-Shortcut($path, $target, $icon) {
    $w = New-Object -ComObject WScript.Shell
    $s = $w.CreateShortcut($path)
    $s.TargetPath = $target
    $s.WorkingDirectory = Split-Path $target
    if ($icon) { $s.IconLocation = $icon }
    $s.Save()
}

try {
    if ($Uninstall) {
        # 1. never leave the machine without a shell: put Explorer back if StarDesktop is registered
        $hkcu = [Microsoft.Win32.Registry]::CurrentUser.OpenSubKey($winlogon, $true)
        if ($hkcu) {
            $v = $hkcu.GetValue('Shell')
            if ($v -and $v.ToString().ToLower().Contains('stardesktop')) { $hkcu.DeleteValue('Shell') }
            $hkcu.Close()
        }
        $view = if ([Environment]::Is64BitOperatingSystem) { [Microsoft.Win32.RegistryView]::Registry64 } else { [Microsoft.Win32.RegistryView]::Registry32 }
        $base = [Microsoft.Win32.RegistryKey]::OpenBaseKey([Microsoft.Win32.RegistryHive]::LocalMachine, $view)
        $k = $base.OpenSubKey($winlogon, $true)
        if ($k) {
            $v = $k.GetValue('Shell')
            if ($v -and $v.ToString().ToLower().Contains('stardesktop')) { $k.SetValue('Shell', 'explorer.exe') }
            $k.Close()
        }
        # 2. stop the program, remove shortcuts, the uninstall entry and the files
        Get-Process -Name 'StarDesktop', 'StarDesktop32' -ErrorAction SilentlyContinue | Stop-Process -Force -ErrorAction SilentlyContinue
        Start-Sleep -Milliseconds 800
        Remove-Item -LiteralPath $lnkStart, $lnkDesk -Force -ErrorAction SilentlyContinue
        Remove-Item -LiteralPath $uninstKey -Recurse -Force -ErrorAction SilentlyContinue
        Add-Type -AssemblyName System.Windows.Forms
        $ans = [System.Windows.Forms.MessageBox]::Show('Also remove your StarDesktop settings, logs and cached data?', 'StarDesktop', 'YesNo', 'Question', 'Button2')
        if ($ans -eq 'Yes') {
            Remove-Item -LiteralPath 'HKCU:\Software\StarDesktop' -Recurse -Force -ErrorAction SilentlyContinue
            Remove-Item -LiteralPath (Join-Path $env:LOCALAPPDATA 'StarDesktop') -Recurse -Force -ErrorAction SilentlyContinue
        }
        # this script lives in the folder being removed: delete the folder from a helper that starts after we exit
        $cmd = 'ping 127.0.0.1 -n 3 >nul & rmdir /s /q "' + $Dir + '"'
        Start-Process -FilePath 'cmd.exe' -ArgumentList @('/c', $cmd) -WindowStyle Hidden
        Write-Host 'StarDesktop was removed.'
        exit
    }

    # ---- install
    $root = Split-Path $PSScriptRoot -Parent
    $is64 = [Environment]::Is64BitOperatingSystem
    $src64 = Join-Path $root 'StarDesktop.exe'
    $src32 = Join-Path $root 'StarDesktop32.exe'
    if ($is64 -and (Test-Path $src64)) { $src = $src64; $dll = 'Everything64.dll' }
    elseif (Test-Path $src32) { $src = $src32; $dll = 'Everything32.dll' }
    elseif (Test-Path $src64) { $src = $src64; $dll = 'Everything64.dll' }
    else { throw 'StarDesktop.exe was not found. Run build.bat (or build32.bat) first.' }
    if (-not $is64 -and $src -eq $src64) { throw 'This is 32-bit Windows: build the 32-bit version with build32.bat.' }

    Get-Process -Name 'StarDesktop', 'StarDesktop32' -ErrorAction SilentlyContinue | ForEach-Object {
        throw 'StarDesktop is running. Exit it first (right-click the taskbar > Exit StarDesktop), then run the installer again.'
    }

    New-Item -ItemType Directory -Path $Dir -Force | Out-Null
    $exe = Join-Path $Dir 'StarDesktop.exe'
    Copy-Item -LiteralPath $src -Destination $exe -Force
    foreach ($f in @($dll, 'README.md', 'CHANGELOG.md')) {
        $p = Join-Path $root $f
        if (Test-Path $p) { Copy-Item -LiteralPath $p -Destination $Dir -Force }
    }
    Copy-Item -LiteralPath (Join-Path $root 'assets\StarDesktop.ico') -Destination $Dir -Force
    Copy-Item -LiteralPath $PSCommandPath -Destination (Join-Path $Dir 'Install-StarDesktop.ps1') -Force
    $ico = Join-Path $Dir 'StarDesktop.ico'

    New-Shortcut $lnkStart $exe $ico
    if ($Desktop) { New-Shortcut $lnkDesk $exe $ico }

    $ver = (Get-Item $exe).VersionInfo.ProductVersion
    New-Item -Path $uninstKey -Force | Out-Null
    $uninst = 'powershell.exe -NoProfile -ExecutionPolicy Bypass -File "' + (Join-Path $Dir 'Install-StarDesktop.ps1') + '" -Uninstall -Dir "' + $Dir + '"'
    $props = @{
        DisplayName = 'StarDesktop'; DisplayVersion = $ver; Publisher = 'Nossy Drelich'
        DisplayIcon = $ico; InstallLocation = $Dir; UninstallString = $uninst
    }
    foreach ($kv in $props.GetEnumerator()) { Set-ItemProperty -Path $uninstKey -Name $kv.Key -Value $kv.Value }
    Set-ItemProperty -Path $uninstKey -Name NoModify -Value 1 -Type DWord
    Set-ItemProperty -Path $uninstKey -Name NoRepair -Value 1 -Type DWord

    Write-Host "StarDesktop $ver was installed to $Dir"
    Write-Host 'Start it from the Start menu. To use it as your shell, see the README (section 7).'
}
catch {
    Write-Host ('Failed: ' + $_.Exception.Message) -ForegroundColor Red
}
Write-Host ''
Read-Host 'Press Enter to close'
