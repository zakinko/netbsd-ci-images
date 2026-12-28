/*-
 * Copyright (c) 2026 Showta Ishizaki
 * All rights reserved.
 *
 * Redistribution and use in source and binary forms, with or without
 * modification, are permitted provided that the following conditions
 * are met:
 * 1. Redistributions of source code must retain the above copyright
 *    notice, this list of conditions and the following disclaimer.
 * 2. Redistributions in binary form must reproduce the above copyright
 *    notice, this list of conditions and the following disclaimer in the
 *    documentation and/or other materials provided with the distribution.
 *
 * THIS SOFTWARE IS PROVIDED BY THE AUTHOR AND CONTRIBUTORS ``AS IS'' AND
 * ANY EXPRESS OR IMPLIED WARRANTIES, INCLUDING, BUT NOT LIMITED TO, THE
 * IMPLIED WARRANTIES OF MERCHANTABILITY AND FITNESS FOR A PARTICULAR PURPOSE
 * ARE DISCLAIMED.  IN NO EVENT SHALL THE AUTHOR OR CONTRIBUTORS BE LIABLE
 * FOR ANY DIRECT, INDIRECT, INCIDENTAL, SPECIAL, EXEMPLARY, OR CONSEQUENTIAL
 * DAMAGES (INCLUDING, BUT NOT LIMITED TO, PROCUREMENT OF SUBSTITUTE GOODS
 * OR SERVICES; LOSS OF USE, DATA, OR PROFITS; OR BUSINESS INTERRUPTION)
 * HOWEVER CAUSED AND ON ANY THEORY OF LIABILITY, WHETHER IN CONTRACT, STRICT
 * LIABILITY, OR TORT (INCLUDING NEGLIGENCE OR OTHERWISE) ARISING IN ANY WAY
 * OUT OF THE USE OF THIS SOFTWARE, EVEN IF ADVISED OF THE POSSIBILITY OF
 * SUCH DAMAGE.
 */

/*
 * Updates.  First our superblocks against those Linux wrote in the same
 * situation, then a machine that crashes at any point: whatever was on the
 * disks at that moment, neither we nor Linux may take old data for current.
 *
 * usage: t_update vector-directory [steps]
 */

#include "t_lib.h"

static const char *vdir;

/* Compare, leaving out the time and the checksum. */
static void
same(const char *what, const uint8_t *a, const uint8_t *b, enum mdc_version v)
{
	unsigned i, w;

	for (i = 0; i < MDC_SBSIZE; i += 4) {
		w = i / 4;
		if (v == MDC_V090 ? w == S0_UTIME || w == S0_CHECKSUM :
		    i == S1_UTIME || i == S1_UTIME + 4 || i == S1_CHECKSUM)
			continue;
		CHECK(memcmp(a + i, b + i, 4) == 0, "%s: word %u is %" PRIx32
		    ", not %" PRIx32, what, w, mdc_le32(a + i),
		    mdc_le32(b + i));
	}
}

static void
dump(const char *name, unsigned i, const char *what, uint8_t *buf, size_t n)
{
	char path[1024];

	snprintf(path, sizeof(path), "%s/superblocks/%s/m%u.%s.bin", vdir,
	    name, i, what);
	CHECK(t_load(path, buf, n) == n, "%s", path);
}

static void
loadset(struct t_kit *k, const char *name, enum mdc_version v, unsigned nm)
{
	unsigned i;

	memset(k, 0, sizeof(*k));
	k->nm = nm;
	k->spec.version = v;
	for (i = 0; i < nm; i++) {
		k->m[i].raw = k->raw[i];
		k->m[i].devsize = 16384;
		dump(name, i, "sb", k->raw[i], MDC_SBSIZE);
	}
}

/* All rounds, with every write done.  Returns how many. */
static unsigned
rounds(struct t_kit *k)
{
	uint64_t sec;
	uint32_t i, n;
	unsigned count = 0;

	if (k->a.rounds == 0)
		return 0;
	do {
		for (i = 0; i < k->nm; i++)
			(void)mdc_update_fill(&k->a, i, &sec, &n);
		count++;
	} while (mdc_update_done(&k->a));
	return count;
}

static void
likelinux(struct t_kit *k)
{
	uint8_t want[MDC_SBSIZE];
	unsigned i;

	/* RAID1, idle, then written to, then idle again. */
	loadset(k, "d-r1.0-idle", MDC_V12, 2);
	CHECK(t_assemble(k) == MDC_OK, "%s", mdc_strerror(k->a.readv));
	CHECK(mdc_update_begin(&k->a, MDC_EV_DIRTY, 0, 1) == MDC_OK &&
	    rounds(k) == 1, "dirty");
	for (i = 0; i < 2; i++) {
		dump("d-r1.1-dirty", i, "sb", want, sizeof(want));
		same("d-r1.1-dirty", k->raw[i], want, MDC_V12);
	}
	CHECK(mdc_update_begin(&k->a, MDC_EV_DIRTY, 0, 1) == MDC_OK &&
	    rounds(k) == 0, "dirty twice");
	CHECK(mdc_update_begin(&k->a, MDC_EV_CLEAN, 0, 1) == MDC_OK &&
	    rounds(k) == 1, "clean");
	for (i = 0; i < 2; i++) {
		/* Linux has stepped back here, 4.2. */
		dump("d-r1.3-late", i, "sb", want, sizeof(want));
		mdc_put64(want + S1_EVENTS, mdc_le64(want + S1_EVENTS) + 2);
		same("d-r1.3-late", k->raw[i], want, MDC_V12);
	}

	/*
	 * 0.90, member 1 fails.  Its own superblock is the one from before;
	 * that of member 0 differed in the last descriptor.
	 */
	loadset(k, "f-v90.1-failed", MDC_V090, 2);
	memcpy(want, k->raw[0], sizeof(want));
	memcpy(k->raw[0], k->raw[1], MDC_SBSIZE);
	memcpy(k->raw[0] + S0_THIS * 4, k->raw[0] + S0_DISKS * 4,
	    S0_DISKWORDS * 4);
	t_fix(k->raw[0], MDC_V090);
	CHECK(t_assemble(k) == MDC_OK, "%s", mdc_strerror(k->a.readv));
	CHECK(mdc_update_begin(&k->a, MDC_EV_FAIL, 1, 1) == MDC_OK &&
	    rounds(k) == 2, "fail");
	same("f-v90.1-failed", k->raw[0], want, MDC_V090);

	/* 0.90 with a member missing and a spare. */
	loadset(k, "f-v90.5-readded-frozen", MDC_V090, 2);
	memcpy(want, k->raw[1], sizeof(want));
	CHECK(t_assemble(k) == MDC_OK && k->a.missing == 1 &&
	    k->m[1].state == MDC_M_SPARE, "%s", mdc_strerror(k->a.readv));
	CHECK(mdc_update_begin(&k->a, MDC_EV_DIRTY, 0, 1) == MDC_OK &&
	    rounds(k) == 3, "dirty");
	CHECK(mdc_update_begin(&k->a, MDC_EV_CLEAN, 0, 1) == MDC_OK &&
	    rounds(k) == 1, "clean");
	mdc_putword(want, MDC_ORDER_LE, S0_EVENTS,
	    mdc_word(want, MDC_ORDER_LE, S0_EVENTS) + 4);
	mdc_putword(want, MDC_ORDER_LE, S0_CPEVENTS,
	    mdc_word(want, MDC_ORDER_LE, S0_CPEVENTS) + 4);
	same("f-v90.5-readded-frozen", k->raw[1], want, MDC_V090);

	/* 1.2, member 1 fails, then a write. */
	loadset(k, "f-bm.1-failed", MDC_V12, 2);
	memcpy(want, k->raw[0], sizeof(want));
	mdc_put64(k->raw[0] + S1_EVENTS, 15);
	mdc_put16(k->raw[0] + S1_ROLES + 2, 1);
	t_fix(k->raw[0], MDC_V12);
	for (i = 0; i < 2; i++) {
		dump("d-r1bm.0-idle", i, "bitmap", k->bitmap[i],
		    MDC_BMSBSIZE);
		k->m[i].bitmap = k->bitmap[i];
	}
	CHECK(t_assemble(k) == MDC_OK && k->a.writev == MDC_OK, "%s",
	    mdc_strerror(k->a.writev));
	CHECK(mdc_update_begin(&k->a, MDC_EV_FAIL, 1, 1) == MDC_OK &&
	    rounds(k) == 2, "fail");
	same("f-bm.1-failed", k->raw[0], want, MDC_V12);
}

/*
 * Bytes no update has a reason to touch must come through: fill them with
 * garbage where the checks allow it.
 */
static void
preserved(struct t_kit *k)
{
	uint8_t before[MDC_SBSIZE];
	struct t_spec s;
	unsigned i;

	memset(&s, 0, sizeof(s));
	s.version = MDC_V12;
	s.level = 1;
	s.n = s.ndev = 2;
	s.devsize = 16384;
	s.data_offset = 2048;
	s.data_size = s.size = 14336;
	s.resync = MDC_INSYNC;
	t_build(k, &s);
	for (i = S1_ROLES + 256; i < MDC_SBSIZE; i++)
		k->raw[0][i] = (uint8_t)(i * 7);
	mdc_put32(k->raw[0] + 100, 0xdeadbeef);
	mdc_put32(k->raw[0] + 164, 5);		/* corrected errors */
	k->raw[0][S1_FLAGS] = 0xfd;
	t_fix(k->raw[0], MDC_V12);
	memcpy(before, k->raw[0], sizeof(before));
	CHECK(t_assemble(k) == MDC_OK, "%s", mdc_strerror(k->a.readv));
	CHECK(mdc_update_begin(&k->a, MDC_EV_DIRTY, 0, 1) == MDC_OK &&
	    rounds(k) == 1, "dirty");
	mdc_put64(before + S1_EVENTS, 1);
	mdc_put64(before + S1_RESYNC, 0);
	same("preserved", k->raw[0], before, MDC_V12);
}

/* Refusals and small cases of the interface. */
static void
requests(struct t_kit *k)
{
	struct t_spec s;

	memset(&s, 0, sizeof(s));
	s.version = MDC_V12;
	s.level = 5;
	s.layout = 2;
	s.chunk = 8;
	s.n = s.ndev = 3;
	s.devsize = 16384;
	s.data_offset = 2048;
	s.data_size = s.size = 14336;
	s.resync = 0;
	t_build(k, &s);
	CHECK(t_assemble(k) == MDC_OK, "%s", mdc_strerror(k->a.readv));
	CHECK(mdc_update_begin(&k->a, MDC_EV_DIRTY, 0, 1) == MDC_OK &&
	    k->a.rounds == 0 && k->a.started, "dirty before");
	s.resync = MDC_INSYNC;
	t_build(k, &s);
	CHECK(t_assemble(k) == MDC_OK, "%s", mdc_strerror(k->a.readv));
	CHECK(!k->a.started, "started");
	CHECK(mdc_update_begin(&k->a, MDC_EV_DIRTY, 0, 1) == MDC_OK, "dirty");
	CHECK(mdc_update_begin(&k->a, MDC_EV_CLEAN, 0, 1) == MDC_E_BUSY,
	    "busy");
	(void)rounds(k);
	CHECK(mdc_update_begin(&k->a, MDC_EV_FAIL, 3, 1) == MDC_E_RANGE,
	    "member");
	CHECK(mdc_update_begin(&k->a, MDC_EV_FAIL, 0, 1) == MDC_OK &&
	    rounds(k) == 2, "first");
	CHECK(mdc_update_begin(&k->a, MDC_EV_FAIL, 0, 1) == MDC_E_RANGE,
	    "again");
	CHECK(mdc_update_begin(&k->a, MDC_EV_FAIL, 1, 1) == MDC_E_BROKEN,
	    "second");
	CHECK(mdc_update_begin(&k->a, MDC_EV_CLEAN, 0, 1) == MDC_E_BROKEN,
	    "clean");

	s.level = 1;
	s.layout = s.chunk = 0;
	s.n = s.ndev = 2;
	s.resync = 100;
	t_build(k, &s);
	CHECK(t_assemble(k) == MDC_OK, "%s", mdc_strerror(k->a.readv));
	CHECK(mdc_update_begin(&k->a, MDC_EV_RESYNC, 99, 1) == MDC_OK &&
	    rounds(k) == 1 && mdc_le64(k->raw[0] + S1_RESYNC) == 99, "back");
	CHECK(mdc_update_begin(&k->a, MDC_EV_RESYNC, 14337, 1) ==
	    MDC_E_RANGE, "beyond");
	CHECK(mdc_update_begin(&k->a, MDC_EV_RESYNC, 200, 1) == MDC_OK &&
	    rounds(k) == 1 && mdc_le64(k->raw[0] + S1_RESYNC) == 200,
	    "position");
	CHECK(mdc_update_begin(&k->a, MDC_EV_DIRTY, 0, 1) == MDC_OK &&
	    rounds(k) == 1 && mdc_le64(k->raw[0] + S1_RESYNC) == 0, "dirty");
	CHECK(mdc_update_begin(&k->a, MDC_EV_RESYNC, 300, 1) == MDC_OK &&
	    rounds(k) == 0, "position while dirty");
	CHECK(mdc_update_begin(&k->a, MDC_EV_CLEAN, 0, 1) == MDC_OK &&
	    rounds(k) == 1 && mdc_le64(k->raw[0] + S1_RESYNC) == 300,
	    "position when clean");
	CHECK(mdc_update_begin(&k->a, MDC_EV_FAIL, 0, 1) == MDC_OK &&
	    rounds(k) == 2, "fail");
	CHECK(mdc_update_begin(&k->a, MDC_EV_FAIL, 1, 1) == MDC_E_LASTCOPY &&
	    k->m[1].state == MDC_M_ACTIVE, "last copy");

	/* 4.6: without a member the parity cannot be made right. */
	s.level = 5;
	s.layout = 2;
	s.chunk = 8;
	s.n = s.ndev = 3;
	s.resync = 0;
	t_build(k, &s);
	CHECK(t_assemble(k) == MDC_OK, "%s", mdc_strerror(k->a.readv));
	CHECK(mdc_update_begin(&k->a, MDC_EV_FAIL, 2, 1) == MDC_OK &&
	    rounds(k) == 2, "fail");
	CHECK(mdc_update_begin(&k->a, MDC_EV_RESYNC, 14336, 1) ==
	    MDC_E_DIRTYDEGRADED, "resync");
	CHECK(mdc_update_begin(&k->a, MDC_EV_CLEAN, 0, 1) == MDC_OK &&
	    mdc_le64(k->raw[0] + S1_RESYNC) == 0, "clean");
}

/* ---- The machine that crashes. ---- */

#define	WHERE	5000U		/* the one place that is written to */

struct machine {
	uint8_t		disk[T_MAXDEV][MDC_SBSIZE];
	uint32_t	data[T_MAXDEV];	/* number of the last write */
	uint32_t	acked;		/* last write reported as done */
	uint32_t	issued;
};

static struct machine m;
static unsigned ndied, nstart, nwrite, nfail;

/*
 * Would Linux, as the description has it, use member i, and from where would
 * it resynchronize?  This is written down a second time on purpose.
 */
static int
linuxview(const struct t_kit *k, unsigned ref, unsigned i, uint64_t *resync,
    uint64_t *events)
{
	struct mdc_sb r, s;
	uint32_t role;

	if (mdc_sb_decode(m.disk[ref], k->spec.version, k->spec.devsize, 512,
	    MDC_ORDER_LE, &r) != MDC_OK || mdc_sb_decode(m.disk[i],
	    k->spec.version, k->spec.devsize, 512, MDC_ORDER_LE, &s) !=
	    MDC_OK)
		return 0;
	*resync = r.resync;
	*events = r.events;
	if (s.role == MDC_ROLE_SPARE || s.events + 1 < r.events)
		return 0;
	role = s.role;
	if (s.version != MDC_V090 && s.events < r.events)
		role = mdc_sb_role(m.disk[ref], &r, s.number);
	return role < r.nroles;
}

/*
 * A crash must not cost a member that has not failed: whichever of the newest
 * superblocks Linux goes by, it has to use all the members in the mask.
 */
static void
kept(const struct t_kit *k, unsigned mask)
{
	uint64_t top = 0, resync, events;
	struct mdc_sb s;
	unsigned i, r;

	for (i = 0; i < k->nm; i++)
		if ((mask >> i & 1) && mdc_sb_decode(m.disk[i],
		    k->spec.version, k->spec.devsize, 512, MDC_ORDER_LE,
		    &s) == MDC_OK && s.events > top)
			top = s.events;
	for (r = 0; r < k->nm; r++) {
		if (!(mask >> r & 1) || mdc_sb_decode(m.disk[r],
		    k->spec.version, k->spec.devsize, 512, MDC_ORDER_LE,
		    &s) != MDC_OK || s.events != top)
			continue;
		for (i = 0; i < k->nm; i++)
			CHECK(!(mask >> i & 1) ||
			    linuxview(k, r, i, &resync, &events),
			    "member %u is lost, reference %u at %" PRIu64, i,
			    r, top);
	}
}

/* What the disks say after a crash must be right. */
static void
inspect(const struct t_kit *k, const char *when)
{
	uint64_t top = 0, resync, events, bmev;
	struct mdc_sb s;
	unsigned i, r, nd = k->spec.ndev;
	uint32_t newest;
	int differ, any;

	for (i = 0; i < nd; i++) {
		if (mdc_sb_decode(m.disk[i], k->spec.version,
		    k->spec.devsize, 512, MDC_ORDER_LE, &s) != MDC_OK) {
			CHECK(0, "%s: member %u is bad", when, i);
			return;
		}
		if (s.role != MDC_ROLE_SPARE && s.events > top)
			top = s.events;
	}
	/* Linux takes the fields from the first of equals it is given. */
	for (r = 0; r < nd; r++) {
		if (mdc_sb_decode(m.disk[r], k->spec.version,
		    k->spec.devsize, 512, MDC_ORDER_LE, &s) != MDC_OK ||
		    s.role == MDC_ROLE_SPARE || s.events != top)
			continue;
		newest = 0;
		any = differ = 0;
		resync = events = bmev = 0;
		for (i = 0; i < nd; i++) {
			if (!linuxview(k, r, i, &resync, &events))
				continue;
			/* It may read the bitmap of any that it uses. */
			if (k->spec.bitmap &&
			    mdc_le64(k->bitmap[i] + 24) > bmev)
				bmev = mdc_le64(k->bitmap[i] + 24);
			CHECK(m.data[i] >= m.acked, "%s: member %u has write "
			    "%" PRIu32 " of %" PRIu32 " (version %s, level %"
			    PRId32 ", reference %u at %" PRIu64 ")", when, i,
			    m.data[i], m.acked,
			    mdc_strversion(k->spec.version), k->spec.level, r,
			    events);
			if (any && m.data[i] != newest)
				differ = 1;
			newest = m.data[i];
			any = 1;
		}
		if (differ) {
			CHECK(resync <= WHERE, "%s: copies differ, resync "
			    "from %" PRIu64, when, resync);
			/* No bit has been set in the bitmap. */
			CHECK(!k->spec.bitmap || events > bmev,
			    "%s: bitmap %" PRIu64 " is taken for current at %"
			    PRIu64, when, bmev, events);
		}
	}
}

/* One update, in which the machine may die.  Returns zero if it did. */
static int
update(struct t_kit *k, unsigned crash)
{
	uint8_t old[T_MAXDEV][MDC_SBSIZE];
	unsigned failed, good;
	uint64_t sec;
	uint32_t i, n;

	if (k->a.rounds == 0)
		return 1;
	do {
		failed = 0;
		for (i = 0; i < k->nm; i++) {
			if (!mdc_update_fill(&k->a, i, &sec, &n))
				continue;
			CHECK(n >= 1 && n <= 8, "%" PRIu32 " sectors", n);
			/* m[] and disk[] have the same order. */
			memcpy(old[i], m.disk[i], MDC_SBSIZE);
			if (t_rand() % 60 == 0)
				failed |= 1U << i;
			else if (crash == 0 || t_rand() % 2 == 0)
				memcpy(m.disk[i], k->raw[i],
				    (size_t)n * 512);
		}
		inspect(k, "in an update");
		for (good = 0, i = 0; i < k->nm; i++)
			if (k->m[i].state == MDC_M_ACTIVE &&
			    !(failed >> i & 1))
				good |= 1U << i;
		kept(k, good);
		if (crash != 0 && t_rand() % 2 == 0)
			return 0;
		for (i = 0; i < k->nm; i++)
			if (!(failed >> i & 1) &&
			    (k->m[i].state == MDC_M_ACTIVE ||
			    k->m[i].state == MDC_M_SPARE))
				memcpy(m.disk[i], k->raw[i], MDC_SBSIZE);
		for (i = 0; i < k->nm; i++)
			if ((failed >> i & 1) &&
			    mdc_update_failed(&k->a, i) != MDC_OK)
				return 0;
	} while (mdc_update_done(&k->a));
	inspect(k, "after an update");
	return 1;
}

/* Write to the array.  Zero if the machine died or the array did. */
static int
userwrite(struct t_kit *k)
{
	unsigned crash = t_rand() % 6 == 0, i, bad = 0;
	enum mdc_error e;

	if (mdc_update_begin(&k->a, MDC_EV_DIRTY, 0, 1) != MDC_OK)
		return 0;
	if (!update(k, crash))
		return 0;
	nwrite++;
	m.issued++;
	for (i = 0; i < k->nm; i++) {
		if (k->m[i].state != MDC_M_ACTIVE)
			continue;
		if (crash && t_rand() % 2 == 0)
			continue;
		if (t_rand() % 12 == 0)
			bad |= 1U << i;
		else
			m.data[i] = m.issued;
	}
	inspect(k, "in a write");
	if (crash)
		return 0;
	for (i = 0; i < k->nm; i++) {
		if (!(bad >> i & 1) || k->m[i].state != MDC_M_ACTIVE)
			continue;
		e = mdc_update_begin(&k->a, MDC_EV_FAIL, i, 1);
		if (e != MDC_OK)
			return 0;	/* the write is not acknowledged */
		nfail++;
		if (!update(k, t_rand() % 4 == 0))
			return 0;
	}
	m.acked = m.issued;
	inspect(k, "after a write");
	return 1;
}

static int
resync(struct t_kit *k)
{
	uint64_t limit = k->a.geom.level == 10 ? k->a.geom.sectors :
	    k->a.size, to;
	uint32_t i, src = MDC_NOMEMBER;

	if (k->a.resync == MDC_INSYNC || k->a.missing != 0)
		return 1;
	to = t_rand() % 2 == 0 ? limit :
	    k->a.resync + t_rand() % (limit - k->a.resync + 1);
	if (k->a.resync <= WHERE && to > WHERE)
		for (i = 0; i < k->nm; i++) {
			if (k->m[i].state != MDC_M_ACTIVE)
				continue;
			if (src == MDC_NOMEMBER)
				src = i;
			m.data[i] = m.data[src];
		}
	if (mdc_update_begin(&k->a, MDC_EV_RESYNC, to, 1) != MDC_OK)
		return 0;
	return update(k, t_rand() % 6 == 0);
}

/* Take what is on the disks, perhaps not all of them. */
static int
start(struct t_kit *k)
{
	unsigned i, away = t_rand() % 4 == 0 ? 1U << t_rand() % k->spec.ndev :
	    0;
	uint32_t newest = 0;

	nstart++;
	k->nm = k->spec.ndev;
	for (i = 0; i < k->nm; i++) {
		memcpy(k->raw[i], m.disk[i], MDC_SBSIZE);
		k->m[i].raw = k->raw[i];
	}
	t_decode(k);
	for (i = 0; i < k->nm; i++)
		if (away >> i & 1)
			k->m[i].why = MDC_E_MAGIC;
	if (mdc_assemble(&k->a, k->m, k->nm, k->roles, MDC_MAXDEV) != MDC_OK)
		return 0;
	mdc_allow_degraded(&k->a);
	if (k->a.writev != MDC_OK)
		return 0;
	for (i = 0; i < k->nm; i++)
		if (k->m[i].state == MDC_M_ACTIVE) {
			CHECK(m.data[i] >= m.acked || away != 0,
			    "member %u is old", i);
			if (m.data[i] > newest)
				newest = m.data[i];
		}
	/*
	 * If the only good member is away nothing can tell; go on from what
	 * is there, as the administrator has asked for it.
	 */
	if (newest < m.acked)
		return 0;
	/*
	 * Nor is there a cure for two halves that run one after the other
	 * without having seen each other.
	 */
	for (i = 0; i < k->nm; i++)
		if ((away >> i & 1) && k->m[i].sb.role != MDC_ROLE_SPARE &&
		    k->m[i].sb.events > k->a.events + 1)
			return 0;
	return 1;
}

static void
fresh(struct t_kit *k)
{
	static const enum mdc_version v[] = { MDC_V10, MDC_V12, MDC_V090 };
	struct t_spec s;
	unsigned i;

	memset(&s, 0, sizeof(s));
	s.version = v[t_rand() % 3];
	s.devsize = 16384;
	s.data_offset = s.version == MDC_V12 ? 2048 : 0;
	s.data_size = s.size = 14336;
	s.events = 100;
	s.resync = MDC_INSYNC;
	s.bitmap = t_rand() % 2;
	switch (t_rand() % 4) {
	case 0:
		s.level = 1;
		s.n = 2 + t_rand() % 2;
		break;
	case 1:
		s.level = 5;
		s.layout = 2;
		s.chunk = 8;
		s.n = 3 + t_rand() % 2;
		break;
	case 2:
		s.level = 6;
		s.layout = 2;
		s.chunk = 8;
		s.n = 5;
		break;
	default:
		s.level = 10;
		s.layout = 0x102;
		s.chunk = 8;
		s.n = 4;
		break;
	}
	s.ndev = s.n + t_rand() % 2;
	t_build(k, &s);
	memset(&m, 0, sizeof(m));
	for (i = 0; i < s.ndev; i++) {
		/* What a crash of Linux may have left behind, 3.3, 5.5. */
		if (s.bitmap)
			mdc_put64(k->bitmap[i] + 24, 99 + t_rand() % 4);
		if (i != 0 && i < s.n && t_rand() % 4 == 0) {
			if (s.version == MDC_V090) {
				mdc_putword64(k->raw[i], MDC_ORDER_LE,
				    S0_EVENTS, 99);
				mdc_putword64(k->raw[i], MDC_ORDER_LE,
				    S0_CPEVENTS, 99);
			} else
				mdc_put64(k->raw[i] + S1_EVENTS, 99);
		} else if (s.version != MDC_V090 && t_rand() % 8 == 0)
			mdc_put64(k->raw[i] + S1_RESYNC, 0);
		t_fix(k->raw[i], s.version);
		memcpy(m.disk[i], k->raw[i], MDC_SBSIZE);
	}
}

static void
crashes(struct t_kit *k, unsigned long steps)
{
	unsigned long n;
	int up = 0;

	fresh(k);
	for (n = 0; n < steps && t_failures < 20; n++) {
		if (!up) {
			inspect(k, "after a crash");
			up = start(k);
			if (!up) {
				ndied++;
				fresh(k);
			}
			continue;
		}
		switch (t_rand() % 8) {
		case 0:
		case 1:
		case 2:
		case 3:
			up = userwrite(k);
			break;
		case 4:
		case 5:
			if (mdc_update_begin(&k->a, MDC_EV_CLEAN, 0, 1) !=
			    MDC_OK)
				up = 0;
			else
				up = update(k, t_rand() % 6 == 0);
			break;
		case 6:
			up = resync(k);
			break;
		default:
			if (t_rand() % 4 == 0)
				up = 0;
			break;
		}
	}
	printf("t_update: %u starts, %u ends of an array, %u writes, "
	    "%u failures of members\n", nstart, ndied, nwrite, nfail);
}

int
main(int argc, char **argv)
{
	struct t_kit *k = t_alloc(1, sizeof(*k));

	if (argc < 2)
		return 2;
	vdir = argv[1];
	likelinux(k);
	preserved(k);
	requests(k);
	crashes(k, argc > 2 ? strtoul(argv[2], NULL, 10) : 400000);
	return t_result("t_update");
}
