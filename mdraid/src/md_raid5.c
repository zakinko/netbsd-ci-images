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
 * Reading and writing RAID5: the design, and sections 4 and 6.5 of
 * the specification.
 *
 * A request of the user is cut into operations by mdc_raid5_cut().  One covers
 * the same sectors on all members of a row, and in these sectors the request
 * has the same data chunks everywhere.  For each operation the caller does
 *
 *	mdc_raid5_enter(q, op);
 *	when mdc_raid5_next(q) returns it
 *		while ((next = mdc_raid5_step(a, op)) != MDC_R5_DONE) {
 *			if (next == MDC_R5_FAIL)
 *				MDC_EV_FAIL for the member with role op->bad,
 *				with all its rounds
 *			else
 *				for each role r with roles[r].todo set
 *					transfer op->len sectors from or to
 *					where mdc_role_map() says for op->msec;
 *					set roles[r].failed if that fails
 *		}
 *		report op->error
 *		mdc_raid5_leave(a, q, op);
 *
 * The array has to be dirty before a write is started.  Two rules make this
 * safe:
 *
 *	- Parity is only believed below the resync position.  Above it a write
 *	  computes it from all data, and nothing is reconstructed.
 *	- A write is not done before every member that did not take its share
 *	  has been recorded as failed.
 *
 * Data that cannot be read before the parity is known to be right is lost, and
 * nothing is put in its place.  The resync remembers where that is and goes on:
 * these places are treated like those above the position.  One is right again
 * when all of it has been written, or when it can be read again after a part of
 * it has been.  Until there is none left the array is not in sync.
 */

#include "mdcore_impl.h"

enum {
	R5_PLAN,		/* decide what to read */
	R5_GET,			/* reading what has been planned */
	R5_SOLVE,		/* reading all but role bad */
	R5_REPAIR,		/* writing role bad after a read error */
	R5_PUT,			/* writing the result */
	R5_END
};

static enum mdc_r5next
mdc_r5_end(struct mdc_r5op *op, enum mdc_error error)
{

	op->phase = R5_END;
	op->error = error;
	return MDC_R5_DONE;
}

/* The caller has to record that this member has failed, then step again. */
static enum mdc_r5next
mdc_r5_fail(struct mdc_r5op *op, uint32_t role)
{

	op->bad = role;
	op->failing = 1;
	return MDC_R5_FAIL;
}

/* ---- What the resync has left out. ---- */

/* In the lowest bit of a place: look at it again. */
#define	HOLE_AGAIN	1U
#define	HOLE_SECTOR(h)	((h) & ~(uint64_t)HOLE_AGAIN)

/* The first place that ends after this sector, or a->nholes. */
static uint32_t
mdc_hole_from(const struct mdc_array *a, uint64_t msec)
{
	uint32_t i;

	for (i = 0; i < a->nholes; i++)
		if (HOLE_SECTOR(a->holes[i]) + MDC_HOLE > msec)
			break;
	return i;
}

/* Is this sector, and with it all of its place, left out? */
static int
mdc_hole_at(const struct mdc_array *a, uint64_t msec)
{
	const uint32_t i = mdc_hole_from(a, msec);

	return i < a->nholes && HOLE_SECTOR(a->holes[i]) <= msec;
}

static void
mdc_hole_add(struct mdc_array *a, uint64_t msec)
{
	const uint32_t at = mdc_hole_from(a, msec);
	uint32_t i;

	for (i = a->nholes++; i > at; i--)
		a->holes[i] = a->holes[i - 1];
	a->holes[at] = msec;
}

static void
mdc_hole_remove(struct mdc_array *a, uint32_t i)
{

	for (a->nholes--; i < a->nholes; i++)
		a->holes[i] = a->holes[i + 1];
}

/* A place to be looked at again, or a->nholes. */
static uint32_t
mdc_hole_again(const struct mdc_array *a)
{
	uint32_t i;

	for (i = 0; i < a->nholes; i++)
		if (a->holes[i] & HOLE_AGAIN)
			break;
	return i;
}

int
mdc_hole_due(const struct mdc_array *a)
{

	return a->nholes == 0 || mdc_hole_again(a) < a->nholes;
}

uint64_t
mdc_hole_first(const struct mdc_array *a)
{

	return a->nholes == 0 ? MDC_INSYNC : HOLE_SECTOR(a->holes[0]);
}

/* In how many places of MDC_HOLE sectors there is data that is lost. */
uint32_t
mdc_unreadable(const struct mdc_array *a)
{

	return a->nholes;
}

/*
 * Below this the parity is right, except in the places above.  The position on
 * disk may be anything, but sectors have up to 4096 bytes.
 */
static uint64_t
mdc_r5_sure(const struct mdc_array *a)
{
	const uint64_t pos = a->scan > a->resync ? a->scan : a->resync;

	return pos == MDC_INSYNC ? pos : pos - pos % MDC_HOLE;
}

/* 3.5: does the parity fit the data in all of this? */
static int
mdc_r5_insync(const struct mdc_array *a, const struct mdc_r5op *op)
{
	const uint32_t i = mdc_hole_from(a, op->msec);

	return op->msec + op->len <= mdc_r5_sure(a) && (i == a->nholes ||
	    HOLE_SECTOR(a->holes[i]) >= op->msec + op->len);
}

/* Is it known to be right in no part of this? */
static int
mdc_r5_unsure(const struct mdc_array *a, const struct mdc_r5op *op)
{
	uint64_t s;

	if (op->msec >= mdc_r5_sure(a))
		return 1;
	for (s = op->msec; s < op->msec + op->len; s += MDC_HOLE - s % MDC_HOLE)
		if (!mdc_hole_at(a, s))
			return 0;
	return 1;
}

/*
 * Where to stop, so that the parity is right in all of an operation, or in no
 * part of it.  While the operation waits only a step of the resync that has been
 * set up before can change that.
 */
static uint64_t
mdc_r5_same(const struct mdc_array *a, uint64_t msec, uint64_t end)
{
	const uint64_t sure = mdc_r5_sure(a);
	uint32_t i;
	uint64_t hole;

	if (sure == MDC_INSYNC)
		return end;
	if (sure > msec && sure < end)
		end = sure;
	if (a->scanend > msec && a->scanend < end)
		end = a->scanend;
	i = mdc_hole_from(a, msec);
	if (i == a->nholes)
		return end;
	hole = HOLE_SECTOR(a->holes[i]);
	if (hole <= msec)
		hole += MDC_HOLE;
	return hole < end ? hole : end;
}

/* ---- Operations. ---- */

static int
mdc_r5_present(const struct mdc_array *a, uint32_t role)
{

	return mdc_present(a, role, MDC_NOMEMBER);
}

/* The first role that has no member, or MDC_NOMEMBER. */
static uint32_t
mdc_r5_lost(const struct mdc_array *a)
{
	uint32_t r;

	for (r = 0; r < a->geom.n; r++)
		if (!mdc_r5_present(a, r))
			return r;
	return MDC_NOMEMBER;
}

/* The first role from r on that had an error, or MDC_NOMEMBER. */
static uint32_t
mdc_r5_failed(const struct mdc_array *a, const struct mdc_r5op *op, uint32_t r)
{

	for (; r < a->geom.n; r++)
		if (op->roles[r].failed)
			return r;
	return MDC_NOMEMBER;
}

static void
mdc_r5_forget(const struct mdc_array *a, struct mdc_r5op *op)
{
	uint32_t r;

	for (r = 0; r < a->geom.n; r++) {
		op->roles[r].todo = MDC_R5_NOTHING;
		op->roles[r].failed = 0;
	}
}

/* 6.5: the parity is the XOR of the data, so each is that of all others. */
static void
mdc_r5_solve(const struct mdc_array *a, struct mdc_r5op *op, uint32_t role)
{
	const size_t size = (size_t)op->len * MDC_SECTOR;
	uint32_t r;

	memset(op->roles[role].buf, 0, size);
	for (r = 0; r < a->geom.n; r++)
		if (r != role)
			mdc_xor(op->roles[role].buf, op->roles[r].buf, size);
}

/*
 * Something that the write needs for the new parity cannot be read.  Where the
 * parity is not known to be right it need not be so afterwards.  With the old
 * data and the old parity it stays as wrong as it was, and as right, for those
 * who work out the lost data from it all the same.  If one of these two cannot
 * be read either then nobody can do that any more, and the parity is left alone.
 * One place after the other, so that this is so only where it has to be.
 */
static int
mdc_r5_cheaper(const struct mdc_array *a, struct mdc_r5op *op)
{
	const uint32_t at = (uint32_t)(op->msec % MDC_HOLE);
	const uint32_t lost = mdc_r5_lost(a);

	if (op->kind != MDC_R5_WRITE || !mdc_r5_unsure(a, op) ||
	    (lost != MDC_NOMEMBER && op->roles[lost].user != NULL))
		return 0;
	if (at + op->len > MDC_HOLE) {
		op->len = MDC_HOLE - at;
		return 1;
	}
	op->tried = op->how == MDC_R5_COMPUTE ? 1 : 2;
	return 1;
}

/*
 * Read everything but one role in order to work it out: either it has no
 * member, or its member could not read it.
 */
static enum mdc_r5next
mdc_r5_gather(const struct mdc_array *a, struct mdc_r5op *op, uint32_t role)
{
	const uint32_t missing = mdc_r5_present(a, role) ? 0 : 1;
	uint32_t r;

	if (a->missing != missing)
		return mdc_r5_end(op, MDC_E_UNREADABLE);
	if (!mdc_r5_insync(a, op))
		return mdc_r5_end(op, missing != 0 ? MDC_E_DIRTYDEGRADED :
		    MDC_E_UNREADABLE);
	mdc_r5_forget(a, op);
	for (r = 0; r < a->geom.n; r++)
		if (r != role)
			op->roles[r].todo = MDC_R5_GET;
	op->bad = role;
	op->phase = R5_SOLVE;
	return MDC_R5_IO;
}

/* What a write has to read, or MDC_E_DIRTYDEGRADED. */
static enum mdc_error
mdc_r5_choose(const struct mdc_array *a, struct mdc_r5op *op)
{
	const uint32_t lost = mdc_r5_lost(a);
	uint32_t r, nnew = 0;

	for (r = 0; r < a->geom.n; r++)
		nnew += op->roles[r].user != NULL;

	if (lost == op->parity) {
		op->how = MDC_R5_DATAONLY;
	} else if (lost == MDC_NOMEMBER) {
		op->how = mdc_r5_insync(a, op) &&
		    nnew + 1 < a->geom.ndata - nnew ?
		    MDC_R5_CHANGE : MDC_R5_COMPUTE;
	} else if (op->roles[lost].user == NULL) {
		/*
		 * Only the parity knows the missing data.  If it is wrong it
		 * stays as wrong as it was, and nobody reads it.
		 */
		op->how = MDC_R5_CHANGE;
	} else {
		/* The new data would be nowhere it can be read from. */
		if (!mdc_r5_insync(a, op))
			return MDC_E_DIRTYDEGRADED;
		op->how = MDC_R5_COMPUTE;
	}
	if (op->tried != 0 && op->how != MDC_R5_DATAONLY)
		op->how = op->tried == 1 ? MDC_R5_CHANGE : MDC_R5_DATAONLY;
	if (op->tried != 0)
		op->unfit = 1;
	return MDC_OK;
}

static int
mdc_r5_wanted(const struct mdc_r5op *op, uint32_t r)
{
	const int isnew = op->roles[r].user != NULL;

	if (op->kind == MDC_R5_READ)
		return isnew;
	if (op->kind == MDC_R5_RESYNC)
		return 1;
	switch (op->how) {
	case MDC_R5_CHANGE:
		return isnew || r == op->parity;
	case MDC_R5_COMPUTE:
		return !isnew && r != op->parity;
	default:
		return 0;
	}
}

/* Give the user what has been read. */
static enum mdc_r5next
mdc_r5_deliver(const struct mdc_array *a, struct mdc_r5op *op)
{
	uint32_t r;

	for (r = 0; r < a->geom.n; r++)
		if (op->roles[r].user != NULL)
			memcpy(op->roles[r].user, op->roles[r].buf,
			    (size_t)op->len * MDC_SECTOR);
	return mdc_r5_end(op, MDC_OK);
}

/*
 * All that is needed for the new parity has been read.  The user may change
 * his data while it is being written, so take a copy, and never look at the
 * original again: the parity has to fit what goes to the disk.
 */
static enum mdc_r5next
mdc_r5_put(const struct mdc_array *a, struct mdc_r5op *op)
{
	const size_t size = (size_t)op->len * MDC_SECTOR;
	uint8_t *parity = op->roles[op->parity].buf;
	struct mdc_r5role *role;
	uint32_t r;

	mdc_r5_forget(a, op);
	for (r = 0; r < a->geom.n; r++) {
		role = &op->roles[r];
		if (role->user == NULL)
			continue;
		if (op->how == MDC_R5_CHANGE)
			mdc_xor(parity, role->buf, size);
		memcpy(role->buf, role->user, size);
		if (op->how == MDC_R5_CHANGE)
			mdc_xor(parity, role->buf, size);
		if (mdc_r5_present(a, r))
			role->todo = MDC_R5_PUT;
	}
	if (op->how != MDC_R5_DATAONLY) {
		if (op->how == MDC_R5_COMPUTE)
			mdc_r5_solve(a, op, op->parity);
		op->roles[op->parity].todo = MDC_R5_PUT;
	}
	op->phase = R5_PUT;
	return MDC_R5_IO;
}

/* 4.4: write the parity if it is not what it should be. */
static enum mdc_r5next
mdc_r5_correct(const struct mdc_array *a, struct mdc_r5op *op)
{
	const size_t size = (size_t)op->len * MDC_SECTOR;
	const struct mdc_r5role *parity = &op->roles[op->parity];
	uint32_t r;
	size_t i;

	if (!parity->failed) {
		/* All together must give zero. */
		for (r = 0; r < a->geom.n; r++)
			if (r != op->parity)
				mdc_xor(parity->buf, op->roles[r].buf, size);
		for (i = 0; i < size && parity->buf[i] == 0; i++)
			continue;
		if (i == size)
			return mdc_r5_end(op, MDC_OK);
	}
	mdc_r5_forget(a, op);
	mdc_r5_solve(a, op, op->parity);
	op->roles[op->parity].todo = MDC_R5_PUT;
	op->corrected = 1;
	op->phase = R5_PUT;
	return MDC_R5_IO;
}

static enum mdc_r5next	mdc_r5_plan(const struct mdc_array *,
			    struct mdc_r5op *);

static enum mdc_r5next
mdc_r5_got(const struct mdc_array *a, struct mdc_r5op *op)
{
	const uint32_t bad = mdc_r5_failed(a, op, 0);

	if (op->kind == MDC_R5_RESYNC && (bad == MDC_NOMEMBER ||
	    (bad == op->parity &&
	    mdc_r5_failed(a, op, bad + 1) == MDC_NOMEMBER)))
		return mdc_r5_correct(a, op);
	if (bad == MDC_NOMEMBER)
		return op->kind == MDC_R5_READ ? mdc_r5_deliver(a, op) :
		    mdc_r5_put(a, op);
	/*
	 * 4.6: a read error alone is no failure.  It is one if the sectors
	 * still cannot be read after they have been written.
	 */
	if (op->roles[bad].repaired) {
		op->phase = R5_PLAN;
		return mdc_r5_fail(op, bad);
	}
	if (mdc_r5_cheaper(a, op))
		return mdc_r5_plan(a, op);
	return mdc_r5_gather(a, op, bad);
}

static enum mdc_r5next
mdc_r5_plan(const struct mdc_array *a, struct mdc_r5op *op)
{
	const uint32_t lost = mdc_r5_lost(a);
	enum mdc_error e;
	uint32_t r, n = 0;

	if (!mdc_alive(a))
		return mdc_r5_end(op, MDC_E_BROKEN);
	if (op->kind != MDC_R5_READ && a->writev != MDC_OK)
		return mdc_r5_end(op, a->writev);
	if (op->kind == MDC_R5_RESYNC && a->missing != 0)
		return mdc_r5_end(op, MDC_E_DIRTYDEGRADED);
	if (op->kind == MDC_R5_READ && lost != MDC_NOMEMBER &&
	    op->roles[lost].user != NULL)
		return mdc_r5_gather(a, op, lost);
	if (op->kind == MDC_R5_WRITE &&
	    (e = mdc_r5_choose(a, op)) != MDC_OK)
		return mdc_r5_end(op, e);

	mdc_r5_forget(a, op);
	for (r = 0; r < a->geom.n; r++)
		if (mdc_r5_wanted(op, r)) {
			op->roles[r].todo = MDC_R5_GET;
			n++;
		}
	op->phase = R5_GET;
	return n != 0 ? MDC_R5_IO : mdc_r5_got(a, op);
}

/* Everything but role op->bad has been read, or should have been. */
static enum mdc_r5next
mdc_r5_solved(const struct mdc_array *a, struct mdc_r5op *op)
{

	if (mdc_r5_failed(a, op, 0) != MDC_NOMEMBER)
		return mdc_r5_end(op, MDC_E_UNREADABLE);
	mdc_r5_solve(a, op, op->bad);
	if (!mdc_r5_present(a, op->bad) || op->nofix)
		return mdc_r5_deliver(a, op);
	mdc_r5_forget(a, op);
	op->roles[op->bad].todo = MDC_R5_PUT;
	op->phase = R5_REPAIR;
	return MDC_R5_IO;
}

/* This part of the operation is done; go on with what mdc_r5_cheaper() left. */
static enum mdc_r5next
mdc_r5_onward(const struct mdc_array *a, struct mdc_r5op *op)
{
	const uint32_t done = op->len;
	const uint64_t left = op->first + op->all - (op->msec + done);
	uint32_t r;

	if (left == 0)
		return mdc_r5_end(op, MDC_OK);
	op->msec += done;
	op->len = left < MDC_HOLE ? (uint32_t)left : MDC_HOLE;
	for (r = 0; r < a->geom.n; r++)
		if (op->roles[r].user != NULL)
			op->roles[r].user += (size_t)done * MDC_SECTOR;
	op->tried = 0;
	return mdc_r5_plan(a, op);
}

/* 4.6: the write is done only when the failures are on disk. */
static enum mdc_r5next
mdc_r5_written(const struct mdc_array *a, struct mdc_r5op *op)
{
	uint32_t r, lost;

	for (r = 0; r < a->geom.n; r++)
		if (op->roles[r].failed && mdc_r5_present(a, r))
			return mdc_r5_fail(op, r);
	if (!mdc_alive(a))
		return mdc_r5_end(op, MDC_E_BROKEN);
	lost = mdc_r5_lost(a);
	/* A resync cannot go on, and new data must not be unreadable. */
	if (lost != MDC_NOMEMBER && (op->kind == MDC_R5_RESYNC ||
	    (op->roles[lost].user != NULL && !mdc_r5_insync(a, op))))
		return mdc_r5_end(op, MDC_E_DIRTYDEGRADED);
	return mdc_r5_onward(a, op);
}

/*
 * Go on with an operation after what the last call has asked for.  The array
 * may have changed in between, because of a failure that others have met.
 */
enum mdc_r5next
mdc_raid5_step(const struct mdc_array *a, struct mdc_r5op *op)
{

	if (op->failing) {
		op->failing = 0;
		if (mdc_r5_present(a, op->bad))
			return mdc_r5_end(op, MDC_E_BROKEN);
	}
	/* What has been read may not be what is needed now. */
	if ((op->phase == R5_GET || op->phase == R5_SOLVE) &&
	    op->missing != a->missing)
		op->phase = R5_PLAN;
	op->missing = a->missing;

	switch (op->phase) {
	case R5_PLAN:
		return mdc_r5_plan(a, op);
	case R5_GET:
		return mdc_r5_got(a, op);
	case R5_SOLVE:
		return mdc_r5_solved(a, op);
	case R5_REPAIR:
		op->phase = R5_PLAN;
		if (op->roles[op->bad].failed && mdc_r5_present(a, op->bad))
			return mdc_r5_fail(op, op->bad);
		op->roles[op->bad].repaired = 1;
		return mdc_r5_plan(a, op);
	case R5_PUT:
		return mdc_r5_written(a, op);
	default:
		return MDC_R5_DONE;
	}
}

/* Set up an operation; len must not go past the end of the chunk. */
static void
mdc_r5_init(const struct mdc_array *a, struct mdc_r5op *op,
    enum mdc_r5kind kind, uint64_t msec, uint32_t len)
{
	uint32_t r, q;

	op->next = NULL;
	op->running = 0;
	op->kind = kind;
	op->nofix = a->writev != MDC_OK;
	op->msec = op->first = msec;
	op->len = op->all = len;
	op->phase = R5_PLAN;
	op->how = MDC_R5_DATAONLY;
	op->bad = MDC_NOMEMBER;
	op->failing = 0;
	op->corrected = 0;
	op->unfit = 0;
	op->tried = 0;
	op->again = 0;
	op->missing = a->missing;
	op->error = MDC_OK;
	mdc_parity(&a->geom, msec / a->geom.chunk, &op->parity, &q);
	for (r = 0; r < a->geom.n; r++) {
		op->roles[r].user = NULL;
		op->roles[r].repaired = 0;
	}
	mdc_r5_forget(a, op);
}

/* Start a request.  data has len sectors. */
enum mdc_error
mdc_raid5_request(const struct mdc_array *a, struct mdc_r5req *rq,
    enum mdc_r5kind kind, uint64_t sector, uint64_t len, uint8_t *data)
{

	if (a->readv != MDC_OK)
		return a->readv;
	if (a->geom.level != 5 || kind == MDC_R5_RESYNC)
		return MDC_E_LEVEL;
	if (kind == MDC_R5_WRITE && a->writev != MDC_OK)
		return a->writev;
	if (sector > a->geom.sectors || len > a->geom.sectors - sector)
		return MDC_E_RANGE;
	rq->kind = kind;
	rq->sector = sector;
	rq->len = len;
	rq->data = data;
	rq->col = 0;
	return MDC_OK;
}

/*
 * Set the user's part of an operation on the columns from col on.  first is
 * the array sector at which the row begins.  Returns the number of chunks.
 */
static uint32_t
mdc_r5_users(const struct mdc_array *a, const struct mdc_r5req *rq,
    struct mdc_r5op *op, uint64_t first, uint32_t col)
{
	uint64_t sec, msec;
	uint32_t i, role, n = 0;

	for (i = 0; i < a->geom.ndata; i++) {
		sec = first + (uint64_t)i * a->geom.chunk + col;
		if (sec < rq->sector || sec - rq->sector >= rq->len ||
		    mdc_map(&a->geom, sec, 0, &role, &msec, NULL) != MDC_OK)
			continue;
		op->roles[role].user = rq->data +
		    (size_t)(sec - rq->sector) * MDC_SECTOR;
		n++;
	}
	return n;
}

/*
 * Cut the next operation, of at most max sectors, off a request.  Returns zero
 * if nothing is left.  op->roles has an entry for each role of the array; its
 * buf has room for max sectors.  max is a multiple of 8.
 *
 * Within a row only the first and the last chunk of a request can be partly
 * covered, so the set of chunks changes where one begins or the other ends.
 */
int
mdc_raid5_cut(const struct mdc_array *a, struct mdc_r5req *rq, uint32_t max,
    struct mdc_r5op *op)
{
	const uint32_t chunk = a->geom.chunk;
	const uint64_t width = (uint64_t)chunk * a->geom.ndata;
	uint64_t row, n;
	uint32_t col, begin, end, stop;

	while (rq->len != 0) {
		row = rq->sector / width;
		n = width - rq->sector % width;
		if (n > rq->len)
			n = rq->len;
		if (rq->col == chunk) {
			rq->col = 0;
			rq->sector += n;
			rq->data += (size_t)n * MDC_SECTOR;
			rq->len -= n;
			continue;
		}
		col = rq->col;
		begin = (uint32_t)(rq->sector % chunk);
		end = (uint32_t)((rq->sector + n) % chunk);
		stop = chunk;
		if (begin > col)
			stop = begin;
		if (end > col && end < stop)
			stop = end;
		if (stop - col > max)
			stop = col + max;
		stop = (uint32_t)(mdc_r5_same(a, row * chunk + col,
		    row * chunk + stop) - row * chunk);
		rq->col = stop;
		mdc_r5_init(a, op, rq->kind, row * chunk + col, stop - col);
		if (mdc_r5_users(a, rq, op, row * width, col) != 0)
			return 1;
	}
	return 0;
}

/*
 * Set up the next step of a resync, of at most max sectors.  There is one at a
 * time.  Zero if there is nothing left to be done, and then the caller asks for
 * MDC_EV_RESYNC with mdc_sync_end().
 */
int
mdc_raid5_resync(struct mdc_array *a, uint32_t max, struct mdc_r5op *op)
{
	const uint32_t chunk = a->geom.chunk, again = mdc_hole_again(a);
	uint64_t msec;
	uint32_t len;

	if (a->scan < a->resync)
		a->scan = a->resync;
	if (a->geom.level != 5)
		return 0;
	if (again < a->nholes) {
		mdc_r5_init(a, op, MDC_R5_RESYNC,
		    HOLE_SECTOR(a->holes[again]), MDC_HOLE);
		op->again = 1;
		return 1;
	}
	/* The position on disk may be anything; chunks are multiples of 8. */
	msec = a->scan - a->scan % MDC_HOLE;
	if (msec >= a->geom.rows * chunk)
		return 0;
	len = chunk - (uint32_t)(msec % chunk);
	if (len > max)
		len = max;
	if (msec < a->slow)
		len = MDC_HOLE;
	mdc_r5_init(a, op, MDC_R5_RESYNC, msec, len);
	a->scanend = msec + len;
	return 1;
}

/* This is what MDC_EV_RESYNC may be asked for. */
uint64_t
mdc_resync_reached(const struct mdc_array *a)
{

	return a->scan;
}

/* A step of the resync is over. */
static enum mdc_r5left
mdc_resync_done(struct mdc_array *a, const struct mdc_r5op *op)
{
	const uint64_t end = op->msec + op->len;
	const uint32_t i = mdc_hole_from(a, op->msec);

	if (op->error != MDC_OK &&
	    (op->error != MDC_E_UNREADABLE || a->geom.level != 5))
		return MDC_R5_WAIT;
	if (a->geom.level == 5 && op->again) {
		/* A write that came first may have repaired it. */
		if (i == a->nholes || HOLE_SECTOR(a->holes[i]) != op->msec)
			return MDC_R5_GOON;
		if (op->error == MDC_OK)
			mdc_hole_remove(a, i);
		else
			a->holes[i] = op->msec;
		return MDC_R5_GOON;
	}
	if (op->error != MDC_OK) {
		if (op->len > MDC_HOLE) {
			/* Find out where. */
			a->slow = end;
			return MDC_R5_GOON;
		}
		if (a->nholes == MDC_MAXHOLES)
			return MDC_R5_WAIT;
		mdc_hole_add(a, op->msec);
	}
	a->scan = end;
	return op->error == MDC_OK ? MDC_R5_GOON : MDC_R5_HOLE;
}

/*
 * The parity is right where this has been written.  A part of a place says
 * nothing about the rest of it, so have a look.
 */
static void
mdc_r5_filled(struct mdc_array *a, const struct mdc_r5op *op)
{
	const uint64_t end = op->msec + op->len;
	uint32_t i = mdc_hole_from(a, op->msec);
	uint64_t hole;

	while (i < a->nholes && (hole = HOLE_SECTOR(a->holes[i])) < end) {
		if (hole >= op->msec && hole + MDC_HOLE <= end) {
			mdc_hole_remove(a, i);
			continue;
		}
		a->holes[i++] |= HOLE_AGAIN;
	}
}

/* Operations that have come later have to wait if they meet. */
void
mdc_raid5_enter(struct mdc_r5queue *q, struct mdc_r5op *op)
{
	struct mdc_r5op **p;

	for (p = &q->first; *p != NULL; p = &(*p)->next)
		continue;
	op->next = NULL;
	op->running = 0;
	*p = op;
}

/* An operation that may start now, or NULL.  Call it until it returns that. */
struct mdc_r5op *
mdc_raid5_next(struct mdc_r5queue *q)
{
	struct mdc_r5op *op, *o;

	for (op = q->first; op != NULL; op = op->next) {
		if (op->running)
			continue;
		for (o = q->first; o != op; o = o->next)
			if (mdc_overlap(o->first, o->all, op->first, op->all))
				break;
		if (o == op) {
			op->running = 1;
			return op;
		}
	}
	return NULL;
}

/* The operation is done.  What this returns matters after a resync. */
enum mdc_r5left
mdc_raid5_leave(struct mdc_array *a, struct mdc_r5queue *q, struct mdc_r5op *op)
{
	struct mdc_r5op **p;

	for (p = &q->first; *p != op; p = &(*p)->next)
		continue;
	*p = op->next;
	if (op->kind == MDC_R5_RESYNC)
		return mdc_resync_done(a, op);
	if (a->geom.level == 5 && op->kind == MDC_R5_WRITE &&
	    op->error == MDC_OK && op->how == MDC_R5_COMPUTE &&
	    a->missing == 0)
		mdc_r5_filled(a, op);
	return MDC_R5_GOON;
}
