#!/bin/sh
# Wrong implementations; one of the tests has to find each.
#
# usage: [ONLY=part of the name] mutants.sh [make arguments ...]

set -u
dir=build/mutants
rm -rf $dir
mkdir -p $dir
missed=0

# name, file, sed script
mutant()
{
	case "$1" in
	*"${ONLY:-}"*)
		;;
	*)
		return
		;;
	esac
	rm -rf $dir/src $dir/tests $dir/build
	cp -R src Makefile $dir
	mkdir $dir/tests
	cp tests/*.[ch] $dir/tests
	sed "$3" "$dir/src/$2" >$dir/new
	if [ -n "$3" ] && cmp -s $dir/new "$dir/src/$2"; then
		echo "$1: the sed script changes nothing"
		missed=$((missed + 1))
		return
	fi
	mv $dir/new "$dir/src/$2"
	if ! (cd $dir && make $args WARN="-std=c99 -w" build/t_cut \
	    build/t_rules build/t_raid5 build/t_update) \
	    >$dir/log 2>&1; then
		echo "$1: does not compile"
		cat $dir/log
		missed=$((missed + 1))
		return
	fi
	# A wrong one may never end, or never stop complaining.
	if (ulimit -t 600; ulimit -f 20000; $dir/build/t_cut tests/vectors &&
	    $dir/build/t_rules && $dir/build/t_raid5 300 20000 &&
	    $dir/build/t_raid5 300 20000 1 &&
	    $dir/build/t_update tests/vectors 400000) >$dir/log 2>&1; then
		echo "$1: NOT FOUND"
		missed=$((missed + 1))
	else
		echo "$1: found: $(grep -v '^t_[a-z0-9]*[:,]' $dir/log | head -1)"
	fi
}
args="$*"

# The three cases of the parity.
mutant "old parity used above the position" md_raid5.c \
    's/op->how = mdc_r5_insync(a, op) \&\&/op->how =/'
mutant "stretch across the position trusted" md_raid5.c \
    's/return op->msec + op->len <= mdc_r5_sure(a)/return op->msec <= mdc_r5_sure(a)/'
mutant "parity not written" md_raid5.c \
    's/^		op->roles\[op->parity\].todo = MDC_R5_PUT;/		;/'
mutant "old data left in the parity" md_raid5.c \
    '/memcpy(role->buf, role->user, size);/{
	x
	s/^/x/
	x
}
/^			mdc_xor(parity, role->buf, size);/{
	x
	/^x/!{
		x
		s/mdc_xor.*/;/
		x
	}
	x
}'
mutant "new data computed instead of old parity when degraded" md_raid5.c \
    '/^	} else if (op->roles\[lost\].user == NULL) {/,/^	} else {/s/MDC_R5_CHANGE/MDC_R5_COMPUTE/'
mutant "memory of the user read twice" md_raid5.c \
    's/^	uint8_t \*parity = op->roles\[op->parity\].buf;/&\n	uint32_t z;\n	if (op->how == MDC_R5_COMPUTE) { for (z = 0; z < a->geom.n; z++) if (op->roles[z].user) memcpy(op->roles[z].buf, op->roles[z].user, size); }/;s/^			mdc_r5_solve(a, op, op->parity);/			;/'

# Failures.
mutant "done before the failure is recorded" md_raid5.c \
    's/if (op->roles\[r\].failed \&\& mdc_r5_present(a, r))/if (0)/'
mutant "failure recorded once" md_update.c \
    's/^		rounds = 2;/		rounds = 1;/'
mutant "reconstructed above the position" md_raid5.c \
    '/^mdc_r5_gather/,/^}/s/if (!mdc_r5_insync(a, op))/if (0)/'
mutant "write into nowhere reported as done" md_raid5.c \
    's/^		if (!mdc_r5_insync(a, op))/		if (0)/;s/ \&\& !mdc_r5_insync(a, op))))/ \&\& 0)))/'
mutant "failure during the reads not noticed" md_raid5.c \
    's/^	    op->missing != a->missing)/	    0)/'
mutant "resync ends although a member is missing" md_update.c \
    's/if (a->missing != 0 \&\& mdc_isparity(\&a->geom))/if (0)/'
mutant "dirty and degraded accepted" md_array.c \
    's/else if (parity \&\& a->missing != 0 \&\& a->resync != MDC_INSYNC)/else if (0)/'
mutant "degraded array written unasked" md_array.c \
    's/a->writev = MDC_E_DEGRADED;/;/'
mutant "data that cannot be read taken as zero by the resync" md_raid5.c \
    's/^	    mdc_r5_failed(a, op, bad + 1) == MDC_NOMEMBER)))/	    1)))/;s/(bad == op->parity \&\&/(1 \&\&/'

# The lock and the resync.
mutant "no lock" md_raid5.c \
    's/if (mdc_overlap(o->first, o->all, op->first, op->all))/if (0)/'
mutant "resync corrects nothing" md_raid5.c \
    's/^		if (i == size)/		if (1)/'
mutant "position rounded up" md_raid5.c \
    's/^	msec = a->scan - a->scan % MDC_HOLE;/	msec = a->scan + 8 - a->scan % 8;/'
mutant "clean says that everything is in sync" md_update.c \
    '/case MDC_EV_CLEAN:/,/break;/s/a->target = mdc_target(a);/a->target = MDC_INSYNC;/'
mutant "array not marked as dirty" md_update.c \
    '/case MDC_EV_DIRTY:/,/break;/s/a->target = 0;/;/'

# Data that is lost.
mutant "disks told that the resync is beyond lost data" md_update.c \
    's/^	const uint64_t pos = a->resync < hole ? a->resync : hole;/	const uint64_t pos = a->resync; (void)hole;/'
mutant "position in the middle of what is not believed" md_update.c \
    's/^	    pos - pos % MDC_HOLE;/	    pos;/'
mutant "position goes back when a place has been written" md_raid5.c \
    's/^	if (a->geom.level == 5 \&\& op->again) {/	if (i < a->nholes \&\& HOLE_SECTOR(a->holes[i]) == op->msec) {/'
mutant "in sync with lost data" md_update.c \
    's/pos == end \&\& a->nholes == 0/pos == end/'
mutant "parity believed where data is lost" md_raid5.c \
    's/(i == a->nholes ||/(1 ||/'
mutant "a part of a place counts for all of it" md_raid5.c \
    's/if (hole >= op->msec \&\& hole + MDC_HOLE <= end)/if (1)/'
mutant "a place not looked at again" md_raid5.c \
    's/a->holes\[i++\] |= HOLE_AGAIN;/i++;/'
mutant "a write that leaves the parity repairs a place" md_raid5.c \
    's/op->error == MDC_OK \&\& op->how == MDC_R5_COMPUTE \&\&/op->error == MDC_OK \&\&/'
mutant "lost data forgotten when there is too much" md_raid5.c \
    's/^		if (a->nholes == MDC_MAXHOLES)/		if (a->nholes == MDC_MAXHOLES \&\& (a->scan = end) != 0)/'
mutant "parity left wrong where it is believed" md_raid5.c \
    's/^	if (op->kind != MDC_R5_WRITE || !mdc_r5_unsure(a, op) ||/	if (op->kind != MDC_R5_WRITE ||/'
mutant "operations not cut where the resync is" md_raid5.c \
    's/^	if (sure > msec \&\& sure < end)/	if (0)/;s/^	if (a->scanend > msec \&\& a->scanend < end)/	if (0)/'
mutant "operations not cut where the step of the resync ends" md_raid5.c \
    's/^	if (a->scanend > msec \&\& a->scanend < end)/	if (0)/'
mutant "operations not cut where data is lost" md_raid5.c \
    's/^	return hole < end ? hole : end;/	return end;/'
mutant "whole step left out" md_raid5.c \
    's/^		if (op->len > MDC_HOLE) {/		if (0) {/'

mutant "parity given up in more than has to be" md_raid5.c \
    's/^	if (at + op->len > MDC_HOLE) {/	if (0) {/'
mutant "short write across two places not split" md_raid5.c \
    's/^	if (at + op->len > MDC_HOLE) {/	if (op->len > MDC_HOLE) {/'
mutant "rest of a write forgotten" md_raid5.c \
    's/^	if (left == 0)/	if (left == 0 || left != 0)/'

# What a crash leaves, 3.3 and 5.5.
mutant "a write waits for ever" md_update.c \
    's/^			a->broken = 1;/			;/'
mutant "tables of the same update may not differ" md_array.c \
    's/if (!mdc_failed_midway(a, i, r, s))/if (1)/'
mutant "tables of the same update may differ in any way" md_array.c \
    's/if (!mdc_failed_midway(a, i, r, s))/if (0)/'
mutant "failed member need not name the role itself" md_array.c \
    's/^			return m->role == role;/			return 1;/'
mutant "different tables left on the disks" md_array.c \
    '/^mdc_agree/,/^}/s/a->mixed = 1;/;/'
mutant "dirty member behind a clean one ignored" md_array.c \
    's/(m->lag \&\& a->missing != 0))/m->lag)/'
mutant "dirty member behind a clean one counts when degraded" md_array.c \
    's/(m->lag \&\& a->missing != 0))/0)/'
mutant "dirty member made clean when it catches up" md_update.c \
    's/mdc_put64(raw + S1_RESYNC, a->ondisk);/memcpy(raw + S1_RESYNC, src + S1_RESYNC, 8);/'
mutant "the same with 0.90" md_update.c \
    's/a->catchup ? a->ondisk : a->target/a->catchup ? ref->sb.resync : a->target/'
mutant "only bitmaps of members in use looked at" md_array.c \
    's/if (m->refused == MDC_E_MISMATCH)/if (m->state != MDC_M_ACTIVE)/'
mutant "member in a rebuild updated" md_array.c \
    's/^		    (m->sb.features \& MDC_F_RECOVERY);/		    0;/'
mutant "spare with a role in other tables updated" md_array.c \
    '/m->nowrite = m->sb.maxdev/,/;/s/m->sb.version != MDC_V090/0/'
mutant "role of the reference believed instead of its own" md_array.c \
    's/if (m->sb.role == MDC_ROLE_SPARE) {/if (m->sb.role == MDC_ROLE_SPARE \&\& (m->sb.role = mdc_sb_role(ref->raw, \&ref->sb, m->sb.number)) == MDC_ROLE_SPARE) {/'

# RAID1.
mutant "copy taken from the user twice" md_raid1.c \
    's/^		memcpy(op->roles\[0\].buf, op->roles\[0\].user,/		for (r = 0; r < a->geom.n; r++) op->roles[r].buf = op->roles[r].user; if (0) memcpy(op->roles[0].buf, op->roles[0].user,/'
mutant "RAID1 write done before the failure is recorded" md_raid1.c \
    's/if (op->roles\[r\].failed \&\& mdc_r1_present(a, r)) {/if (0) {/'
mutant "another copy read above the position" md_raid1.c \
    's/if (op->kind == MDC_R5_READ \&\& op->msec + op->len > a->resync)/if (0)/'
mutant "resync leaves the others as they are" md_raid1.c \
    's/if (r != from \&\& mdc_r1_present(a, r)) {/if (0) {/'
mutant "error of the last copy not reported" md_raid1.c \
    's/MDC_OK : MDC_E_LASTCOPY);/MDC_OK : MDC_OK);/'
mutant "repaired sectors not read again" md_raid1.c \
    's/if (op->phase == R1_REPAIR \&\& /if (0 \&\& /'

# Members that come and go.
mutant "assembled again without the member" md_array.c \
    '/^mdc_lost/,/^}/s/^	a->closed = 1;/	m->why = MDC_E_MAGIC; mdc_assemble(a, a->members, a->nmembers, a->roles, MDC_MAXDEV); return MDC_OK;/'
mutant "array without members can be read" md_array.c \
    's/if (a->readv == MDC_OK \&\& !mdc_enough(a, MDC_NOMEMBER))/if (0)/'
mutant "source changes when a member comes" md_array.c \
    '/^mdc_join/,/^}/s/^		a->source = old.source;/		;/'
mutant "joins although one has gone" md_array.c \
    's/^	a->closed = 1;/	;/'
mutant "newer member may join" md_array.c \
    's/return MDC_E_STALE;/;/'
mutant "joining may take a role away" md_array.c \
    's/if ((new->members\[i\].state == MDC_M_ACTIVE) !=/if (0 \&\& (new->members[i].state == MDC_M_ACTIVE) !=/'
mutant "all copies shown at once" md_array.c \
    's/^	return a->roles\[role\].member == mdc_resync_source(a);/	return 1;/'

# Asking.
mutant "clean without a flush" md_update.c \
    's/if (!a->flushed \&\& (a->askclean || !a->dirty)) {/if (0) {/'
mutant "clean although the last copy cannot flush" md_update.c \
    's/if (e != MDC_OK \&\& (asked \& ASK_UNFLUSHED) != 0)/if (0)/'
mutant "dirty does not take clean back" md_update.c \
    '/case MDC_EV_DIRTY:/,/break;/s/a->askclean = 0;/;/'

# Conditions that nothing of the above happens to meet.
mutant "absent role written as failed" md_update.c \
    '/^mdc_fill1/,/^}/s/^			    MDC_ROLE_SPARE);/			    MDC_ROLE_FAILED);/'
mutant "failed member not marked" md_update.c \
    's/^	m->failing = !m->nowrite;/	;/'
mutant "failed member of others marked" md_update.c \
    's/^	m->failing = !m->nowrite;/	m->failing = 1;/'
mutant "tables of different length written" md_array.c \
    's/a->writev = MDC_E_MAXDEV;/;/'
mutant "bitmap may lie on the data" md_bitmap.c \
    's/^	    mdc_overlap(pos, secs, sb->data_offset, sb->data_size))/	    0)/'
mutant "log may lie on the superblock" md_super.c \
    's/if (mdc_overlap(pos, sb->bb_secs, sb->sector, sb->sbsecs) ||/if (0 ||/'
mutant "older superblock preferred" md_super.c \
    's/return sa > sb;/return sa < sb;/'
mutant "older superblock preferred, microseconds" md_super.c \
    's/return a->ctime >> 40 > b->ctime >> 40;/return a->ctime >> 40 < b->ctime >> 40;/'
mutant "writes stop when a spare joins" md_array.c \
    '/^mdc_join/,/^}/s/if (old.writev == MDC_OK)/if (0)/'
mutant "member that stops the writes joins" md_array.c \
    's/(old.writev != MDC_OK || a->writev == MDC_OK)/1/'
mutant "broken array takes members back" md_array.c \
    's/if (a->started || a->closed || a->broken ||/if (a->started || a->closed ||/'
mutant "resync before the first write" md_array.c \
    's/return a->started \&\& !mdc_insync(a)/return !mdc_insync(a)/'
mutant "RAID6 read above the position" md_raid6.c \
    's/if (msec + len > a->resync)/if (0)/'
mutant "RAID6 member that failed is used" md_raid6.c \
    's/have\[r\] = !op->roles\[r\].failed;/have[r] = 1;/'
mutant "other copy above the position" md_raid1.c \
    '/^mdc_copy_map/,/^}/s/sector + len > a->resync ||/0 ||/'
mutant "write-mostly member read first" md_array.c \
    '/^mdc_choose_source/,/^}/s/if (!(a->members\[i\].sb.flags \& MDC_DF_WRITEMOSTLY))/if (1)/'

rm -rf $dir
echo "mutants: $missed not found"
test $missed -eq 0
