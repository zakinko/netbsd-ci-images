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
 * Single rules, each by a set of members made up for it: members that come
 * late or go before anything has been written, and conditions that no array
 * from Linux and no crash happens to meet.
 *
 * usage: t_rules
 */

#include "t_lib.h"

static struct t_kit kit;
static struct mdc_array *const a = &kit.a;

static void
build(enum mdc_version v, int32_t level, unsigned n, unsigned ndev,
    uint64_t resync)
{
	struct t_spec s;

	memset(&s, 0, sizeof(s));
	s.version = v;
	s.level = level;
	s.layout = level >= 5 && level <= 6 ? 2 : level == 10 ? 0x102 : 0;
	s.chunk = level > 1 ? 8 : 0;
	s.n = n;
	s.ndev = ndev;
	s.devsize = 16384;
	s.data_offset = v == MDC_V12 ? 2048 : 0;
	s.data_size = v == MDC_V12 ? 14336 : 16256;
	s.size = 14336;
	s.events = 100;
	s.resync = resync;
	t_build(&kit, &s);
}

static void
set64(unsigned i, size_t off, uint64_t v)
{

	mdc_put64(kit.raw[i] + off, v);
	t_fix(kit.raw[i], MDC_V12);
}

static void
setrole(unsigned i, unsigned number, uint32_t role)
{

	mdc_put16(kit.raw[i] + S1_ROLES + number * 2, role);
	t_fix(kit.raw[i], MDC_V12);
}

/* The first n members only; the others may join later. */
static enum mdc_error
first(unsigned n)
{

	t_decode(&kit);
	return mdc_assemble(a, kit.m, n, kit.roles, MDC_MAXDEV);
}

static uint32_t
source(uint64_t sector)
{
	uint64_t sec, len;
	uint32_t i;

	return mdc_read_map(a, sector, 1, &i, &sec, &len) == MDC_OK ? i :
	    MDC_NOMEMBER;
}

/* Carry out what is due; member "bad" fails its first write. */
static unsigned
rounds(uint32_t bad)
{
	uint64_t sec;
	uint32_t i, n;
	unsigned count = 0;

	if (a->rounds == 0)
		return 0;
	do {
		for (i = 0; i < a->nmembers; i++)
			if (mdc_update_fill(a, i, &sec, &n) && i == bad) {
				CHECK(mdc_update_failed(a, i) == MDC_OK,
				    "failed");
				bad = MDC_NOMEMBER;
			}
		count++;
	} while (mdc_update_done(a));
	return count;
}

/*
 * A RAID1 is in use with member 0 alone, member 1 is out of date.  When member
 * 0 goes, the old copy must not take its place.
 */
static void
only_one_goes(void)
{

	build(MDC_V12, 1, 2, 2, MDC_INSYNC);
	set64(1, S1_EVENTS, 98);
	CHECK(t_assemble(&kit) == MDC_OK && a->missing == 1 &&
	    kit.m[1].refused == MDC_E_STALE, "%s", mdc_strerror(a->readv));
	CHECK(mdc_lost(a, 0) == MDC_OK, "lost");
	CHECK(a->readv == MDC_E_MISSING && a->writev == MDC_E_MISSING &&
	    source(0) == MDC_NOMEMBER && !mdc_shown(a, 0) &&
	    !mdc_shown(a, 1), "the old copy is used");
	CHECK(mdc_update_begin(a, MDC_EV_DIRTY, 0, 1) != MDC_OK, "written");

	/* With a second good one it goes on, and nobody else may come. */
	build(MDC_V12, 1, 3, 3, 0);
	CHECK(first(2) == MDC_OK && source(0) == 0, "two of three");
	CHECK(mdc_lost(a, 0) == MDC_OK && a->readv == MDC_OK &&
	    a->writev == MDC_OK && a->missing == 2 && source(0) == 1 &&
	    mdc_shown(a, 1), "the other copy");
	CHECK(mdc_join(a, 3) == MDC_E_BUSY, "joined after a loss");
	CHECK(mdc_update_begin(a, MDC_EV_DIRTY, 0, 1) == MDC_OK &&
	    rounds(MDC_NOMEMBER) == 3 && a->events == 103, "%" PRIu64,
	    a->events);
	CHECK(mdc_lost(a, 1) == MDC_E_BUSY, "lost after a write");
}

/* An array that the caller has no room for stays out of his table. */
static void
no_room(void)
{
	struct mdc_role *few = t_alloc(4, sizeof(*few));
	uint32_t i;

	build(MDC_V12, 1, 10, 10, MDC_INSYNC);
	t_decode(&kit);
	CHECK(mdc_assemble(a, kit.m, 10, few, 4) == MDC_E_NOSPACE &&
	    a->writev == MDC_E_NOSPACE, "%s", mdc_strerror(a->readv));
	for (i = 0; i < 10; i++)
		CHECK(mdc_lost(a, i) == MDC_OK, "%" PRIu32, i);
	free(few);
}

/* The event count must not begin again from zero, whatever fails. */
static void
last_events(void)
{
	uint64_t sec;
	uint32_t i, n, failed = 0;

	build(MDC_V12, 1, 10, 10, MDC_INSYNC);
	for (i = 0; i < 10; i++)
		set64(i, S1_EVENTS, UINT64_MAX - 16);
	CHECK(t_assemble(&kit) == MDC_OK, "%s", mdc_strerror(a->readv));
	mdc_ask(a, MDC_EV_DIRTY, 0);
	CHECK(mdc_work(a, 1) == MDC_W_WRITE, "write");
	/* With ten members too few can fail to get here. */
	a->events = UINT64_MAX - 3;
	do {
		for (i = 0; i < 10; i++)
			if (mdc_update_fill(a, i, &sec, &n) && i == failed) {
				mdc_work_failed(a, i);
				failed++;
				break;
			}
	} while (mdc_work(a, 1) == MDC_W_WRITE);
	CHECK(a->events > UINT64_MAX - 3 && !mdc_writable(a),
	    "%" PRIu64 " after %" PRIu32, a->events, failed);
}

/* 4.6: the user learns that the last copy may have lost what he wrote. */
static void
lost_flush(void)
{
	unsigned n;

	for (n = 1; n <= 2; n++) {
		build(MDC_V12, 1, 2, n, MDC_INSYNC);
		CHECK(t_assemble(&kit) == MDC_OK, "RAID1");
		mdc_allow_degraded(a);
		mdc_ask(a, MDC_EV_DIRTY, 0);
		while (mdc_work(a, 1) != MDC_W_NOTHING)
			continue;
		CHECK(a->dirty && !mdc_unflushed(a), "written");
		mdc_ask(a, MDC_EV_CLEAN, 0);
		CHECK(mdc_work(a, 1) == MDC_W_FLUSH, "flush");
		mdc_work_failed(a, 0);
		while (mdc_work(a, 1) != MDC_W_NOTHING)
			continue;
		CHECK(mdc_writable(a) && a->dirty == (n == 1), "%u", n);
		CHECK(mdc_unflushed(a) == (n == 1), "%u", n);
		CHECK(!mdc_unflushed(a), "told twice");
	}
	/* One cannot flush, the other has failed for another reason. */
	build(MDC_V12, 1, 2, 2, MDC_INSYNC);
	CHECK(t_assemble(&kit) == MDC_OK, "RAID1");
	mdc_ask(a, MDC_EV_DIRTY, 0);
	while (mdc_work(a, 1) != MDC_W_NOTHING)
		continue;
	mdc_ask(a, MDC_EV_CLEAN, 0);
	CHECK(mdc_work(a, 1) == MDC_W_FLUSH, "flush");
	mdc_ask(a, MDC_EV_FAIL, 1);
	mdc_work_failed(a, 0);
	while (mdc_work(a, 1) != MDC_W_NOTHING)
		continue;
	CHECK(mdc_writable(a) && !a->dirty && !mdc_unflushed(a), "other");
	/* The same for the flush behind a superblock. */
	build(MDC_V12, 1, 2, 1, MDC_INSYNC);
	CHECK(t_assemble(&kit) == MDC_OK, "RAID1");
	mdc_allow_degraded(a);
	mdc_ask(a, MDC_EV_DIRTY, 0);
	CHECK(mdc_work(a, 1) == MDC_W_WRITE, "write");
	mdc_work_failed(a, 0);
	CHECK(mdc_work(a, 1) == MDC_W_NOTHING && !mdc_writable(a) &&
	    mdc_unflushed(a), "superblock");
}

/*
 * One device under two names has one id, two devices of one array have two,
 * also after their superblocks have been written.
 */
static void
devices(void)
{
	struct mdc_devid id[3], id2;
	static const enum mdc_version v[] = { MDC_V090, MDC_V12 };
	unsigned i, j, k;

	for (k = 0; k < nitems(v); k++) {
		build(v[k], 1, 3, 3, MDC_INSYNC);
		CHECK(t_assemble(&kit) == MDC_OK, "RAID1");
		for (i = 0; i < 3; i++)
			mdc_device(kit.raw[i], &kit.m[i].sb, &id[i]);
		for (i = 0; i < 3; i++)
			for (j = 0; j < 3; j++)
				CHECK((memcmp(&id[i], &id[j],
				    sizeof(id[0])) == 0) == (i == j),
				    "version %u: %u and %u", v[k], i, j);
		CHECK(mdc_update_begin(a, MDC_EV_FAIL, 0, 1) == MDC_OK, "fail");
		(void)rounds(MDC_NOMEMBER);
		for (i = 1; i < 3; i++) {
			mdc_device(kit.raw[i], &kit.m[i].sb, &id2);
			CHECK(memcmp(&id[i], &id2, sizeof(id2)) == 0,
			    "version %u: %u has changed", v[k], i);
		}
	}
}

/* A member that comes when the array is in use, but not written yet. */
static void
late(void)
{
	/* 3.5: it has a lower role, and what it has may be different. */
	build(MDC_V12, 1, 2, 2, 0);
	setrole(0, 0, 1);
	setrole(0, 1, 0);
	setrole(1, 0, 1);
	setrole(1, 1, 0);
	CHECK(first(1) == MDC_OK && source(0) == 0, "one");
	CHECK(mdc_join(a, 2) == MDC_OK && a->missing == 0 &&
	    kit.m[1].role == 0 && kit.m[1].state == MDC_M_ACTIVE, "joined");
	CHECK(source(0) == 0 && mdc_resync_source(a) == 0,
	    "another copy is read now");
	CHECK(mdc_shown(a, 1) && !mdc_shown(a, 0), "both are shown");
	CHECK(mdc_update_begin(a, MDC_EV_DIRTY, 0, 1) == MDC_OK &&
	    rounds(MDC_NOMEMBER) == 0 && mdc_shown(a, 0), "after a write");
	CHECK(mdc_join(a, 2) == MDC_E_BUSY, "joined after a write");

	/* Newer than the array, by one or more. */
	build(MDC_V12, 1, 2, 2, MDC_INSYNC);
	set64(1, S1_EVENTS, 101);
	CHECK(first(1) == MDC_OK && mdc_join(a, 2) == MDC_E_STALE &&
	    a->nmembers == 1 && a->readv == MDC_OK && source(0) == 0,
	    "a newer one");
	/* One that is out of date may be there, but is not used. */
	set64(1, S1_EVENTS, 98);
	CHECK(first(1) == MDC_OK && mdc_join(a, 2) == MDC_OK &&
	    a->missing == 1 && kit.m[1].state == MDC_M_REFUSED, "an old one");

	/* It is about another role, or says something else. */
	build(MDC_V12, 1, 3, 3, MDC_INSYNC);
	setrole(2, 2, 1);
	CHECK(first(2) == MDC_OK && mdc_join(a, 3) == MDC_E_DISAGREE &&
	    a->nmembers == 2 && a->readv == MDC_OK && a->missing == 1 &&
	    a->writev == MDC_OK && source(0) == 0, "%s",
	    mdc_strerror(a->readv));
	/* Nobody may lose his role because of it. */
	build(MDC_V12, 1, 3, 3, MDC_INSYNC);
	set64(1, S1_EVENTS, 99);
	setrole(2, 1, MDC_ROLE_FAILED);
	CHECK(first(2) == MDC_OK && a->missing == 1, "one behind");
	CHECK(mdc_join(a, 3) == MDC_E_DISAGREE && a->missing == 1 &&
	    kit.m[1].state == MDC_M_ACTIVE, "one lost its role");

	build(MDC_V12, 1, 2, 3, MDC_INSYNC);
	setrole(0, 2, 1);
	setrole(1, 2, 1);
	setrole(2, 2, 1);
	mdc_put32(kit.raw[1] + S1_FEATURES, MDC_F_REPLACEMENT);
	t_fix(kit.raw[1], MDC_V12);
	CHECK(first(2) == MDC_OK && a->missing == 0, "a replacement");
	CHECK(mdc_join(a, 3) == MDC_E_DISAGREE && a->missing == 0 &&
	    kit.m[1].state == MDC_M_ACTIVE, "it was replaced");

	/* What was decided stays decided. */
	build(MDC_V12, 5, 3, 3, MDC_INSYNC);
	CHECK(first(2) == MDC_OK && a->writev == MDC_E_DEGRADED, "degraded");
	mdc_read_only(a);
	CHECK(mdc_join(a, 3) == MDC_OK && a->missing == 0 &&
	    a->writev == MDC_E_READONLY, "%s", mdc_strerror(a->writev));
	build(MDC_V12, 5, 3, 3, MDC_INSYNC);
	setrole(2, 5, 1);
	CHECK(first(2) == MDC_OK, "degraded");
	mdc_allow_degraded(a);
	CHECK(mdc_join(a, 3) == MDC_E_DISAGREE && a->writev == MDC_OK,
	    "%s", mdc_strerror(a->writev));

	/* What is written degraded goes on so when a spare comes. */
	build(MDC_V12, 5, 3, 4, MDC_INSYNC);
	t_decode(&kit);
	kit.m[2] = kit.m[3];
	CHECK(mdc_assemble(a, kit.m, 2, kit.roles, MDC_MAXDEV) == MDC_OK,
	    "degraded");
	mdc_allow_degraded(a);
	CHECK(mdc_join(a, 3) == MDC_OK && a->writev == MDC_OK &&
	    a->missing == 1 && kit.m[2].state == MDC_M_SPARE, "%s",
	    mdc_strerror(a->writev));
	/* One that would stop the writes is not taken. */
	build(MDC_V12, 1, 3, 3, MDC_INSYNC);
	mdc_put32(kit.raw[2] + S1_MAXDEV, 64);
	t_fix(kit.raw[2], MDC_V12);
	CHECK(first(2) == MDC_OK && a->writev == MDC_OK &&
	    mdc_join(a, 3) == MDC_E_DISAGREE && a->writev == MDC_OK &&
	    a->nmembers == 2, "%s", mdc_strerror(a->writev));
	/* An array that could not record a failure takes no one back. */
	build(MDC_V12, 5, 3, 3, MDC_INSYNC);
	CHECK(first(2) == MDC_OK, "degraded");
	mdc_allow_degraded(a);
	CHECK(mdc_alive(a) && mdc_writable(a) &&
	    mdc_update_begin(a, MDC_EV_FAIL, 0, 1) == MDC_E_BROKEN &&
	    !mdc_alive(a) && !mdc_writable(a) &&
	    mdc_join(a, 3) == MDC_E_BUSY && mdc_lost(a, 1) == MDC_E_BUSY,
	    "broken");

	/* 3.5: nothing remembers which copies of RAID10 were read. */
	build(MDC_V12, 10, 4, 4, 0);
	CHECK(first(3) == MDC_OK && mdc_join(a, 4) == MDC_E_BUSY, "RAID10");
	build(MDC_V12, 10, 4, 4, MDC_INSYNC);
	CHECK(first(3) == MDC_OK && mdc_join(a, 4) == MDC_OK &&
	    a->missing == 0, "RAID10 in sync");
}

/* Only one copy is used until the first write, 3.5. */
static void
shown(void)
{

	build(MDC_V12, 1, 2, 2, MDC_INSYNC);
	CHECK(t_assemble(&kit) == MDC_OK && mdc_shown(a, 0) &&
	    mdc_shown(a, 1), "in sync");
	mdc_read_only(a);
	CHECK(mdc_shown(a, 0) && !mdc_shown(a, 1), "read-only");
	build(MDC_V12, 1, 2, 2, 100);
	kit.raw[0][S1_FLAGS] = MDC_DF_WRITEMOSTLY;
	t_fix(kit.raw[0], MDC_V12);
	CHECK(t_assemble(&kit) == MDC_OK && !mdc_shown(a, 0) &&
	    mdc_shown(a, 1) && source(0) == 1 && source(200) == 1,
	    "write-mostly");
	CHECK(mdc_lost(a, 1) == MDC_OK && source(0) == 0, "the only one");
	build(MDC_V12, 5, 3, 3, 0);
	CHECK(t_assemble(&kit) == MDC_OK && mdc_shown(a, 2), "RAID5");
}

/* The questions a caller asks. */
static void
questions(void)
{

	build(MDC_V12, 5, 3, 3, 100);
	CHECK(t_assemble(&kit) == MDC_OK && mdc_position(a) == 100 &&
	    !mdc_insync(a) && !mdc_resyncing(a), "before the first write");
	CHECK(mdc_role_member(a, 1) == &kit.m[1] &&
	    mdc_role_member(a, 3) == NULL, "roles");
	CHECK(mdc_update_begin(a, MDC_EV_DIRTY, 0, 1) == MDC_OK, "dirty");
	(void)rounds(MDC_NOMEMBER);
	CHECK(mdc_resyncing(a), "after it");
	CHECK(mdc_update_begin(a, MDC_EV_FAIL, 1, 1) == MDC_OK, "fail");
	(void)rounds(MDC_NOMEMBER);
	CHECK(!mdc_resyncing(a) && mdc_role_member(a, 1) == NULL &&
	    mdc_alive(a), "degraded");
	build(MDC_V12, 1, 2, 2, MDC_INSYNC);
	CHECK(t_assemble(&kit) == MDC_OK && mdc_position(a) == a->size &&
	    mdc_insync(a), "in sync");
}

/* 4.3, 4.6, 4.7: what an update says about roles without a member. */
static void
roles(void)
{

	/* Missing from the start: nothing knows why. */
	build(MDC_V12, 1, 3, 3, MDC_INSYNC);
	CHECK(first(2) == MDC_OK &&
	    mdc_update_begin(a, MDC_EV_DIRTY, 0, 1) == MDC_OK &&
	    rounds(MDC_NOMEMBER) == 3, "without the third");
	CHECK(mdc_le16(kit.raw[0] + S1_ROLES + 4) == MDC_ROLE_SPARE,
	    "0x%" PRIx32, mdc_le16(kit.raw[0] + S1_ROLES + 4));
	/* It has failed here. */
	CHECK(mdc_update_begin(a, MDC_EV_FAIL, 1, 1) == MDC_OK &&
	    rounds(MDC_NOMEMBER) == 2 &&
	    mdc_le16(kit.raw[0] + S1_ROLES + 2) == MDC_ROLE_FAILED,
	    "0x%" PRIx32, mdc_le16(kit.raw[0] + S1_ROLES + 2));

	/* A spare that fails while it is written gets the mark too. */
	build(MDC_V12, 1, 2, 3, MDC_INSYNC);
	CHECK(t_assemble(&kit) == MDC_OK && !kit.m[2].nowrite &&
	    mdc_update_begin(a, MDC_EV_DIRTY, 0, 1) == MDC_OK, "spare");
	CHECK(rounds(2) == 2 && a->missing == 0 &&
	    mdc_le16(kit.raw[0] + S1_ROLES + 4) == MDC_ROLE_FAILED,
	    "0x%" PRIx32, mdc_le16(kit.raw[0] + S1_ROLES + 4));

	/*
	 * One that we do not write does not: its number may be that of a
	 * member in use.
	 */
	build(MDC_V12, 1, 3, 4, MDC_INSYNC);
	mdc_put32(kit.raw[3] + S1_NUMBER, 1);
	setrole(3, 1, MDC_ROLE_SPARE);
	CHECK(t_assemble(&kit) == MDC_OK && kit.m[3].nowrite &&
	    a->missing == 0, "%s", mdc_strerror(a->readv));
	CHECK(mdc_update_begin(a, MDC_EV_FAIL, 3, 1) == MDC_OK &&
	    a->rounds == 0, "%u rounds", a->rounds);
	CHECK(mdc_update_begin(a, MDC_EV_DIRTY, 0, 1) == MDC_OK &&
	    rounds(MDC_NOMEMBER) == 1 &&
	    mdc_le16(kit.raw[0] + S1_ROLES + 2) == 1, "0x%" PRIx32,
	    mdc_le16(kit.raw[0] + S1_ROLES + 2));
}

/* Conditions of 1.1, 1.4, 5.1 and 7.2. */
static void
conditions(void)
{
	struct mdc_bitmap bm;
	struct mdc_sb old, new;
	uint8_t *r;

	/* Tables of different length are read, but not written. */
	build(MDC_V12, 1, 2, 2, MDC_INSYNC);
	mdc_put32(kit.raw[1] + S1_MAXDEV, 64);
	t_fix(kit.raw[1], MDC_V12);
	CHECK(t_assemble(&kit) == MDC_OK && a->writev == MDC_E_MAXDEV, "%s",
	    mdc_strerror(a->writev));

	/* The log on the superblock: it begins 7 sectors after its start. */
	build(MDC_V12, 1, 2, 2, MDC_INSYNC);
	r = kit.raw[0];
	mdc_put32(r + S1_FEATURES, MDC_F_BADBLOCKS);
	mdc_put32(r + S1_BBOFF, 7);
	mdc_put32(r + S1_MAXDEV, 1920);		/* 8 sectors */
	t_fix(r, MDC_V12);
	t_decode(&kit);
	CHECK(kit.m[0].why == MDC_E_BADLOG, "%s",
	    mdc_strerror(kit.m[0].why));
	mdc_put32(r + S1_BBOFF, 8);
	t_fix(r, MDC_V12);
	t_decode(&kit);
	CHECK(kit.m[0].why == MDC_OK, "%s", mdc_strerror(kit.m[0].why));

	/* The last sector of the bitmap on the first one of the data. */
	build(MDC_V12, 1, 2, 2, MDC_INSYNC);
	t_decode(&kit);
	memset(&bm, 0, sizeof(bm));
	bm.chunk = 1;
	kit.m[0].sb.bitmap_off = 2048 - 8 - 3;
	/* 14336 bits and 256 bytes are 4 sectors. */
	CHECK(mdc_bitmap_fits(&kit.m[0].sb, &bm, 14336, 16384) ==
	    MDC_E_BITMAP, "on the data");
	kit.m[0].sb.bitmap_off--;
	CHECK(mdc_bitmap_fits(&kit.m[0].sb, &bm, 14336, 16384) == MDC_OK,
	    "before the data");

	/* Seconds first, then the microseconds above them. */
	old = new = kit.m[0].sb;
	old.ctime = 1000 | (uint64_t)5 << 40;
	new.ctime = 1001;
	CHECK(mdc_sb_newer(&new, &old) && !mdc_sb_newer(&old, &new),
	    "seconds");
	new.ctime = 1000 | (uint64_t)6 << 40;
	CHECK(mdc_sb_newer(&new, &old) && !mdc_sb_newer(&old, &new) &&
	    !mdc_sb_newer(&old, &old), "microseconds");
}

/* mdc_work(): the order of things, and nothing is forgotten. */
static void
work(void)
{
	uint64_t sec;
	uint32_t n;

	build(MDC_V12, 1, 2, 2, MDC_INSYNC);
	CHECK(t_assemble(&kit) == MDC_OK && mdc_settled(a), "settled");
	mdc_ask(a, MDC_EV_DIRTY, 0);
	CHECK(!mdc_settled(a) && mdc_work(a, 1) == MDC_W_WRITE, "dirty");
	/* A member fails in the meantime. */
	mdc_ask(a, MDC_EV_FAIL, 1);
	CHECK(mdc_update_fill(a, 0, &sec, &n), "round");
	CHECK(mdc_work(a, 1) == MDC_W_WRITE && !mdc_settled(a) &&
	    kit.m[1].state == MDC_M_FAILED && a->dirty, "fail");
	CHECK(mdc_work(a, 1) == MDC_W_WRITE &&
	    mdc_work(a, 1) == MDC_W_NOTHING && mdc_settled(a) &&
	    a->events == 103, "%" PRIu64, a->events);

	/* Clean needs a flush, and the last copy cannot do it. */
	mdc_ask(a, MDC_EV_CLEAN, 0);
	CHECK(mdc_work(a, 1) == MDC_W_FLUSH, "flush");
	mdc_work_failed(a, 0);
	CHECK(mdc_work(a, 1) == MDC_W_NOTHING && mdc_settled(a) &&
	    a->dirty && a->events == 103, "clean without a flush");
	mdc_ask(a, MDC_EV_CLEAN, 0);
	CHECK(mdc_work(a, 1) == MDC_W_FLUSH && mdc_work(a, 1) == MDC_W_WRITE,
	    "flush");
	/* Too late to take it back; the next one follows. */
	mdc_ask(a, MDC_EV_DIRTY, 0);
	CHECK(mdc_work(a, 1) == MDC_W_WRITE && a->dirty &&
	    mdc_work(a, 1) == MDC_W_NOTHING, "dirty again");
	mdc_ask(a, MDC_EV_CLEAN, 0);
	CHECK(mdc_work(a, 1) == MDC_W_FLUSH, "flush");
	mdc_ask(a, MDC_EV_DIRTY, 0);
	CHECK(mdc_work(a, 1) == MDC_W_NOTHING && a->dirty, "taken back");

	/* No superblock can be written any more. */
	mdc_ask(a, MDC_EV_CLEAN, 0);
	CHECK(mdc_work(a, 1) == MDC_W_FLUSH && mdc_work(a, 1) == MDC_W_WRITE,
	    "flush");
	mdc_work_failed(a, 0);
	CHECK(mdc_work(a, 1) == MDC_W_NOTHING && a->broken &&
	    mdc_settled(a), "broken");

	/* The event count runs out while the array is in use. */
	build(MDC_V12, 1, 2, 2, MDC_INSYNC);
	CHECK(t_assemble(&kit) == MDC_OK, "RAID1");
	a->events = UINT64_MAX - 1;
	mdc_ask(a, MDC_EV_DIRTY, 0);
	CHECK(mdc_work(a, 1) == MDC_W_NOTHING && a->broken &&
	    mdc_settled(a), "dirty is impossible");
}

#define	R6_N	5
#define	R6_LEN	2		/* sectors */

/*
 * md_raid6.c: read one chunk of an array of which every pair of roles is
 * missing in turn, or cannot be read.
 */
static void
two_missing(int32_t level, uint32_t x, uint32_t y)
{
	static uint8_t disk[R6_N][R6_LEN * MDC_SECTOR];
	static uint8_t buf[R6_N][R6_LEN * MDC_SECTOR];
	struct mdc_r5role r[R6_N];
	struct mdc_r5op op;
	uint8_t *bufs[R6_N], have[R6_N], got[R6_LEN * MDC_SECTOR];
	uint32_t i, p, q, role, m;
	uint64_t row, msec, n, sector, sec;
	size_t j;
	const int enough = x == y || level == 6;

	build(MDC_V12, level, R6_N, R6_N, MDC_INSYNC);
	CHECK(t_assemble(&kit) == MDC_OK, "%s", mdc_strerror(a->readv));
	for (sector = 3; sector < a->geom.chunk * 40ULL; sector += 8) {
		CHECK(mdc_row_map(a, sector, R6_LEN, &role, &row, &msec, &n) ==
		    MDC_OK && n == R6_LEN, "map");
		mdc_parity(&a->geom, row, &p, &q);
		for (i = 0; i < R6_N; i++) {
			for (j = 0; j < sizeof(disk[i]); j++)
				disk[i][j] = (uint8_t)t_rand();
			bufs[i] = disk[i];
			have[i] = i != p && (level == 4 || i != q);
		}
		CHECK(mdc_rebuild(&a->geom, row, bufs, have,
		    sizeof(disk[0])) == MDC_OK, "parity");
		for (i = 0; i < R6_N; i++)
			r[i].buf = buf[i];
		op.roles = r;
		CHECK(mdc_raid6_setup(a, &op, sector, R6_LEN, got) == MDC_OK &&
		    mdc_raid6_step(a, &op, bufs, have) == MDC_R5_IO, "setup");
		for (i = 0; i < R6_N; i++) {
			CHECK(mdc_role_map(a, i, op.msec, op.len, &m, &sec) ==
			    MDC_OK && m == i && sec == 2048 + msec, "role");
			memset(buf[i], 0xa5, sizeof(buf[i]));
			if (i == x || i == y)
				r[i].failed = 1;
			else
				memcpy(buf[i], disk[i], sizeof(buf[i]));
		}
		CHECK(mdc_raid6_step(a, &op, bufs, have) == MDC_R5_DONE &&
		    (op.error == MDC_OK) == (enough ||
		    (role != x && role != y)), "level %" PRId32 " role %"
		    PRIu32 " without %" PRIu32 " and %" PRIu32 ": %s", level,
		    role, x, y, mdc_strerror(op.error));
		CHECK(op.error != MDC_OK ||
		    memcmp(got, disk[role], sizeof(got)) == 0, "data");
	}
	CHECK(mdc_raid6_setup(a, &op, 7, R6_LEN, got) == MDC_E_RANGE,
	    "across two chunks");
	a->resync = 0;
	CHECK(mdc_raid6_setup(a, &op, 3, R6_LEN, got) == MDC_E_UNREADABLE,
	    "above the position");
}

/* 4.6: a sector that could not be read is written, and read again. */
static void
repair(void)
{
	static uint8_t buf[2][MDC_SECTOR];
	struct mdc_r5role r[2];
	struct mdc_r5op op;
	uint8_t got[MDC_SECTOR];

	build(MDC_V12, 1, 2, 2, MDC_INSYNC);
	CHECK(t_assemble(&kit) == MDC_OK, "RAID1");
	r[0].buf = buf[0];
	r[1].buf = buf[1];
	op.roles = r;
	mdc_raid1_setup(a, &op, MDC_R5_READ, 0, 1, got);
	CHECK(mdc_raid1_step(a, &op) == MDC_R5_IO &&
	    r[0].todo == MDC_R5_GET && r[1].todo == MDC_R5_NOTHING, "first");
	r[0].failed = 1;
	CHECK(mdc_raid1_step(a, &op) == MDC_R5_IO &&
	    r[0].todo == MDC_R5_NOTHING && r[1].todo == MDC_R5_GET, "other");
	CHECK(mdc_raid1_step(a, &op) == MDC_R5_IO &&
	    r[0].todo == MDC_R5_PUT && r[1].todo == MDC_R5_NOTHING, "write");
	CHECK(mdc_raid1_step(a, &op) == MDC_R5_IO &&
	    r[0].todo == MDC_R5_GET && r[1].todo == MDC_R5_NOTHING, "again");
	r[0].failed = 1;
	CHECK(mdc_raid1_step(a, &op) == MDC_R5_FAIL && op.bad == 0, "fail");
}

/* mdc_copy_map(): the copies that may stand in for another. */
static void
copies(void)
{
	uint64_t sec;
	uint32_t i;

	build(MDC_V12, 1, 3, 3, 100);
	CHECK(first(2) == MDC_OK, "RAID1");
	CHECK(mdc_copy_map(a, 90, 10, 1, &i, &sec) == MDC_OK && i == 1 &&
	    sec == 2048 + 90, "copy 1");
	CHECK(mdc_copy_map(a, 91, 10, 1, &i, &sec) == MDC_E_UNREADABLE,
	    "above the position");
	CHECK(mdc_copy_map(a, 0, 1, 2, &i, &sec) == MDC_E_UNREADABLE,
	    "missing");
	CHECK(mdc_copy_map(a, 0, 1, 3, &i, &sec) == MDC_E_RANGE &&
	    mdc_copy_map(a, a->size, 1, 0, &i, &sec) == MDC_E_RANGE &&
	    mdc_copy_map(a, a->size - 1, 2, 0, &i, &sec) == MDC_E_RANGE &&
	    mdc_copy_map(a, UINT64_MAX, 2, 0, &i, &sec) == MDC_E_RANGE,
	    "outside");

	/* Chunks of 8 sectors on 0 and 1, then 2 and 3; two copies of each. */
	build(MDC_V12, 10, 4, 4, MDC_INSYNC);
	CHECK(t_assemble(&kit) == MDC_OK, "RAID10");
	CHECK(mdc_copy_map(a, 10, 6, 1, &i, &sec) == MDC_OK && i == 3 &&
	    sec == 2048 + 2, "member %" PRIu32 " sector %" PRIu64, i, sec);
	CHECK(mdc_copy_map(a, 10, 7, 1, &i, &sec) == MDC_E_UNREADABLE,
	    "across two chunks");
}

int
main(void)
{
	uint32_t x, y;

	only_one_goes();
	no_room();
	last_events();
	lost_flush();
	devices();
	late();
	shown();
	roles();
	questions();
	conditions();
	work();
	for (x = 0; x < R6_N; x++)
		for (y = 0; y <= x; y++) {
			two_missing(6, x, y);
			two_missing(4, x, y);
		}
	repair();
	copies();
	return t_result("t_rules");
}
