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
 * Updating superblocks: the specification section 4.
 *
 * mdc_update_begin() is told what happened and decides whether the disks have
 * to learn about it.  If mdc_array.rounds is not zero afterwards, the caller
 * does this for each round:
 *
 *	do {
 *		for each member i
 *			if (mdc_update_fill(a, i, &sector, &nsect))
 *				write that much of members[i].raw there
 *		wait until all writes are durable
 *		for each member i whose write failed
 *			if (mdc_update_failed(a, i) != MDC_OK)
 *				give up
 *	} while (mdc_update_done(a));
 *
 * The writes of one round may go out in parallel.  Rounds must not overlap.
 * Only after the last one may the caller go on: start the data write after
 * MDC_EV_DIRTY, or report a write as completed after MDC_EV_FAIL.
 *
 * MDC_EV_CLEAN, and MDC_EV_RESYNC while the array is clean, say on disk that
 * the data is equal or fits the parity.  So the caches of all current members
 * have to be flushed before the call, and a member that cannot do it has to be
 * failed first, by an update of its own.  Otherwise a crash after the first
 * round could bring it back as current, without the data it has lost.
 *
 * No update gives a role to a member that had none, so there is no rebuild.  To
 * add that, the superblock of the new member has to be durable before those of
 * the others are written, 4.4; a single round cannot do it.
 *
 * The bitmap is left as it is.  5.5 allows that as long as the event count of
 * the superblocks is above the bitmap's before data is written: Linux then
 * takes the bitmap for stale and does a full resync after a crash.  For the
 * same reason the event count never steps back.
 */

#include "mdcore_impl.h"

/* Of mdc_member.asked: fail it, and it has not flushed its cache. */
#define	ASK_FAIL	0x01
#define	ASK_UNFLUSHED	0x02

/* 4.6: mark a member failed in memory.  Returns the updates it takes. */
static unsigned
mdc_fail(struct mdc_array *a, uint32_t i)
{
	struct mdc_member *m = &a->members[i];
	unsigned rounds = m->nowrite ? 0 : 1;

	/*
	 * A spare that is not ours to write may have the number of a member
	 * in use, so its failure must not get into the table.
	 */
	if (m->state == MDC_M_ACTIVE) {
		a->roles[m->role].member = MDC_NOMEMBER;
		a->missing++;
		/*
		 * Members one update behind are still taken for current, so
		 * leave this one two behind.
		 */
		rounds = 2;
	}
	m->state = MDC_M_FAILED;
	m->failing = !m->nowrite;
	return rounds;
}

/* MDC_EV_FAIL: may this one go?  "want" is the number of updates it takes. */
static enum mdc_error
mdc_begin_fail(struct mdc_array *a, uint64_t arg, unsigned *want)
{
	const struct mdc_member *m;

	if (arg >= a->nmembers)
		return MDC_E_RANGE;
	m = &a->members[arg];
	if (m->state != MDC_M_ACTIVE && m->state != MDC_M_SPARE)
		return MDC_E_RANGE;
	if (m->state == MDC_M_ACTIVE && !mdc_enough(a, (uint32_t)arg)) {
		if (!mdc_isparity(&a->geom))
			return MDC_E_LASTCOPY;
		a->broken = 1;
		return MDC_E_BROKEN;
	}
	*want = mdc_fail(a, (uint32_t)arg);
	return MDC_OK;
}

/*
 * What the disks may say when nothing is being written.  Nobody but us knows of
 * the places that a resync has left out, so for the disks it is not beyond the
 * first: whoever assembles the array next begins there, 3.5.  The parity is
 * believed or not in units of MDC_HOLE sectors.
 */
static uint64_t
mdc_target(const struct mdc_array *a)
{
	const uint64_t hole = mdc_hole_first(a);
	const uint64_t pos = a->resync < hole ? a->resync : hole;

	return a->geom.level != 5 || pos == MDC_INSYNC ? pos :
	    pos - pos % MDC_HOLE;
}

/*
 * MDC_EV_RESYNC.  The position may go back: a write that reached the others
 * but not the source undoes what has been done there.
 */
static enum mdc_error
mdc_begin_resync(struct mdc_array *a, uint64_t pos)
{
	const uint64_t end = mdc_sync_end(a);

	/* Without all members there is no parity to be made right. */
	if (a->missing != 0 && mdc_isparity(&a->geom))
		return MDC_E_DIRTYDEGRADED;
	if (pos > end)
		return MDC_E_RANGE;
	a->resync = pos == end && a->nholes == 0 ? MDC_INSYNC : pos;
	/* 4.4: the position goes to disk only between writes. */
	if (!a->dirty)
		a->target = mdc_target(a);
	return MDC_OK;
}

/* How many updates the event takes, given those it needs by itself. */
static unsigned
mdc_count(const struct mdc_array *a, enum mdc_event ev, unsigned want,
    uint32_t absent)
{

	if (want == 0 && (a->target != a->ondisk || a->mixed))
		want = 1;
	/*
	 * 4.7: a member that is missing from the start may come back, and must
	 * not be taken for current then.  It is the same as with one that
	 * fails, 4.6, except that it may even be one ahead of us: the last
	 * update before assembly may have reached no other.
	 */
	if (!a->started && absent != 0 && want < 3 &&
	    (want != 0 || ev == MDC_EV_DIRTY))
		want = 3;
	/* 5.5; assembly has made sure that the difference is small. */
	if (ev == MDC_EV_DIRTY && a->bitmap != MDC_BM_NONE &&
	    a->bitmap_events >= a->events + want)
		want = (unsigned)(a->bitmap_events - a->events) + 1;
	return want;
}

/*
 * arg depends on the event; now is the time in seconds.  On success
 * a->rounds says how many rounds of writes have to follow, often none.
 *
 * MDC_EV_DIRTY must be given before the first write after assembly even if
 * the array was found dirty, and MDC_EV_CLEAN only when no write is
 * outstanding.  MDC_E_LASTCOPY means that the member has not been failed and
 * the caller should report the error of the write; MDC_E_BROKEN that writes
 * have to stop for good.
 */
enum mdc_error
mdc_update_begin(struct mdc_array *a, enum mdc_event ev, uint64_t arg,
    uint64_t now)
{
	const uint32_t absent = a->missing;
	enum mdc_error error = MDC_OK;
	unsigned want = 0;
	uint32_t i;

	if (a->writev != MDC_OK)
		return a->writev;
	if (a->broken)
		return MDC_E_BROKEN;
	if (a->rounds != 0)
		return MDC_E_BUSY;
	/* 4.1: these have no state to keep. */
	if (a->geom.level <= 0)
		return ev == MDC_EV_FAIL ? MDC_E_LASTCOPY :
		    ev == MDC_EV_RESYNC ? MDC_E_RANGE : MDC_OK;
	if (a->events > MDC_MAXEVENTS)
		return MDC_E_EVENTS;

	a->target = a->ondisk;
	switch (ev) {
	case MDC_EV_DIRTY:
		a->dirty = 1;
		a->target = 0;
		break;
	case MDC_EV_CLEAN:
		a->dirty = 0;
		a->target = mdc_target(a);
		break;
	case MDC_EV_FAIL:
		error = mdc_begin_fail(a, arg, &want);
		break;
	case MDC_EV_RESYNC:
		if (a->resync == MDC_INSYNC)
			return MDC_OK;
		error = mdc_begin_resync(a, arg);
		break;
	default:
		return MDC_E_RANGE;
	}
	if (error != MDC_OK)
		return error;
	want = mdc_count(a, ev, want, absent);
	if (want == 0) {
		/* It was dirty before, with all members there. */
		if (ev == MDC_EV_DIRTY)
			a->started = 1;
		return MDC_OK;
	}

	/*
	 * 4.2: an update must be complete on all members before the next one
	 * begins.  If the last one before assembly was not, finish it.
	 */
	a->catchup = 0;
	for (i = 0; i < a->nmembers; i++)
		if (a->members[i].state == MDC_M_ACTIVE && a->members[i].lag)
			a->catchup = 1;
	a->again = 0;
	a->now = now;
	a->rounds = want + a->catchup;
	return MDC_OK;
}

static void
mdc_fill1(const struct mdc_array *a, const struct mdc_member *m)
{
	const uint32_t shared = MDC_F_BITMAP | MDC_F_RAID0_LAYOUT;
	const struct mdc_member *ref = &a->members[a->ref], *o;
	const uint8_t *src = ref->raw;
	uint8_t *raw = m->raw;
	uint32_t i, role;

	/* What a lagging member may have missed. */
	if (m->state == MDC_M_ACTIVE) {
		mdc_put32(raw + S1_FEATURES, (m->sb.features & ~shared) |
		    (ref->sb.features & shared));
		mdc_put32(raw + S1_BITMAP, (uint32_t)ref->sb.bitmap_off);
	}
	mdc_put32(raw + S1_NROLES, ref->sb.nroles);
	mdc_put64(raw + S1_SIZE, ref->sb.size);
	mdc_put32(raw + S1_LBS, ref->sb.lbs);
	if (raw != src)
		memcpy(raw + S1_ROLES, src + S1_ROLES,
		    (size_t)m->sb.maxdev * 2);
	if (a->catchup) {
		/* Not that of the reference if this one was dirty, 3.3. */
		mdc_put64(raw + S1_RESYNC, a->ondisk);
		return;
	}

	/* Only members that are here may keep a role. */
	for (i = 0; i < m->sb.maxdev; i++)
		if (mdc_le16(raw + S1_ROLES + (size_t)i * 2) < ref->sb.nroles)
			mdc_put16(raw + S1_ROLES + (size_t)i * 2,
			    MDC_ROLE_SPARE);
	for (i = 0; i < a->nmembers; i++) {
		o = &a->members[i];
		if (o->state == MDC_M_ACTIVE)
			role = o->role;
		else if (o->state == MDC_M_FAILED && o->failing)
			role = MDC_ROLE_FAILED;
		else
			continue;
		if (o->sb.number < m->sb.maxdev)
			mdc_put16(raw + S1_ROLES + (size_t)o->sb.number * 2,
			    role);
	}
	mdc_put64(raw + S1_RESYNC, a->target);
}

/* Write descriptor idx of m's superblock; from is NULL for an empty role. */
static void
mdc_descriptor(const struct mdc_member *m, const struct mdc_member *from,
    uint32_t idx, uint32_t state)
{
	const unsigned o = m->sb.order, d = S0_DISKS + idx * S0_DISKWORDS;
	unsigned w;

	for (w = 0; w < S0_DISKWORDS; w++)
		mdc_putword(m->raw, o, d + w, from == NULL ? 0 :
		    mdc_word(from->raw, o, S0_THIS + w));
	mdc_putword(m->raw, o, d + D0_NUMBER, idx);
	mdc_putword(m->raw, o, d + D0_ROLE, idx);
	if (from != NULL)
		state |= mdc_word(from->raw, o, S0_THIS + D0_STATE) &
		    (D0_WRITEMOSTLY | D0_FAILFAST);
	mdc_putword(m->raw, o, d + D0_STATE, state);
}

/* 1.5, 3.5: words 39 to 43 and the clean bit. */
static void
mdc_position090(const struct mdc_member *m, uint64_t target, uint64_t events)
{
	const unsigned ord = m->sb.order;
	uint32_t st, pos = UINT32_MAX;

	st = mdc_word(m->raw, ord, S0_STATE) & ~S0_ST_CLEAN;
	if (target == MDC_INSYNC)
		st |= S0_ST_CLEAN;
	else if (target < S0_MAXRESYNC)
		pos = (uint32_t)target;
	else
		pos = S0_MAXRESYNC;	/* a lower position is safe */
	mdc_putword(m->raw, ord, S0_STATE, st);
	mdc_putword64(m->raw, ord, S0_EVENTS, events);
	mdc_putword64(m->raw, ord, S0_CPEVENTS, target == 0 ? 0 : events);
	mdc_putword(m->raw, ord, S0_RESYNC, pos);
}

/* 4.3, last paragraph.  Returns zero if there is no descriptor for m. */
static int
mdc_fill090(const struct mdc_array *a, const struct mdc_member *m,
    uint64_t events)
{
	const struct mdc_member *ref = &a->members[a->ref], *o;
	const unsigned ord = m->sb.order;
	uint8_t *raw = m->raw;
	uint32_t i, r, idx, self = MDC_NOMEMBER, nactive = 0, nspare = 0;
	uint32_t nfailing = 0, nempty = 0;

	for (i = S0_UTIME; i < S0_DISKS; i++)
		mdc_putword(raw, ord, i, mdc_word(ref->raw, ord, i));
	if (a->catchup) {
		mdc_putword(raw, ord, S0_NDISKS,
		    mdc_word(ref->raw, ord, S0_NDISKS));
		for (i = S0_DISKS; i < S0_THIS; i++)
			mdc_putword(raw, ord, i, mdc_word(ref->raw, ord, i));
		self = m->role;
		goto copy;
	}

	for (r = 0; r < a->geom.n; r++) {
		i = a->roles[r].member;
		if (i == MDC_NOMEMBER) {
			/* Linux makes an exception for role 0. */
			mdc_descriptor(m, NULL, r,
			    r == 0 ? D0_REMOVED : D0_REMOVED | D0_FAILED);
			nempty += r != 0;
			continue;
		}
		if (&a->members[i] == m)
			self = r;
		mdc_descriptor(m, &a->members[i], r, D0_ACTIVE | D0_SYNC);
		nactive++;
	}
	for (idx = r, i = 0; i < a->nmembers && idx < MDC_MAXDEV090; i++) {
		o = &a->members[i];
		if (o->state == MDC_M_SPARE)
			nspare++;
		else if (o->state == MDC_M_FAILED && o->failing)
			nfailing++;
		else
			continue;
		if (o == m)
			self = idx;
		mdc_descriptor(m, o, idx,
		    o->state == MDC_M_SPARE ? 0 : D0_FAILED);
		idx++;
	}
	if (self == MDC_NOMEMBER)
		return 0;
	for (i = S0_DISKS + idx * S0_DISKWORDS; i < S0_THIS; i++)
		mdc_putword(raw, ord, i, 0);

	/* Linux counts empty roles as failed, but not a failed member. */
	mdc_putword(raw, ord, S0_NDISKS, nactive + nspare + nfailing);
	mdc_putword(raw, ord, S0_ACTIVE, nactive);
	mdc_putword(raw, ord, S0_WORKING, nactive + nspare);
	mdc_putword(raw, ord, S0_FAILED, nempty);
	mdc_putword(raw, ord, S0_SPARE, nspare);

	mdc_putword(raw, ord, S0_UTIME, (uint32_t)(a->now & UINT32_MAX));
copy:
	for (i = 0; i < S0_DISKWORDS; i++)
		mdc_putword(raw, ord, S0_THIS + i, mdc_word(raw, ord,
		    S0_DISKS + self * S0_DISKWORDS + i));
	mdc_position090(m, a->catchup ? a->ondisk : a->target, events);
	return 1;
}

/*
 * Bring the superblock of member i up to date for the current round.
 * Returns zero if it is not to be written, otherwise where and how much.
 */
int
mdc_update_fill(struct mdc_array *a, uint32_t i, uint64_t *sector,
    uint32_t *nsect)
{
	struct mdc_member *m;
	uint64_t events;

	if (a->rounds == 0 || i >= a->nmembers)
		return 0;
	m = &a->members[i];
	if (a->catchup ? m->state != MDC_M_ACTIVE || !m->lag :
	    m->state != MDC_M_ACTIVE &&
	    (m->state != MDC_M_SPARE || m->nowrite))
		return 0;

	events = a->events + (a->catchup ? 0 : 1);
	if (m->sb.version == MDC_V090) {
		if (!mdc_fill090(a, m, events))
			return 0;
		m->sb.number = mdc_word(m->raw, m->sb.order,
		    S0_THIS + D0_NUMBER);
		m->sb.checksum = mdc_sb_checksum(m->raw, &m->sb);
		mdc_putword(m->raw, m->sb.order, S0_CHECKSUM,
		    m->sb.checksum);
	} else {
		mdc_fill1(a, m);
		mdc_put64(m->raw + S1_EVENTS, events);
		if (!a->catchup)
			mdc_put64(m->raw + S1_UTIME,
			    a->now & (((uint64_t)1 << 40) - 1));
		m->sb.checksum = mdc_sb_checksum(m->raw, &m->sb);
		mdc_put32(m->raw + S1_CHECKSUM, m->sb.checksum);
	}
	m->sb.events = events;
	*sector = m->sb.sector;
	*nsect = m->sb.sbsecs;
	return 1;
}

/*
 * The write of a superblock has failed, and all others of the round have
 * finished: go on without this member, 4.3 item 3.
 */
enum mdc_error
mdc_update_failed(struct mdc_array *a, uint32_t i)
{
	unsigned rounds;

	if (a->rounds == 0 || i >= a->nmembers ||
	    (a->members[i].state != MDC_M_ACTIVE &&
	    a->members[i].state != MDC_M_SPARE))
		return MDC_E_RANGE;
	if (a->members[i].state == MDC_M_ACTIVE && !mdc_enough(a, i)) {
		a->broken = 1;
		a->rounds = 0;
		return MDC_E_BROKEN;
	}
	rounds = mdc_fail(a, i);
	if (rounds > a->again)
		a->again = (uint8_t)rounds;
	return MDC_OK;
}

/* A round is durable on all members left.  Nonzero if another must follow. */
int
mdc_update_done(struct mdc_array *a)
{
	uint32_t i;

	if (a->rounds == 0)
		return 0;
	if (a->catchup) {
		a->catchup = 0;
		for (i = 0; i < a->nmembers; i++)
			a->members[i].lag = 0;
	} else {
		a->events++;
		a->ondisk = a->target;
	}
	a->rounds--;
	if (a->rounds < a->again)
		a->rounds = a->again;
	a->again = 0;
	/* mdc_update_begin() has left room, but many members may fail. */
	if (a->rounds != 0 && a->events == UINT64_MAX) {
		a->broken = 1;
		a->rounds = 0;
		return 0;
	}
	if (a->rounds != 0)
		return 1;
	a->started = 1;
	a->mixed = 0;
	return 0;
}

/*
 * The same for a caller that cannot wait.  mdc_ask() may be called at any time,
 * also while an update is under way; the last question about the position, and
 * about dirty or clean, counts.  Then, and whenever the caller has done what
 * mdc_work() has told him, it is called again, until it returns
 * MDC_W_NOTHING:
 *
 *	MDC_W_FLUSH	flush the caches of all members in use; call
 *			mdc_work_failed() for those that cannot
 *	MDC_W_WRITE	one round of writes, durable as above; call
 *			mdc_work_failed() where that failed
 *
 * mdc_settled() says that all that was asked for is on the disks, or cannot get
 * there.  A write may start when the array is dirty and settled, and be reported
 * as done when it is settled again: a member that has failed is out of the
 * array before the disks say so, and if they never do it looks as good as the
 * others later, without the write.  After MDC_EV_FAIL the member is still in
 * use if it is the last copy, and the array is broken if there is no way to go
 * on.
 */
void
mdc_ask(struct mdc_array *a, enum mdc_event ev, uint64_t arg)
{

	switch (ev) {
	case MDC_EV_FAIL:
		if (arg < a->nmembers)
			a->members[arg].asked |= ASK_FAIL;
		break;
	case MDC_EV_DIRTY:
		a->askdirty = 1;
		a->askclean = 0;
		break;
	case MDC_EV_CLEAN:
		a->askclean = 1;
		a->askdirty = 0;
		a->flushed = 0;
		break;
	case MDC_EV_RESYNC:
		a->askresync = 1;
		a->askpos = arg;
		a->flushed = 0;
		break;
	}
}

int
mdc_settled(const struct mdc_array *a)
{
	uint32_t i;

	for (i = 0; i < a->nmembers; i++)
		if (a->members[i].asked)
			return 0;
	return a->work == MDC_W_NOTHING && !a->askdirty && !a->askclean &&
	    !a->askresync;
}

void
mdc_work_failed(struct mdc_array *a, uint32_t i)
{

	if (a->work == MDC_W_WRITE) {
		if (mdc_update_failed(a, i) == MDC_E_BROKEN)
			a->untold = 1;
	} else if (a->work == MDC_W_FLUSH && i < a->nmembers)
		a->members[i].asked |= ASK_FAIL | ASK_UNFLUSHED;
}

/*
 * Has a member that is still in use failed to flush its cache, or to take a
 * superblock and make it durable, since this was asked last?  It may have lost
 * what was written before, and says so only once: the next flush of the user has
 * to fail, even if the disk does it.
 */
int
mdc_unflushed(struct mdc_array *a)
{
	const int untold = a->untold;

	a->untold = 0;
	return untold;
}

/* Begin with the next thing that was asked for.  Zero if there is none. */
static int
mdc_work_next(struct mdc_array *a, uint64_t now)
{
	enum mdc_error e;
	uint32_t i;
	uint8_t asked;

	for (i = 0; i < a->nmembers; i++) {
		if ((asked = a->members[i].asked) == 0)
			continue;
		a->members[i].asked = 0;
		e = mdc_update_begin(a, MDC_EV_FAIL, i, now);
		/* Then what it has not got may not be called durable. */
		if (e != MDC_OK && (asked & ASK_UNFLUSHED) != 0) {
			a->askclean = a->askresync = 0;
			a->untold = 1;
		}
		return 1;
	}
	if (a->askdirty) {
		a->askdirty = 0;
		/* Without it no write may ever start. */
		if (mdc_update_begin(a, MDC_EV_DIRTY, 0, now) != MDC_OK)
			a->broken = 1;
		return 1;
	}
	if (!a->askclean && !a->askresync)
		return 0;
	/* 4.4, 4.5: only what is there for good may be called equal. */
	if (!a->flushed && (a->askclean || !a->dirty)) {
		a->flushed = 1;
		a->work = MDC_W_FLUSH;
		return 1;
	}
	if (a->askresync) {
		a->askresync = 0;
		(void)mdc_update_begin(a, MDC_EV_RESYNC, a->askpos, now);
	} else {
		a->askclean = 0;
		(void)mdc_update_begin(a, MDC_EV_CLEAN, 0, now);
	}
	return 1;
}

enum mdc_work
mdc_work(struct mdc_array *a, uint64_t now)
{
	uint32_t i;

	if (a->work == MDC_W_WRITE && mdc_update_done(a))
		return MDC_W_WRITE;
	a->work = MDC_W_NOTHING;
	while (a->writev == MDC_OK && !a->broken && mdc_work_next(a, now)) {
		if (a->rounds != 0)
			a->work = MDC_W_WRITE;
		if (a->work != MDC_W_NOTHING)
			return a->work;
	}
	/* Nothing more will get to the disks. */
	for (i = 0; i < a->nmembers; i++)
		a->members[i].asked = 0;
	a->askdirty = a->askclean = a->askresync = 0;
	return MDC_W_NOTHING;
}
