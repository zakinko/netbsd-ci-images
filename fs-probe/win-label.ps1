# Linux の ntfs3 が書いた volume label を Windows がどう見るか。
#   pwsh win-label.ps1 <indir>
# <indir> の *-kana.vhd ごとに、Get-Volume と fsutil が返す label の長さと、
# 書いたもの (あ 128 文字) と同じかを出す。最後に Windows 自身で 128 文字と
# 33 文字の label を書いてみて、受け付けるかを出す。
param([string]$In)
$ErrorActionPreference = 'Continue'
$In = (Resolve-Path $In).Path
$want = [string]::new([char]0x3042, 128)

foreach ($f in Get-ChildItem -LiteralPath $In -Filter *-kana.vhd) {
	$name = $f.BaseName
	Mount-DiskImage -ImagePath $f.FullName | Out-Null
	$part = Get-DiskImage -ImagePath $f.FullName | Get-Disk | Get-Partition | Where-Object Type -ne 'Reserved' | Select-Object -First 1
	if (-not $part.DriveLetter -or $part.DriveLetter -eq [char]0) {
		$part | Add-PartitionAccessPath -AssignDriveLetter
		$part = Get-Partition -DiskNumber $part.DiskNumber -PartitionNumber $part.PartitionNumber
	}
	$d = "$($part.DriveLetter)"
	chkdsk "${d}:" 2>&1 | Out-Null
	"$name chkdsk exit $LASTEXITCODE"
	$v = (Get-Volume -DriveLetter $d).FileSystemLabel
	"$name Get-Volume label: $($v.Length) chars, same as written: $($v -ceq $want)"
	$di = [System.IO.DriveInfo]::new("${d}:")
	"$name DriveInfo.VolumeLabel: $($di.VolumeLabel.Length) chars, same as written: $($di.VolumeLabel -ceq $want)"
	foreach ($n in 33, 128) {
		$try = [string]::new([char]0x3044, $n)
		try {
			Set-Volume -DriveLetter $d -NewFileSystemLabel $try -ErrorAction Stop
			$r = (Get-Volume -DriveLetter $d).FileSystemLabel
			"$name Windows writes $n chars: ok, reads back $($r.Length) chars, same: $($r -ceq $try)"
		} catch { "$name Windows writes $n chars: $($_.Exception.Message.Trim())" }
	}
	Dismount-DiskImage -ImagePath $f.FullName | Out-Null
}
exit 0
