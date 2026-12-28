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

/* Putting members together: the specification sections 3 and 7. */

#include "mdcore_impl.h"

/*
 * 3.3 rule 1: the reference is the freshest member that is not a spare.  One
 * that does not consider itself failed is preferred among equals.
 */
static uint32_t
mdc_reference(const struct mdc_member *m, unsigned nm)
{
	uint32_t i, best = MDC_NOMEMBER;

	for (i = 0; i < nm; i++) {
		if (m[i].why != MDC_OK || m[i].sb.role == MDC_ROLE_SPARE)
			continue;
		if (best == MDC_NOMEMBER ||
		    m[i].sb.events > m[best].sb.events ||
		    (m[i].sb.events == m[best].sb.events &&
		    m[best].sb.role >= MDC_ROLE_JOURNAL &&
		    m[i].sb.role < MDC_ROLE_JOURNAL))
			best = i;
	}
	return best;
}

/* Was this member written by the last update, and does it name a role? */
static int
mdc_witness(const struct mdc_member *m)
{

	return m->role < MDC_ROLE_FAILED && !m->lag;
}

/*
 * 3.3: two tables of the same update may differ in one way.  The member with
 * this number failed while the update was under way: some call it failed, but
 * it is there, has got the update, and names the role the others gave it.
 */
static int
mdc_failed_midway(const struct mdc_array *a, uint32_t number, uint32_t x,
    uint32_t y)
{
	const uint32_t role = x < y ? x : y, gone = x < y ? y : x;
	const struct mdc_member *m;
	uint32_t i;

	if (role >= a->members[a->ref].sb.nroles || gone < MDC_ROLE_FAILED)
		return 0;
	for (i = 0; i < a->nmembers; i++) {
		m = &a->members[i];
		if (mdc_witness(m) && m->sb.number == number)
			return m->role == role;
	}
	return 0;
}

/* 3.3: members with the same event count must tell the same story. */
static int
mdc_agree(struct mdc_array *a, const struct mdc_member *m)
{
	const struct mdc_member *ref = &a->members[a->ref];
	const struct mdc_sb *x = &m->sb, *y = &ref->sb;
	uint32_t i, r, s;

	/* 7.3: the size means nothing for linear and RAID0. */
	if (x->nroles != y->nroles ||
	    (x->level > 0 && x->size != y->size) ||
	    x->layout != y->layout || x->chunk != y->chunk ||
	    x->lbs != y->lbs ||
	    mdc_hasbitmap(x) != mdc_hasbitmap(y) ||
	    ((x->features ^ y->features) & MDC_F_RAID0_LAYOUT))
		return 0;
	if (mdc_hasbitmap(x) && x->bitmap_off != y->bitmap_off)
		return 0;
	/* The tables may differ in length; past the end nobody has a role. */
	for (i = 0; i < x->maxdev || i < y->maxdev; i++) {
		r = mdc_sb_role(m->raw, x, i);
		s = mdc_sb_role(ref->raw, y, i);
		if (r == s)
			continue;
		if (!mdc_failed_midway(a, i, r, s))
			return 0;
		/* Let the first update settle it. */
		a->mixed = 1;
	}
	return 1;
}

/* 1.4 item 10, for a member whose own superblock may say something else. */
static int
mdc_toosmall(const struct mdc_member *ref, const struct mdc_member *m)
{

	return ref->sb.level > 0 && ref->sb.size > m->sb.data_size;
}

/*
 * Decide what one member is, 3.1 and 3.3.  Members that are of no use keep
 * MDC_M_REFUSED and the reason.
 */
static void
mdc_classify(struct mdc_array *a, struct mdc_member *m,
    const struct mdc_identity *id)
{
	const struct mdc_member *ref = &a->members[a->ref];
	uint32_t theirs;

	if (m->why != MDC_OK)
		return;
	if (!mdc_same_array(m->raw, &m->sb, id)) {
		m->refused = MDC_E_MISMATCH;
		return;
	}

	/*
	 * Spares need not have taken part in every update.  One that has a
	 * role in the table of the reference has not got the data: the update
	 * that gave it the role did not reach it, 3.3.  Leave it alone, and
	 * also one in the middle of a rebuild: with a higher event count its
	 * old data would be taken for good, 5.5.
	 */
	if (m->sb.role == MDC_ROLE_SPARE) {
		m->state = MDC_M_SPARE;
		m->nowrite = m->sb.maxdev != ref->sb.maxdev ||
		    mdc_toosmall(ref, m) ||
		    (m->sb.version != MDC_V090 &&
		    mdc_sb_role(ref->raw, &ref->sb, m->sb.number) !=
		    MDC_ROLE_SPARE) ||
		    (m->sb.features & MDC_F_RECOVERY);
		return;
	}

	/* The reference has the highest count, so this does not wrap. */
	if (a->events - m->sb.events > 1) {
		m->refused = MDC_E_STALE;
		return;
	}
	m->role = m->sb.role;
	if (m->sb.events != a->events) {
		m->lag = 1;
		/*
		 * Rule 3 takes the role from the reference.  If the two are
		 * different the member has missed becoming what it is said to
		 * be, and has not the data.  0.90 numbers failed members anew,
		 * but leaves nothing active behind at the old number.
		 */
		theirs = mdc_sb_role(ref->raw, &ref->sb, m->sb.number);
		if (theirs != m->role) {
			if (theirs >= ref->sb.nroles &&
			    theirs < MDC_ROLE_JOURNAL) {
				m->refused = MDC_E_ROLE;
				return;
			}
			m->role = theirs == MDC_ROLE_SPARE &&
			    m->sb.version != MDC_V090 ?
			    MDC_ROLE_SPARE : MDC_ROLE_FAILED;
		}
	}

	if (m->role == MDC_ROLE_SPARE) {
		m->state = MDC_M_SPARE;
		m->nowrite = 1;
		return;
	}
	if (m->role >= ref->sb.nroles) {
		/* The role of a journal is dealt with by its feature bit. */
		m->state = MDC_M_FAILED;
		return;
	}
	if (mdc_toosmall(ref, m)) {
		m->refused = MDC_E_SIZE;
		return;
	}
	m->state = m->sb.features & MDC_F_RECOVERY ?
	    MDC_M_RECOVERING : MDC_M_ACTIVE;
}

/*
 * Give the roles to the members.  A replacement gets one only if it is
 * complete and nobody else holds it (section 2).
 */
static void
mdc_roles(struct mdc_array *a, int replacements)
{
	struct mdc_member *m;
	uint32_t i, *holder;

	for (i = 0; i < a->nmembers; i++) {
		m = &a->members[i];
		if (m->state != MDC_M_ACTIVE && m->state != MDC_M_RECOVERING)
			continue;
		if (((m->sb.features & MDC_F_REPLACEMENT) != 0) !=
		    replacements)
			continue;
		holder = &a->roles[m->role].member;
		if (replacements && (m->state == MDC_M_RECOVERING ||
		    (*holder != MDC_NOMEMBER && !(a->members[*holder].
		    sb.features & MDC_F_REPLACEMENT)))) {
			m->state = MDC_M_REFUSED;
			m->refused = MDC_E_REPLACED;
		} else if (*holder != MDC_NOMEMBER) {
			if (a->readv == MDC_OK)
				a->readv = MDC_E_DUPROLE;
		} else
			*holder = i;
	}
}

/* Is there an in-sync member for this role, other than the one given? */
int
mdc_present(const struct mdc_array *a, uint32_t role, uint32_t except)
{
	uint32_t i = a->roles[role].member;

	return i != MDC_NOMEMBER && i != except &&
	    a->members[i].state == MDC_M_ACTIVE;
}

/*
 * 7.1 items 8 and 9: can the array do without the members it lacks, and
 * without member "except" (or MDC_NOMEMBER)?
 */
int
mdc_enough(const struct mdc_array *a, uint32_t except)
{
	const struct mdc_geom *g = &a->geom;
	uint32_t i, c, role, have = 0;
	uint64_t sec;

	for (i = 0; i < g->n; i++)
		have += (uint32_t)mdc_present(a, i, except);

	switch (g->level) {
	case 1:
		return have >= 1;
	case 4:
	case 5:
		return have + 1 >= g->n;
	case 6:
		return have + 2 >= g->n;
	case 10:
		/* 6.4; a very small array may have less than n chunks. */
		for (i = 0; i < g->n && i < g->chunks; i++) {
			for (c = 0; c < mdc_ncopies(g); c++)
				if (mdc_map(g, (uint64_t)i * g->chunk, c,
				    &role, &sec, NULL) == MDC_OK &&
				    mdc_present(a, role, except))
					break;
			if (c == mdc_ncopies(g))
				return 0;
		}
		return 1;
	default:
		return have == g->n;
	}
}

/* 3.5: where the resync position ends, in whatever it counts. */
uint64_t
mdc_sync_end(const struct mdc_array *a)
{

	return a->geom.level == 10 ? a->geom.sectors : a->size;
}

/* Below this the copies are equal, or the parity is right. */
uint64_t
mdc_position(const struct mdc_array *a)
{
	const uint64_t end = mdc_sync_end(a);

	return a->resync < end ? a->resync : end;
}

int
mdc_insync(const struct mdc_array *a)
{

	return a->resync == MDC_INSYNC;
}

/* Is there still an array, or have too many members failed? */
int
mdc_alive(const struct mdc_array *a)
{

	return !a->broken && (!mdc_isparity(&a->geom) ||
	    a->missing <= (a->geom.level == 6 ? 2U : 1U));
}

int
mdc_writable(const struct mdc_array *a)
{

	return a->writev == MDC_OK && !a->broken;
}

/*
 * Is a resync due?  It begins with the first write and not before, because
 * nothing is written to an array that is only read.
 */
int
mdc_resyncing(const struct mdc_array *a)
{

	return a->started && !mdc_insync(a) && mdc_writable(a) &&
	    !(mdc_isparity(&a->geom) && a->missing != 0) &&
	    (a->resync < mdc_sync_end(a) || mdc_hole_due(a));
}

/* The member that has this role and is in sync, or NULL. */
const struct mdc_member *
mdc_role_member(const struct mdc_array *a, uint32_t role)
{

	return role < a->geom.n && mdc_present(a, role, MDC_NOMEMBER) ?
	    &a->members[a->roles[role].member] : NULL;
}

/*
 * 5.5.  Every current member has a bitmap, and all must be good before we
 * write: the kernel that assembles the array next may read any of them.  The
 * bitmaps are written before the superblocks, so one may be ahead of all of
 * these; it can be that of any member, also one that is not in use.
 */
static enum mdc_error
mdc_check_bitmap(struct mdc_array *a)
{
	const struct mdc_member *m, *ref = &a->members[a->ref];
	struct mdc_bitmap bm;
	enum mdc_error e, error = MDC_OK;
	uint64_t covered;
	uint32_t i;

	a->bitmap = MDC_BM_CURRENT;
	covered = mdc_sync_end(a);
	for (i = 0; i < a->nmembers; i++) {
		m = &a->members[i];
		if (m->refused == MDC_E_MISMATCH)
			continue;
		if (m->bitmap == NULL || !mdc_hasbitmap(&m->sb) ||
		    m->sb.bitmap_off != ref->sb.bitmap_off)
			e = MDC_E_BITMAP;
		else
			e = mdc_bitmap_decode(m->bitmap, &m->sb, &bm);
		if (e == MDC_OK && bm.events > a->bitmap_events)
			a->bitmap_events = bm.events;
		if (m->state != MDC_M_ACTIVE)
			continue;
		if (e == MDC_OK)
			e = mdc_bitmap_fits(&m->sb, &bm, covered, m->devsize);
		if (e != MDC_OK) {
			if (error != MDC_E_BITMAPVER)
				error = e;
			continue;
		}
		/* We copy everything anyway, but mdinspect(1) tells. */
		if (bm.events < a->events || (bm.state & MDC_BM_ST_STALE))
			a->bitmap = MDC_BM_STALE;
	}
	if (error != MDC_OK)
		a->bitmap = MDC_BM_UNUSABLE;
	return error;
}

/*
 * 3.3: where members disagree about the resync position take the lowest.  One
 * that lags has a say too: if it is dirty and the reference clean, the crash
 * came when the array was being marked clean, and a writer that had not flushed
 * the caches may have left copies that differ.  With a member missing go by the
 * reference: a dirty array with parity would be refused.
 */
static void
mdc_find_position(struct mdc_array *a)
{
	const struct mdc_member *m;
	uint32_t i;

	/* 3.5: these have no notion of being in sync. */
	if (a->geom.level <= 0) {
		a->resync = MDC_INSYNC;
		return;
	}
	for (i = 0; i < a->nmembers; i++) {
		m = &a->members[i];
		if ((m->state != MDC_M_ACTIVE &&
		    m->state != MDC_M_RECOVERING) ||
		    m->sb.resync == a->members[a->ref].sb.resync ||
		    (m->lag && a->missing != 0))
			continue;
		a->mixed = 1;
		if (m->sb.resync < a->resync)
			a->resync = m->sb.resync;
	}
}

/* Section 7, given the members, the features and the geometry. */
static void
mdc_verdict(struct mdc_array *a, uint32_t features)
{
	const struct mdc_geom *g = &a->geom;
	const int parity = mdc_isparity(g);
	const uint32_t ppl = MDC_F_PPL | MDC_F_MULTIPPL;
	enum mdc_error e = MDC_OK;
	uint32_t i;

	if (features & MDC_F_BITMAP) {
		/* 7.1 item 13 */
		if (g->level <= 0) {
			a->readv = MDC_E_FEATCOMBO;
			return;
		}
		e = mdc_check_bitmap(a);
	}

	if (!mdc_enough(a, MDC_NOMEMBER))
		a->readv = MDC_E_MISSING;
	else if (parity && a->missing != 0 && a->resync != MDC_INSYNC)
		a->readv = MDC_E_DIRTYDEGRADED;
	else if ((features & ppl) && !parity)		/* 7.3 */
		a->readv = MDC_E_PPL;
	else if (e != MDC_OK && parity && a->missing != 0)
		/* In version 6 there may be stripes without parity. */
		a->readv = e;
	if (a->readv != MDC_OK)
		return;

	/* 7.2 */
	if (e != MDC_OK)
		a->writev = e;
	else if (features & ppl)
		a->writev = MDC_E_PPL;
	else if (features & MDC_F_BADBLOCKS)
		a->writev = MDC_E_BADBLOCKS;
	else if (features & MDC_F_RECOVERY)
		a->writev = MDC_E_RECOVERY;
	else if (features & MDC_F_REPLACEMENT)
		a->writev = MDC_E_REPLACEMENT;
	else if (a->events > MDC_MAXEVENTS ||
	    (a->bitmap_events > a->events &&
	    a->bitmap_events - a->events > MDC_MAXAHEAD))
		a->writev = MDC_E_EVENTS;
	for (i = 0; i < a->nmembers && a->writev == MDC_OK; i++)
		if (a->members[i].state == MDC_M_ACTIVE &&
		    a->members[i].sb.maxdev !=
		    a->members[a->ref].sb.maxdev)
			a->writev = MDC_E_MAXDEV;
	/*
	 * A policy: a crash during writes would leave the array dirty and
	 * degraded, and damage data nobody has written.  Last, so that
	 * mdc_allow_degraded() lifts nothing else.
	 */
	if (a->writev == MDC_OK && parity && a->missing != 0)
		a->writev = MDC_E_DEGRADED;
}

/*
 * Write to an array with parity although it has been assembled with a member
 * missing.  One that loses a member later does not need this.
 */
void
mdc_allow_degraded(struct mdc_array *a)
{

	if (a->writev == MDC_E_DEGRADED)
		a->writev = MDC_OK;
}

/* Never ask for a write to this array, whatever happens. */
void
mdc_read_only(struct mdc_array *a)
{

	if (a->writev == MDC_OK || a->writev == MDC_E_DEGRADED)
		a->writev = MDC_E_READONLY;
}

/*
 * Most bits are the same on all members.  Whatever stands against the array on
 * one of them stands against it.
 */
static uint32_t
mdc_features(const struct mdc_array *a)
{
	const uint32_t shared = MDC_F_BITMAP | MDC_F_RAID0_LAYOUT;
	const struct mdc_sb *ref = &a->members[a->ref].sb;
	const struct mdc_member *m;
	uint32_t i, f = 0;

	for (i = 0; i < a->nmembers; i++) {
		m = &a->members[i];
		if (m->refused == MDC_E_REPLACED)
			f |= MDC_F_REPLACEMENT;
		if (m->state == MDC_M_ACTIVE || m->state == MDC_M_RECOVERING)
			f |= m->sb.features;
	}
	f = (f & ~shared) | (ref->features & shared);
	return mdc_hasbitmap(ref) ? f : f & ~MDC_F_BITMAP;
}

/* 7.1 items 6, 11 and 12 */
static enum mdc_error
mdc_unsupported(uint32_t features)
{

	if (features & (MDC_F_RESHAPE | MDC_F_RESHAPE_BACK | MDC_F_NEWOFFSET))
		return MDC_E_RESHAPE;
	if (features & MDC_F_CLUSTERED)
		return MDC_E_CLUSTERED;
	if (features & MDC_F_JOURNAL)
		return MDC_E_JOURNAL;
	return MDC_OK;
}

/* Count the members that are missing, and work out the geometry. */
static enum mdc_error
mdc_shape(struct mdc_array *a, uint32_t features)
{
	const struct mdc_sb *sb = &a->members[a->ref].sb;
	const struct mdc_member *m;
	uint32_t i, empty = 0;

	for (i = 0; i < sb->nroles; i++) {
		if (a->roles[i].member == MDC_NOMEMBER) {
			a->missing++;
			empty++;
			continue;
		}
		m = &a->members[a->roles[i].member];
		if (m->state != MDC_M_ACTIVE)
			a->missing++;
		a->roles[i].size = m->sb.data_size;
	}
	/* 7.1 item 8; the geometry needs all of them. */
	if (empty != 0 && (sb->level == 0 || sb->level == -1))
		return MDC_E_MISSING;
	return mdc_geom_init(&a->geom, sb->level, sb->layout, sb->chunk,
	    sb->nroles, sb->size, (features & MDC_F_RAID0_LAYOUT) != 0,
	    a->roles);
}

/* Decide what the members are, and give them the roles. */
static enum mdc_error
mdc_sort(struct mdc_array *a, unsigned nroles)
{
	const struct mdc_member *ref = &a->members[a->ref];
	struct mdc_identity id;
	uint32_t i;

	/* First, or members would have roles that are not in the table. */
	if (ref->sb.nroles > nroles)
		return MDC_E_NOSPACE;
	mdc_identify(ref->raw, &ref->sb, &id);
	for (i = 0; i < a->nmembers; i++)
		mdc_classify(a, &a->members[i], &id);
	for (i = 0; i < a->nmembers; i++)
		if (i != a->ref && mdc_witness(&a->members[i]) &&
		    !mdc_agree(a, &a->members[i]))
			return MDC_E_DISAGREE;
	for (i = 0; i < ref->sb.nroles; i++) {
		memset(&a->roles[i], 0, sizeof(a->roles[i]));
		a->roles[i].member = MDC_NOMEMBER;
	}
	mdc_roles(a, 0);
	mdc_roles(a, 1);
	return a->readv;
}

/* 4.4: the copy that Linux makes the source of a resync of RAID1. */
static uint32_t
mdc_choose_source(const struct mdc_array *a)
{
	uint32_t r, i, slow = MDC_NOMEMBER;

	if (a->readv != MDC_OK || a->geom.level != 1)
		return MDC_NOMEMBER;
	for (r = 0; r < a->geom.n; r++) {
		if (!mdc_present(a, r, MDC_NOMEMBER))
			continue;
		i = a->roles[r].member;
		if (!(a->members[i].sb.flags & MDC_DF_WRITEMOSTLY))
			return i;
		if (slow == MDC_NOMEMBER)
			slow = i;
	}
	return slow;
}

/*
 * Assemble the nm members.  The caller has filled raw, bitmap, badlog,
 * devsize, sb and why, and should pass only members that belong together by
 * mdc_same_array(); others are refused.  roles has nroles entries and stays in
 * use as long as the array.
 *
 * Returns readv.  When it is MDC_OK the array can be read with
 * mdc_read_map(), and written if writev is MDC_OK as well.  The geometry is
 * valid only then.
 */
enum mdc_error
mdc_assemble(struct mdc_array *a, struct mdc_member *members, unsigned nm,
    struct mdc_role *roles, unsigned nroles)
{
	const struct mdc_sb *sb;
	struct mdc_member *m;
	uint32_t features = 0;
	unsigned j;

	memset(a, 0, sizeof(*a));
	a->members = members;
	a->nmembers = nm;
	a->roles = roles;
	a->source = MDC_NOMEMBER;
	for (j = 0; j < nm; j++) {
		m = &members[j];
		m->state = MDC_M_REFUSED;
		m->refused = m->why;
		m->role = MDC_ROLE_SPARE;
		m->lag = m->nowrite = m->failing = 0;
	}
	a->writev = MDC_E_NOMEMBER;
	a->ref = mdc_reference(members, nm);
	if (a->ref == MDC_NOMEMBER)
		return a->readv = MDC_E_NOMEMBER;

	sb = &members[a->ref].sb;
	a->events = sb->events;
	a->resync = sb->resync;
	a->size = sb->size;
	a->scan = a->scanend = a->slow = 0;
	a->nholes = 0;
	a->lbs = sb->lbs;
	a->readv = mdc_sort(a, nroles);
	if (a->readv == MDC_OK) {
		features = mdc_features(a);
		a->readv = mdc_unsupported(features);
	}
	if (a->readv == MDC_OK)
		a->readv = mdc_shape(a, features);
	if (a->readv == MDC_OK) {
		mdc_find_position(a);
		a->writev = MDC_OK;
		mdc_verdict(a, features);
		a->ondisk = a->resync;
		a->source = mdc_choose_source(a);
	}
	if (a->readv != MDC_OK)
		a->writev = a->readv;
	return a->readv;
}

/* Is what is in use of the array still as it was before it was assembled? */
static int
mdc_same_use(const struct mdc_array *old, const struct mdc_array *new)
{
	const struct mdc_geom *g = &old->geom, *h = &new->geom;
	uint32_t i;

	if (new->readv != MDC_OK || new->events != old->events ||
	    h->level != g->level || h->n != g->n || h->chunk != g->chunk ||
	    h->layout != g->layout || h->sectors != g->sectors ||
	    new->size != old->size)
		return 0;
	/* Neither may one lose its role, nor one that was refused get it. */
	for (i = 0; i < old->nmembers; i++)
		if ((new->members[i].state == MDC_M_ACTIVE) !=
		    (new->members[i].used != 0))
			return 0;
	return 1;
}

/*
 * The table has been extended to nm members after the array has come into use,
 * but nothing has been written.  Take the new ones if that changes nothing for
 * the user: what he has read must not become older, or newer, or that of
 * another copy (3.5).  Otherwise the array stays as it was, and the caller
 * forgets the new members.  A member newer than the array gives MDC_E_STALE:
 * it is the array that is out of date.
 */
enum mdc_error
mdc_join(struct mdc_array *a, unsigned nm)
{
	const struct mdc_array old = *a;
	const unsigned nroles = old.geom.n;
	uint32_t i;

	if (a->started || a->closed || a->broken || a->rounds != 0)
		return MDC_E_BUSY;
	if (a->readv != MDC_OK || nm <= a->nmembers)
		return MDC_E_RANGE;
	for (i = old.nmembers; i < nm; i++)
		if (a->members[i].why == MDC_OK &&
		    a->members[i].sb.role != MDC_ROLE_SPARE &&
		    a->members[i].sb.events > a->events)
			return MDC_E_STALE;
	/* These have no single source that could be kept. */
	if (a->resync != MDC_INSYNC &&
	    (a->geom.level == 10 || a->writev == MDC_E_BADBLOCKS))
		return MDC_E_BUSY;
	for (i = 0; i < nm; i++)
		a->members[i].used = i < old.nmembers &&
		    a->members[i].state == MDC_M_ACTIVE;
	(void)mdc_assemble(a, old.members, nm, old.roles, nroles);
	/* Those who write already must be able to go on. */
	if (old.writev == MDC_OK)
		mdc_allow_degraded(a);
	if (mdc_same_use(&old, a) &&
	    (old.writev != MDC_OK || a->writev == MDC_OK)) {
		a->source = old.source;
		if (old.writev == MDC_E_READONLY)
			mdc_read_only(a);
		return MDC_OK;
	}
	(void)mdc_assemble(a, old.members, old.nmembers, old.roles, nroles);
	a->source = old.source;
	a->writev = old.writev;
	return MDC_E_DISAGREE;
}

/*
 * A member is gone, and nothing has been written since assembly.  Do without
 * it, as if it had not been there then; the disks learn about it with the
 * first write.  Assembling again would not do: it refuses an array that is in
 * use, or takes members that were out of date for current when the only one
 * that knew better has gone.  Its superblock has to stay in memory.
 */
enum mdc_error
mdc_lost(struct mdc_array *a, uint32_t i)
{
	struct mdc_member *m;

	if (a->started || a->broken || a->rounds != 0)
		return MDC_E_BUSY;
	if (i >= a->nmembers)
		return MDC_E_RANGE;
	m = &a->members[i];
	a->closed = 1;
	if (m->state == MDC_M_ACTIVE) {
		a->roles[m->role].member = MDC_NOMEMBER;
		a->missing++;
	}
	m->state = MDC_M_FAILED;
	m->failing = 0;
	if (a->readv == MDC_OK && !mdc_enough(a, MDC_NOMEMBER))
		a->readv = a->writev = MDC_E_MISSING;
	return MDC_OK;
}

/*
 * Choose a member that can supply the data at this sector, and say how much
 * of it from there on, at most len.  Where the copies may differ, the choice
 * must not change from one read to the next (3.5), so it depends on nothing
 * but the state of the array.  It is also the copy that Linux makes the source
 * of a resync: the first in the order of 6.4, which for RAID10 is not always
 * the lowest role.  *secp counts from the start of the device.
 */
enum mdc_error
mdc_read_map(const struct mdc_array *a, uint64_t sector, uint64_t len,
    uint32_t *member, uint64_t *secp, uint64_t *lenp)
{
	const struct mdc_member *m;
	uint32_t c, role, best = MDC_NOMEMBER, i, source;
	uint64_t sec, n;
	int slow, bestslow = 0;

	if (a->readv != MDC_OK)
		return a->readv;
	source = mdc_resync_source(a);
	for (c = 0; c < mdc_ncopies(&a->geom); c++) {
		if (mdc_map(&a->geom, sector, c, &role, &sec, &n) != MDC_OK)
			return MDC_E_RANGE;
		i = a->roles[role].member;
		if (i == MDC_NOMEMBER)
			continue;
		m = &a->members[i];
		if (m->state != MDC_M_ACTIVE)
			continue;
		slow = a->geom.level != 1 || i == source ? 0 :
		    m->sb.flags & MDC_DF_WRITEMOSTLY ? 2 : 1;
		if (best != MDC_NOMEMBER && slow >= bestslow)
			continue;
		if (n > len)
			n = len;
		sec += m->sb.data_offset;
		if (m->sb.features & MDC_F_BADBLOCKS) {
			if (m->badlog == NULL)
				continue;
			n = mdc_badlog_good(m->badlog, &m->sb, sec, n);
			if (n == 0)
				continue;
		}
		best = i;
		bestslow = slow;
		*secp = sec;
		*lenp = n;
	}
	if (best == MDC_NOMEMBER)
		return MDC_E_UNREADABLE;
	*member = best;
	return MDC_OK;
}

/*
 * 4.4: whose data the others get when a RAID1 is resynchronized.  With RAID10
 * it differs from chunk to chunk; mdc_read_map() tells.
 */
uint32_t
mdc_resync_source(const struct mdc_array *a)
{

	if (a->source != MDC_NOMEMBER &&
	    a->members[a->source].state == MDC_M_ACTIVE)
		return a->source;
	return mdc_choose_source(a);
}

/*
 * May the caller read from the member with this role, and correct it when that
 * fails?  Until the first write nothing changes the disks, and only one copy
 * is used if they may differ (3.5) or must not be written.
 */
int
mdc_shown(const struct mdc_array *a, uint32_t role)
{

	if (a->readv != MDC_OK || !mdc_present(a, role, MDC_NOMEMBER))
		return 0;
	if (a->geom.level != 1 || a->started ||
	    (a->resync == MDC_INSYNC && a->writev == MDC_OK))
		return 1;
	return a->roles[role].member == mdc_resync_source(a);
}
