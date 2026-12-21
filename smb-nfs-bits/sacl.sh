#!/bin/sh
# Ask for the SACL as smbv (neither owner nor privileged) and as smbu
# (owner, not privileged) on rd-0 (everyone@ without 0x01000000) and
# rd-0x01000000 (everyone@ with it).  smbcacls opens with READ_CONTROL
# |ACCESS_SYSTEM_SECURITY when the query includes SACL (smbcacls.c
# get_secdesc_with_ctx); 12 = DACL|SACL, 4 = DACL only as the control.
h=$1
PW=Sb-3cr3t9x
for u in smbv smbu; do
	for f in rd-0 rd-0x00800000 rd-0x01000000; do
		for q in 4 12; do
			echo "== $u $f query-security-info=$q"
			smbcacls //$h/t $f -U "$u%$PW" --numeric --query-security-info=$q 2>&1
			echo "rc $?"
		done
	done
	echo "== python $u"
	python3 smb-nfs-bits/sacl.py $h t $u "$PW" rd-0 rd-0x01000000 2>&1
done
