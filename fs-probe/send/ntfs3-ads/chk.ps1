# chkdsk (read-only) the volumes that ntfs3 left, and list their streams.
#   pwsh chk.ps1 <indir>
param([string]$In)
$ErrorActionPreference = 'Continue'
foreach ($f in Get-ChildItem -LiteralPath (Resolve-Path $In).Path -Filter *.vhd) {
	"== $($f.BaseName)"
	Mount-DiskImage -ImagePath $f.FullName | Out-Null
	$part = Get-DiskImage -ImagePath $f.FullName | Get-Disk | Get-Partition | Where-Object Type -ne 'Reserved' | Select-Object -First 1
	if (-not $part.DriveLetter -or $part.DriveLetter -eq [char]0) {
		$part | Add-PartitionAccessPath -AssignDriveLetter
		$part = Get-Partition -DiskNumber $part.DiskNumber -PartitionNumber $part.PartitionNumber
	}
	$d = "$($part.DriveLetter):"
	chkdsk $d 2>&1 | Where-Object { $_ -notmatch 'percent complete|^Progress|^\s*$' }
	"chkdsk exit $LASTEXITCODE"
	$n = 0; $bad = 0
	foreach ($i in Get-ChildItem -LiteralPath "$d\" -File) {
		foreach ($s in Get-Item -LiteralPath $i.FullName -Stream * | Where-Object Stream -ne ':$DATA') {
			$n++
			try { $b = [IO.File]::ReadAllBytes("$($i.FullName):$($s.Stream)"); if ($b.Length -ne $s.Length) { $bad++ } }
			catch { $bad++; "$($i.Name):$($s.Stream): $($_.Exception.Message)" }
		}
	}
	"streams read $n, failed $bad"
	Dismount-DiskImage -ImagePath $f.FullName | Out-Null
}
exit 0
