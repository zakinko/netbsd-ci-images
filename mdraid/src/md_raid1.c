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
 * Copies: repairing and writing RAID1, and finding another copy with RAID1 and
 * RAID10.  Sections 3.5, 4 and 6 of the specification.
 *
 * The caller does the same as for md_raid5.c, with mdc_raid1_step() in place
 * of mdc_raid5_step() and with one buffer: the buf of all roles is the same.
 * Reads need this only after an error.
 *
 *	- Writes that meet are done one after the other, or the copies could
 *	  end up with the data of different ones.
 *	- Above the resync position only the source of the resync is read.
 */

#include "mdcore_impl.h"

enum {
	R1_PLAN,		/* choose the copy to read */
	R1_GET,			/* reading role source */
	R1_REPAIR,		/* writing where it could not be read */
	R1_VERIFY,		/* reading that again */
	R1_PUT,			/* writing all copies */
	R1_END
};

static enum mdc_r5next
mdc_r1_end(struct mdc_r5op *op, enum mdc_error error)
{

	op->phase = R1_END;
	op->error = error;
	return MDC_R5_DONE;
}

static int
mdc_r1_present(const struct mdc_array *a, uint32_t role)
{

	return mdc_present(a, role, MDC_NOMEMBER);
}

static void
mdc_r1_forget(const struct mdc_array *a, struct mdc_r5op *op)
{
	uint32_t r;

	for (r = 0; r < a->geom.n; r++) {
		op->roles[r].todo = MDC_R5_NOTHING;
		op->roles[r].failed = 0;
	}
}

/*
 * The copy to read next, or MDC_NOMEMBER.  "repaired" marks those that could
 * not be read.  Above the resync position another copy may have something
 * else, which must not show up all of a sudden (3.5).  A resync may take it:
 * afterwards all copies have the same.
 */
static uint32_t
mdc_r1_choose(const struct mdc_array *a, const struct mdc_r5op *op)
{
	const uint32_t source = mdc_resync_source(a);
	uint32_t r;

	if (source == MDC_NOMEMBER)
		return MDC_NOMEMBER;
	r = a->members[source].role;
	if (!op->roles[r].repaired)
		return r;
	if (op->kind == MDC_R5_READ && op->msec + op->len > a->resync)
		return MDC_NOMEMBER;
	for (r = 0; r < a->geom.n; r++)
		if (mdc_r1_present(a, r) && !op->roles[r].repaired)
			return r;
	return MDC_NOMEMBER;
}

static enum mdc_r5next
mdc_r1_plan(const struct mdc_array *a, struct mdc_r5op *op)
{
	uint32_t r;

	if (a->broken)
		return mdc_r1_end(op, MDC_E_BROKEN);
	if (op->kind != MDC_R5_READ && a->writev != MDC_OK)
		return mdc_r1_end(op, a->writev);
	mdc_r1_forget(a, op);
	if (op->kind == MDC_R5_WRITE) {
		/*
		 * The user may change his data while it is being written, and
		 * all copies have to get the same.
		 */
		memcpy(op->roles[0].buf, op->roles[0].user,
		    (size_t)op->len * MDC_SECTOR);
		for (r = 0; r < a->geom.n; r++)
			if (mdc_r1_present(a, r))
				op->roles[r].todo = MDC_R5_PUT;
		op->phase = R1_PUT;
		return MDC_R5_IO;
	}
	r = mdc_r1_choose(a, op);
	if (r == MDC_NOMEMBER)
		return mdc_r1_end(op, MDC_E_UNREADABLE);
	op->roles[r].todo = MDC_R5_GET;
	op->parity = r;			/* the role that is read */
	op->phase = R1_GET;
	return MDC_R5_IO;
}

/* Do this to the copies that could not be read.  Zero if there are none. */
static int
mdc_r1_unread(const struct mdc_array *a, struct mdc_r5op *op,
    enum mdc_r5todo todo)
{
	uint32_t r;
	int n = 0;

	mdc_r1_forget(a, op);
	for (r = 0; r < a->geom.n; r++)
		if (op->roles[r].repaired && mdc_r1_present(a, r)) {
			op->roles[r].todo = todo;
			n++;
		}
	return n;
}

static enum mdc_r5next
mdc_r1_got(const struct mdc_array *a, struct mdc_r5op *op)
{
	const uint32_t from = op->parity;
	uint32_t r, n = 0;

	if (op->roles[from].failed) {
		op->roles[from].repaired = 1;
		return mdc_r1_plan(a, op);
	}
	if (op->kind == MDC_R5_READ) {
		memcpy(op->roles[0].user, op->roles[0].buf,
		    (size_t)op->len * MDC_SECTOR);
		if (op->nofix || !mdc_r1_unread(a, op, MDC_R5_PUT))
			return mdc_r1_end(op, MDC_OK);
		op->phase = R1_REPAIR;
		return MDC_R5_IO;
	}
	mdc_r1_forget(a, op);
	for (r = 0; r < a->geom.n; r++)
		if (r != from && mdc_r1_present(a, r)) {
			op->roles[r].todo = MDC_R5_PUT;
			n++;
		}
	/* The last copy is as it should be. */
	if (n == 0)
		return mdc_r1_end(op, MDC_OK);
	op->phase = R1_PUT;
	return MDC_R5_IO;
}

/*
 * Go on with an operation after what the last call has asked for.  What has
 * been read stays right when a member fails in between, 3.5.
 */
enum mdc_r5next
mdc_raid1_step(const struct mdc_array *a, struct mdc_r5op *op)
{
	uint32_t r;

	if (op->failing) {
		op->failing = 0;
		/* The user has got his data, but a write is not on all. */
		if (mdc_r1_present(a, op->bad))
			return mdc_r1_end(op, op->kind == MDC_R5_READ ?
			    MDC_OK : MDC_E_LASTCOPY);
	}
	if (op->phase == R1_PLAN)
		return mdc_r1_plan(a, op);
	if (op->phase == R1_GET)
		return mdc_r1_got(a, op);
	if (op->phase == R1_END)
		return MDC_R5_DONE;

	/* 4.6: the write is done only when the failures are on disk. */
	for (r = 0; r < a->geom.n; r++)
		if (op->roles[r].failed && mdc_r1_present(a, r)) {
			op->bad = r;
			op->failing = 1;
			return MDC_R5_FAIL;
		}
	if (op->phase == R1_REPAIR && mdc_r1_unread(a, op, MDC_R5_GET)) {
		op->phase = R1_VERIFY;
		return MDC_R5_IO;
	}
	return mdc_r1_end(op, op->kind != MDC_R5_READ && a->broken ?
	    MDC_E_BROKEN : MDC_OK);
}

/*
 * Set up an operation on len sectors, for which the buffer has room; data is
 * NULL for MDC_R5_RESYNC.  The caller has checked that they are in the array.
 */
void
mdc_raid1_setup(const struct mdc_array *a, struct mdc_r5op *op,
    enum mdc_r5kind kind, uint64_t sector, uint32_t len, uint8_t *data)
{
	uint32_t r;

	op->next = NULL;
	op->running = 0;
	op->kind = kind;
	op->nofix = a->writev != MDC_OK;
	op->msec = sector;
	op->len = len;
	op->phase = R1_PLAN;
	op->how = MDC_R5_DATAONLY;
	op->bad = MDC_NOMEMBER;
	op->parity = MDC_NOMEMBER;
	op->first = op->msec;
	op->all = op->len;
	op->failing = 0;
	op->corrected = 0;
	op->missing = a->missing;
	op->error = MDC_OK;
	for (r = 0; r < a->geom.n; r++) {
		op->roles[r].user = data;
		op->roles[r].repaired = 0;
	}
	mdc_r1_forget(a, op);
}

/* Like mdc_raid5_resync(). */
int
mdc_raid1_resync(struct mdc_array *a, uint32_t max, struct mdc_r5op *op)
{
	uint64_t sector;

	if (a->scan < a->resync)
		a->scan = a->resync;
	/* The position on disk may be anything, the sectors have 4096 bytes. */
	sector = a->scan - a->scan % 8;
	if (a->geom.level != 1 || sector >= a->size)
		return 0;
	mdc_raid1_setup(a, op, MDC_R5_RESYNC, sector,
	    a->size - sector < max ? (uint32_t)(a->size - sector) : max, NULL);
	return 1;
}

/*
 * Where copy number c has these sectors, for arrays that are only read.
 * Number 0 is the one of mdc_read_map() if that has no reason to take another;
 * the rest may only stand in for it if the copies are the same (3.5).
 */
enum mdc_error
mdc_copy_map(const struct mdc_array *a, uint64_t sector, uint32_t len,
    uint32_t c, uint32_t *member, uint64_t *secp)
{
	const struct mdc_member *m;
	uint64_t sec, n;
	uint32_t role;

	if (a->readv != MDC_OK)
		return a->readv;
	if (c >= mdc_ncopies(&a->geom) || len > a->geom.sectors ||
	    sector > a->geom.sectors - len ||
	    mdc_map(&a->geom, sector, c, &role, &sec, &n) != MDC_OK)
		return MDC_E_RANGE;
	if (sector + len > a->resync || n < len ||
	    !mdc_present(a, role, MDC_NOMEMBER))
		return MDC_E_UNREADABLE;
	*member = a->roles[role].member;
	m = &a->members[*member];
	*secp = m->sb.data_offset + sec;
	if ((m->sb.features & MDC_F_BADBLOCKS) && (m->badlog == NULL ||
	    mdc_badlog_good(m->badlog, &m->sb, *secp, len) != len))
		return MDC_E_UNREADABLE;
	return MDC_OK;
}
