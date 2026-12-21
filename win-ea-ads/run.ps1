$out = "$PWD\out"
New-Item -ItemType Directory $out -Force | Out-Null
Start-Transcript -Path "$out\log.txt"
cmd /c ver | Out-String | Write-Output
Get-ItemProperty 'HKLM:\SOFTWARE\Microsoft\Windows NT\CurrentVersion' |
    Select-Object ProductName, DisplayVersion, EditionID, CurrentBuild, UBR | Format-List | Out-String | Write-Output
& C:\Windows\Microsoft.NET\Framework64\v4.0.30319\csc.exe /nologo /out:$out\t.exe win-ea-ads\t.cs 2>&1 | Out-String | Write-Output
if (-not (Test-Path $out\t.exe)) { Stop-Transcript; exit 1 }
$d = 'C:\eatest'
New-Item -ItemType Directory $d -Force | Out-Null
fsutil fsinfo volumeinfo C: | Out-String | Write-Output

Write-Output '### 1. same name EA and ADS'
& $out\t.exe same $d | Out-String | Write-Output
& $out\t.exe prep "$d\same2.txt" | Out-String | Write-Output
cmd /c "dir /r $d\same2.txt" | Out-String | Write-Output
fsutil file queryEA "$d\same2.txt" | Out-String | Write-Output
Get-Item "$d\same2.txt" -Stream * | Format-Table Stream, Length | Out-String | Write-Output

Write-Output '### 2. DENY one right at a time'
$pw = 'Aa1!' + [guid]::NewGuid().ToString('N').Substring(0, 10)
net user eauser $pw /add /y | Out-String | Write-Output
$cases = 'none', 'REA', 'WEA', 'RD', 'WD'
function Run-Case($f, $c, $label) {
    & $out\t.exe prep $f | Out-String | Write-Output
    icacls $f /inheritance:r /grant 'Administrators:F' /grant 'eauser:M' | Out-Null
    if ($c -ne 'none') { icacls $f /deny "eauser:($c)" | Out-Null }
    icacls $f | Out-String | Write-Output
}
foreach ($c in $cases) {
    $f = "$d\f_$c.txt"
    Run-Case $f $c "local"
    & $out\t.exe ops eauser $pw $f "local/deny=$c" | Out-String | Write-Output
}

Write-Output '### 5. the same over SMB (\\localhost\eashare)'
New-SmbShare -Name eashare -Path $d -FullAccess Everyone | Out-String | Write-Output
foreach ($c in $cases) {
    $f = "$d\s_$c.txt"
    Run-Case $f $c "smb"
    & $out\t.exe ops eauser $pw "\\localhost\eashare\s_$c.txt" "smb/deny=$c" | Out-String | Write-Output
}
Get-SmbConnection | Out-String | Write-Output

Write-Output "### 6. reserved ACCESS_MASK bits in a DACL ACE"
& $out\t.exe prep "$d\m_local.txt" | Out-Null
& $out\t.exe mask "$d\m_local.txt" local | Out-String | Write-Output
& $out\t.exe prep "$d\m_smb.txt" | Out-Null
& $out\t.exe mask "\\localhost\eashare\m_smb.txt" smb | Out-String | Write-Output
icacls "$d\m_smb.txt" | Out-String | Write-Output

Write-Output '### 3. limits'
& $out\t.exe limits $d | Out-String | Write-Output
Stop-Transcript
