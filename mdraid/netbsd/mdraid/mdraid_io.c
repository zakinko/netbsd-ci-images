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
 * Requests and the resync.  All of it is done by one thread for each array.
 *
 * A request is cut into pieces that lie on one member.  A piece goes directly
 * between that and the memory of the user.  If that is not possible, or has
 * failed, it goes in operations, for which src/ says what to do: other copies,
 * parity, repairing, failing a member.  Writes to RAID1 and RAID5 go that way
 * from the start.
 *
 * Everything has been allocated when the array starts.  What does not find
 * anything free waits, and what is under way needs nothing more to end.
 */

#include <sys/param.h>
#include <sys/kernel.h>
#include <sys/kmem.h>
#include <sys/kthread.h>
#include <sys/systm.h>
#include <sys/vnode.h>

#include "mdraid.h"

static bool
mdraid_parity(const struct mdraid_softc *sc)
{
	const int32_t level = sc->sc_array.geom.level;

	return level >= 4 && level <= 6;
}

static int
mdraid_errno(enum mdc_error error)
{

	switch (error) {
	case MDC_OK:
		return 0;
	case MDC_E_READONLY:
	case MDC_E_DEGRADED:
		return EROFS;
	default:
		return EIO;
	}
}

/* sc_lock is held. */
void
mdraid_kick(struct mdraid_softc *sc)
{

	sc->sc_kick = true;
	cv_signal(&sc->sc_cv);
}

/* ---- Transfers. ---- */

static void
mdraid_iodone(struct buf *bp)
{
	struct mdraid_io *io = bp->b_private;
	struct mdraid_softc *sc = io->io_sc;

	mutex_enter(&sc->sc_lock);
	SIMPLEQ_INSERT_TAIL(&sc->sc_done, io, io_link);
	mdraid_kick(sc);
	mutex_exit(&sc->sc_lock);
}

/* sector counts from the start of the member; flags are those of b_flags. */
static void
mdraid_io_start(struct mdraid_softc *sc, struct mdraid_io *io,
    uint32_t member, uint64_t sector, uint32_t len, uint8_t *data, u_int flags)
{
	struct buf *bp = io->io_buf;

	/* It has been used before, and nobody else knows it now. */
	bp->b_cflags = BC_BUSY;
	bp->b_oflags = 0;
	bp->b_flags = (int)(B_ASYNC | flags);
	bp->b_error = 0;
	bp->b_dev = NODEV;
	bp->b_data = data;
	bp->b_bufsize = bp->b_bcount = bp->b_resid = (int)(len * MDC_SECTOR);
	bp->b_blkno = bp->b_rawblkno = (daddr_t)sector;
	bp->b_iodone = mdraid_iodone;
	bp->b_private = io;
	(void)VOP_STRATEGY(sc->sc_members[member].mb_vp, bp);
}

/* ---- Requests and their pieces. ---- */

static void
mdraid_req_part_done(struct mdraid_softc *sc, struct mdraid_req *rq, int error)
{
	struct buf *bp = rq->rq_buf;

	if (rq->rq_error == 0)
		rq->rq_error = error;
	if (--rq->rq_pending != 0)
		return;
	if (rq->rq_write) {
		sc->sc_unflushed = true;
		sc->sc_lastwrite = time_uptime;
		sc->sc_nwrites--;
	}
	sc->sc_nreqs--;
	bp->b_error = rq->rq_error;
	bp->b_resid = rq->rq_error != 0 ? bp->b_bcount : 0;
	SLIST_INSERT_HEAD(&sc->sc_freereqs, rq, rq_link);
	biodone(bp);
}

/* Begin to cut a piece into operations. */
static void
mdraid_piece_cut(struct mdraid_softc *sc, struct mdraid_piece *pc,
    uint32_t max)
{

	pc->pc_pos = 0;
	pc->pc_max = max;
	pc->pc_pending = 1;
	pc->pc_error = MDC_OK;
	/* It has been checked that this is in the array. */
	if (sc->sc_array.geom.level == 5)
		pc->pc_error = mdc_raid5_request(&sc->sc_array, &pc->pc_r5,
		    pc->pc_req->rq_write ? MDC_R5_WRITE : MDC_R5_READ,
		    pc->pc_sector, pc->pc_len, pc->pc_data);
	SIMPLEQ_INSERT_TAIL(&sc->sc_cutting, pc, pc_link);
}

static void
mdraid_piece_end(struct mdraid_softc *sc, struct mdraid_piece *pc, int error)
{

	mdraid_req_part_done(sc, pc->pc_req, error);
	SIMPLEQ_INSERT_HEAD(&sc->sc_freepieces, pc, pc_link);
}

/* An operation of the piece is done, or it is completely cut. */
static void
mdraid_piece_part_done(struct mdraid_softc *sc, struct mdraid_piece *pc,
    enum mdc_error error)
{

	if (pc->pc_error == MDC_OK)
		pc->pc_error = error;
	if (--pc->pc_pending != 0)
		return;
	/* Different members may have different bad sectors in it. */
	if (pc->pc_error == MDC_E_UNREADABLE && !pc->pc_req->rq_write &&
	    pc->pc_max > MDRAID_MINLEN)
		mdraid_piece_cut(sc, pc, MDRAID_MINLEN);
	else
		mdraid_piece_end(sc, pc, mdraid_errno(pc->pc_error));
}

/* The transfer of a whole piece has ended. */
static void
mdraid_piece_iodone(struct mdraid_softc *sc, struct mdraid_piece *pc,
    int error)
{

	if (error == 0 || pc->pc_req->rq_write || sc->sc_array.geom.level < 1)
		mdraid_piece_end(sc, pc, error);
	else
		mdraid_piece_cut(sc, pc, MDRAID_MAXLEN);
}

/*
 * Which member has the data from this sector on, and how much of it.  Returns
 * false if no member has it, or it must not be used; then *lenp is what
 * belongs together all the same.
 */
static bool
mdraid_locate(const struct mdraid_softc *sc, uint64_t sector, uint32_t left,
    uint32_t *member, uint64_t *secp, uint32_t *lenp)
{
	const struct mdc_array *a = &sc->sc_array;
	uint64_t row, msec, len;
	uint32_t role;

	if (!mdraid_parity(sc)) {
		if (mdc_read_map(a, sector, left, member, secp, &len) ==
		    MDC_OK) {
			*lenp = (uint32_t)len;
			return true;
		}
	} else if (mdc_row_map(a, sector, left, &role, &row, &msec, &len) ==
	    MDC_OK) {
		*lenp = (uint32_t)len;
		return mdc_role_map(a, role, msec, len, member, secp) ==
		    MDC_OK;
	}
	*lenp = MDRAID_MINLEN - (uint32_t)(sector % MDRAID_MINLEN);
	if (*lenp > left)
		*lenp = left;
	return false;
}

/* Take a piece off the request that is being cut. */
static void
mdraid_req_cut(struct mdraid_softc *sc, struct mdraid_piece *pc)
{
	struct mdraid_req *rq = sc->sc_req;
	const struct buf *bp = rq->rq_buf;
	const int32_t level = sc->sc_array.geom.level;
	uint32_t member = 0;
	uint64_t sector = 0;
	bool direct = false;

	pc->pc_req = rq;
	pc->pc_sector = sc->sc_reqsector;
	pc->pc_data = sc->sc_reqdata;
	pc->pc_len = sc->sc_reqleft;
	if (!rq->rq_write || level < 1)
		direct = mdraid_locate(sc, sc->sc_reqsector, sc->sc_reqleft,
		    &member, &sector, &pc->pc_len);
	rq->rq_pending++;
	sc->sc_reqsector += pc->pc_len;
	sc->sc_reqdata += pc->pc_len * MDC_SECTOR;
	sc->sc_reqleft -= pc->pc_len;
	if (direct)
		mdraid_io_start(sc, &pc->pc_io, member, sector, pc->pc_len,
		    pc->pc_data, bp->b_flags & (B_READ | B_PHYS | B_RAW));
	else if (level < 1)
		mdraid_piece_end(sc, pc, EIO);
	else
		mdraid_piece_cut(sc, pc, MDRAID_MAXLEN);
}

/* ---- Operations. ---- */

/* The copies of RAID10 one after the other. */
static enum mdc_r5next
mdraid_step10(struct mdraid_softc *sc, struct mdraid_op *op)
{
	const struct mdc_array *a = &sc->sc_array;
	struct mdc_r5role *role = &op->op_roles[0];

	if (op->op_copy != 0 && !role->failed) {
		memcpy(role->user, role->buf, op->op_r5.len * MDC_SECTOR);
		return MDC_R5_DONE;
	}
	while (op->op_copy < mdc_ncopies(&a->geom))
		if (mdc_copy_map(a, op->op_r5.msec, op->op_r5.len,
		    op->op_copy++, &op->op_member, &op->op_sector) == MDC_OK) {
			role->failed = 0;
			return MDC_R5_IO;
		}
	op->op_r5.error = MDC_E_UNREADABLE;
	return MDC_R5_DONE;
}

static enum mdc_r5next
mdraid_step(struct mdraid_softc *sc, struct mdraid_op *op)
{
	uint8_t *bufs[MDRAID_MAXDEV];
	uint8_t have[MDRAID_MAXDEV];

	switch (sc->sc_array.geom.level) {
	case 1:
		return mdc_raid1_step(&sc->sc_array, &op->op_r5);
	case 5:
		return mdc_raid5_step(&sc->sc_array, &op->op_r5);
	case 10:
		return mdraid_step10(sc, op);
	default:
		return mdc_raid6_step(&sc->sc_array, &op->op_r5, bufs, have);
	}
}

static void
mdraid_resync_done(struct mdraid_softc *sc, const struct mdc_r5op *r5,
    enum mdc_r5left left)
{
	struct mdc_array *a = &sc->sc_array;
	const uint64_t reached = mdc_resync_reached(a);

	sc->sc_resyncing = false;
	if (left == MDC_R5_WAIT) {
		/* Perhaps someone writes what cannot be read. */
		printf("mdraid %s: resync stopped at sector %" PRIu64 ": %s\n",
		    sc->sc_name, r5->msec, mdc_strerror(r5->error));
		sc->sc_retry = time_uptime + MDRAID_RETRY;
		return;
	}
	if (left == MDC_R5_HOLE)
		printf("mdraid %s: data at sector %" PRIu64 " of the members "
		    "is lost until it is written\n", sc->sc_name, r5->msec);
	/* While the array is dirty this costs nothing, 4.4. */
	if (reached > mdc_position(a) && (a->dirty ||
	    reached - mdc_position(a) >= a->size / MDRAID_NRECORDS))
		mdc_ask(a, MDC_EV_RESYNC, reached);
}

static void
mdraid_op_done(struct mdraid_softc *sc, struct mdraid_op *op)
{
	const int32_t level = sc->sc_array.geom.level;
	enum mdc_r5left left = MDC_R5_GOON;

	if (level == 1 || level == 5)
		left = mdc_raid5_leave(&sc->sc_array, &sc->sc_queue,
		    &op->op_r5);
	if (op->op_piece == NULL) {
		mdraid_resync_done(sc, &op->op_r5, left);
		return;
	}
	mdraid_piece_part_done(sc, op->op_piece, op->op_r5.error);
	SIMPLEQ_INSERT_HEAD(&sc->sc_freeops, op, op_link);
}

/* Do what the roles have in todo.  Returns whether to wait for it. */
static bool
mdraid_op_io(struct mdraid_softc *sc, struct mdraid_op *op)
{
	const struct mdc_r5op *r5 = &op->op_r5;
	struct mdc_r5role *role;
	uint32_t r, member;
	uint64_t sector;

	/* One more, so that it cannot end here. */
	op->op_inflight = 1;
	if (sc->sc_array.geom.level == 10) {
		op->op_inflight++;
		mdraid_io_start(sc, &op->op_io[0], op->op_member,
		    op->op_sector, r5->len, op->op_roles[0].buf, B_READ);
		return --op->op_inflight != 0;
	}
	for (r = 0; r < sc->sc_array.geom.n; r++) {
		role = &op->op_roles[r];
		if (role->todo == MDC_R5_NOTHING)
			continue;
		if (mdc_role_map(&sc->sc_array, r, r5->msec, r5->len, &member,
		    &sector) != MDC_OK) {
			role->failed = 1;
			continue;
		}
		op->op_inflight++;
		mdraid_io_start(sc, &op->op_io[r], member, sector, r5->len,
		    role->buf, role->todo == MDC_R5_GET ? B_READ : B_WRITE);
	}
	return --op->op_inflight != 0;
}

/*
 * Go on until the operation waits for something or is done.
 *
 * A member that has failed is out of the array before the disks say so.  A
 * write that ends in between would be lost if they never do, 4.6: the member
 * looks as good as the others then.
 */
static void
mdraid_op_run(struct mdraid_softc *sc, struct mdraid_op *op)
{
	const struct mdc_member *m;
	enum mdc_r5next next;

	do {
		if (op->op_r5.kind != MDC_R5_READ &&
		    !mdc_settled(&sc->sc_array)) {
			SIMPLEQ_INSERT_TAIL(&sc->sc_parked, op, op_link);
			return;
		}
		next = mdraid_step(sc, op);
		if (next == MDC_R5_DONE) {
			mdraid_op_done(sc, op);
			return;
		}
		if (next == MDC_R5_FAIL) {
			m = mdc_role_member(&sc->sc_array, op->op_r5.bad);
			KASSERT(m != NULL);
			mdraid_fail(sc, (uint32_t)(m - sc->sc_mdc),
			    "I/O error");
			/* Until the disks know it, 4.6. */
			SIMPLEQ_INSERT_TAIL(&sc->sc_parked, op, op_link);
			return;
		}
	} while (!mdraid_op_io(sc, op));
}

/* Those that wait for the superblocks. */
static bool
mdraid_unpark(struct mdraid_softc *sc)
{
	struct mdraid_ops ops = SIMPLEQ_HEAD_INITIALIZER(ops);
	struct mdraid_op *op;

	if (SIMPLEQ_EMPTY(&sc->sc_parked) || !mdc_settled(&sc->sc_array))
		return false;
	SIMPLEQ_CONCAT(&ops, &sc->sc_parked);
	while ((op = SIMPLEQ_FIRST(&ops)) != NULL) {
		SIMPLEQ_REMOVE_HEAD(&ops, op_link);
		mdraid_op_run(sc, op);
	}
	return true;
}

/* Make an operation of the next part of a piece.  False if none is left. */
static bool
mdraid_op_setup(struct mdraid_softc *sc, struct mdraid_piece *pc,
    struct mdraid_op *op)
{
	const struct mdc_array *a = &sc->sc_array;
	const enum mdc_r5kind kind = pc->pc_req->rq_write ? MDC_R5_WRITE :
	    MDC_R5_READ;
	const uint64_t sector = pc->pc_sector + pc->pc_pos;
	uint8_t *data = pc->pc_data + pc->pc_pos * MDC_SECTOR;
	const uint32_t max = MIN(pc->pc_max, sc->sc_oplen);
	const uint32_t len = MIN(pc->pc_len - pc->pc_pos, max);

	if (pc->pc_error != MDC_OK)
		return false;
	if (a->geom.level == 5)
		return mdc_raid5_cut(a, &pc->pc_r5, max, &op->op_r5) != 0;
	if (len == 0)
		return false;
	pc->pc_pos += len;
	op->op_r5.error = MDC_OK;
	switch (a->geom.level) {
	case 1:
		mdc_raid1_setup(a, &op->op_r5, kind, sector, len, data);
		return true;
	case 10:
		op->op_r5.msec = sector;
		op->op_r5.len = len;
		op->op_roles[0].user = data;
		op->op_copy = 0;
		return true;
	default:
		pc->pc_error = mdc_raid6_setup(a, &op->op_r5, sector, len,
		    data);
		return pc->pc_error == MDC_OK;
	}
}

/* Cut the first piece that waits, as far as there are operations. */
static bool
mdraid_cut(struct mdraid_softc *sc)
{
	struct mdraid_piece *pc;
	struct mdraid_op *op;

	pc = SIMPLEQ_FIRST(&sc->sc_cutting);
	op = SIMPLEQ_FIRST(&sc->sc_freeops);
	if (pc == NULL || op == NULL)
		return false;
	if (!mdraid_op_setup(sc, pc, op)) {
		SIMPLEQ_REMOVE_HEAD(&sc->sc_cutting, pc_link);
		mdraid_piece_part_done(sc, pc, MDC_OK);
		return true;
	}
	SIMPLEQ_REMOVE_HEAD(&sc->sc_freeops, op_link);
	op->op_piece = pc;
	pc->pc_pending++;
	if (sc->sc_array.geom.level == 1 || sc->sc_array.geom.level == 5)
		mdc_raid5_enter(&sc->sc_queue, &op->op_r5);
	else
		mdraid_op_run(sc, op);
	return true;
}

/*
 * After an error the resync waits, but not when it has been everywhere and only
 * what has been written since is left to be looked at.
 */
static bool
mdraid_resync_waits(const struct mdraid_softc *sc)
{
	const struct mdc_array *a = &sc->sc_array;

	return time_uptime < sc->sc_retry && (mdc_unreadable(a) == 0 ||
	    mdc_position(a) < mdc_sync_end(a));
}

/* The next step of the resync. */
static bool
mdraid_resync(struct mdraid_softc *sc)
{
	struct mdc_array *a = &sc->sc_array;
	struct mdc_r5op *r5 = &sc->sc_resync->op_r5;

	if (sc->sc_resyncing || sc->sc_stopping || !mdc_resyncing(a) ||
	    !mdc_settled(a) || mdraid_resync_waits(sc))
		return false;
	if (!(a->geom.level == 1 ? mdc_raid1_resync(a, sc->sc_oplen, r5) :
	    mdc_raid5_resync(a, sc->sc_oplen, r5))) {
		mdc_ask(a, MDC_EV_RESYNC, mdc_sync_end(a));
		/* If that does not work, not at once again. */
		sc->sc_retry = time_uptime + MDRAID_RETRY;
		return true;
	}
	sc->sc_resyncing = true;
	mdc_raid5_enter(&sc->sc_queue, r5);
	return true;
}

/* ---- The worker. ---- */

/*
 * May writes start?  If not yet, see to it that they may.  If they never may,
 * they can start as well, and end with an error.
 */
static bool
mdraid_maywrite(struct mdraid_softc *sc)
{
	struct mdc_array *a = &sc->sc_array;

	if (!mdc_writable(a) || a->geom.level < 1)
		return true;
	if (!mdc_settled(a))
		return false;
	if (a->dirty)
		return true;
	mdc_ask(a, MDC_EV_DIRTY, 0);
	return false;
}

/* Take the next request that has come in, or go on with cutting the last. */
static bool
mdraid_accept(struct mdraid_softc *sc)
{
	struct mdraid_req *rq;
	struct mdraid_piece *pc;
	struct buf *bp;
	int error = 0;

	if ((rq = sc->sc_req) != NULL) {
		if (sc->sc_reqleft == 0) {
			sc->sc_req = NULL;
			mdraid_req_part_done(sc, rq, 0);
			return true;
		}
		if ((pc = SIMPLEQ_FIRST(&sc->sc_freepieces)) == NULL)
			return false;
		SIMPLEQ_REMOVE_HEAD(&sc->sc_freepieces, pc_link);
		mdraid_req_cut(sc, pc);
		return true;
	}
	if ((rq = SLIST_FIRST(&sc->sc_freereqs)) == NULL)
		return false;
	mutex_enter(&sc->sc_lock);
	if (!TAILQ_EMPTY(&sc->sc_writes) &&
	    (sc->sc_wasread || TAILQ_EMPTY(&sc->sc_reads)) &&
	    mdraid_maywrite(sc))
		bp = TAILQ_FIRST(&sc->sc_writes);
	else
		bp = TAILQ_FIRST(&sc->sc_reads);
	if (bp != NULL && BUF_ISWRITE(bp))
		TAILQ_REMOVE(&sc->sc_writes, bp, b_actq);
	else if (bp != NULL)
		TAILQ_REMOVE(&sc->sc_reads, bp, b_actq);
	mutex_exit(&sc->sc_lock);
	if (bp == NULL)
		return false;

	SLIST_REMOVE_HEAD(&sc->sc_freereqs, rq_link);
	rq->rq_buf = bp;
	rq->rq_error = 0;
	rq->rq_pending = 1;
	rq->rq_write = BUF_ISWRITE(bp);
	sc->sc_nreqs++;
	sc->sc_nwrites += rq->rq_write;
	/* In turns, or many readers would keep everybody from writing. */
	sc->sc_wasread = !rq->rq_write;
	if (rq->rq_write && !mdc_writable(&sc->sc_array))
		error = mdc_alive(&sc->sc_array) ? EROFS : EIO;
	if (error != 0) {
		mdraid_req_part_done(sc, rq, error);
		return true;
	}
	sc->sc_req = rq;
	sc->sc_reqsector = (uint64_t)bp->b_blkno;
	sc->sc_reqleft = (uint32_t)bp->b_bcount / MDC_SECTOR;
	sc->sc_reqdata = bp->b_data;
	return true;
}

/* What the disks have done. */
static void
mdraid_done(struct mdraid_softc *sc, struct mdraid_io *io)
{
	const struct buf *bp = io->io_buf;
	struct mdraid_op *op = io->io_op;
	int error = bp->b_error;

	if (error == 0 && bp->b_resid != 0)
		error = EIO;
	if (op == NULL) {
		mdraid_piece_iodone(sc, io->io_piece, error);
		return;
	}
	op->op_roles[io->io_role].failed = error != 0;
	if (--op->op_inflight == 0)
		mdraid_op_run(sc, op);
}

/* Mark the array clean when nobody has written for a while, or at the end. */
static void
mdraid_idle(struct mdraid_softc *sc)
{
	struct mdc_array *a = &sc->sc_array;
	bool waiting;

	/* Those that have not been accepted yet count as well. */
	mutex_enter(&sc->sc_lock);
	waiting = !TAILQ_EMPTY(&sc->sc_writes);
	mutex_exit(&sc->sc_lock);
	if (!a->dirty || !mdc_writable(a) || sc->sc_nwrites != 0 || waiting ||
	    !mdc_settled(a) || sc->sc_cleaned ||
	    (!sc->sc_stopping && time_uptime - sc->sc_lastwrite < MDRAID_IDLE))
		return;
	mdc_ask(a, MDC_EV_CLEAN, 0);
	/* If it does not work it is not tried again at once. */
	sc->sc_lastwrite = time_uptime;
	sc->sc_cleaned = sc->sc_stopping;
}

/* For "dmsetup status": how many members, which, and what goes on. */
static void
mdraid_status(struct mdraid_softc *sc)
{
	const struct mdc_array *a = &sc->sc_array;
	char roles[MDRAID_MAXDEV + 1], pos[80] = "in-sync";
	uint32_t r;

	for (r = 0; r < a->geom.n; r++)
		roles[r] = mdc_role_member(a, r) != NULL ? 'A' : '-';
	roles[r] = '\0';
	if (mdc_unreadable(a) != 0)
		snprintf(pos, sizeof(pos), "%s %" PRIu64 "/%" PRIu64
		    " lost %u", mdc_resyncing(a) ? "resync" : "not-in-sync",
		    mdc_position(a), mdc_sync_end(a), mdc_unreadable(a));
	else if (!mdc_insync(a))
		snprintf(pos, sizeof(pos), "%s %" PRIu64 "/%" PRIu64,
		    mdc_resyncing(a) ? "resync" : "not-in-sync",
		    mdc_position(a), mdc_sync_end(a));
	mutex_enter(&sc->sc_lock);
	snprintf(sc->sc_status, sizeof(sc->sc_status), "%u %s %s %s %s",
	    a->geom.n, roles, mdc_writable(a) ? "rw" : "ro", !mdc_alive(a) ?
	    "broken" : a->dirty ? "dirty" : "clean", pos);
	mutex_exit(&sc->sc_lock);
}

/* Do all that can be done now. */
static void
mdraid_run(struct mdraid_softc *sc)
{
	struct mdc_r5op *r5;
	bool more;

	do {
		more = mdraid_meta(sc);
		more |= mdraid_unpark(sc);
		more |= mdraid_accept(sc);
		more |= mdraid_cut(sc);
		more |= mdraid_resync(sc);
		while ((r5 = mdc_raid5_next(&sc->sc_queue)) != NULL) {
			mdraid_op_run(sc, container_of(r5, struct mdraid_op,
			    op_r5));
			more = true;
		}
		mdraid_idle(sc);
	} while (more || (!mdc_settled(&sc->sc_array) &&
	    sc->sc_owner == MDRAID_O_NONE));
	if (!sc->sc_insync && mdc_insync(&sc->sc_array))
		printf("mdraid %s: resync completed\n", sc->sc_name);
	sc->sc_insync = mdc_insync(&sc->sc_array);
	if (!mdc_alive(&sc->sc_array) && !sc->sc_told) {
		sc->sc_told = true;
		printf("mdraid %s: too many failures, no more writes\n",
		    sc->sc_name);
	}
	mdraid_status(sc);
}

static bool
mdraid_finished(const struct mdraid_softc *sc)
{
	const struct mdc_array *a = &sc->sc_array;

	return sc->sc_stopping && sc->sc_nreqs == 0 && !sc->sc_resyncing &&
	    sc->sc_owner == MDRAID_O_NONE && mdc_settled(a) &&
	    (sc->sc_cleaned || !a->dirty || !mdc_writable(a));
}

static void
mdraid_worker(void *arg)
{
	struct mdraid_softc *sc = arg;
	SIMPLEQ_HEAD(, mdraid_io) done = SIMPLEQ_HEAD_INITIALIZER(done);
	struct mdraid_io *io;

	mutex_enter(&sc->sc_lock);
	for (;;) {
		/* The time matters for what mdraid_idle() and the resync do. */
		if (!sc->sc_kick)
			(void)cv_timedwait(&sc->sc_cv, &sc->sc_lock, hz);
		sc->sc_kick = false;
		SIMPLEQ_CONCAT(&done, &sc->sc_done);
		mutex_exit(&sc->sc_lock);
		while ((io = SIMPLEQ_FIRST(&done)) != NULL) {
			SIMPLEQ_REMOVE_HEAD(&done, io_link);
			mdraid_done(sc, io);
		}
		mdraid_run(sc);
		mutex_enter(&sc->sc_lock);
		if (mdraid_finished(sc))
			break;
	}
	mutex_exit(&sc->sc_lock);
	kthread_exit(0);
}

/* Called by dm, which has checked that the request is in the array. */
void
mdraid_strategy(struct mdraid_softc *sc, struct buf *bp)
{
	const uint64_t mask = sc->sc_secsize - 1;

	/* Members would fail this, and it is not their fault. */
	if (bp->b_bcount <= 0 || (bp->b_bcount & (int)(MDC_SECTOR - 1)) != 0 ||
	    (((uint64_t)bp->b_blkno |
	    (uint32_t)bp->b_bcount / MDC_SECTOR) & mask) != 0) {
		bp->b_error = EINVAL;
		bp->b_resid = bp->b_bcount;
		biodone(bp);
		return;
	}
	mutex_enter(&sc->sc_lock);
	if (BUF_ISWRITE(bp))
		TAILQ_INSERT_TAIL(&sc->sc_writes, bp, b_actq);
	else
		TAILQ_INSERT_TAIL(&sc->sc_reads, bp, b_actq);
	mdraid_kick(sc);
	mutex_exit(&sc->sc_lock);
}

/* ---- Beginning and end. ---- */

static void
mdraid_io_init(struct mdraid_softc *sc, struct mdraid_io *io,
    struct mdraid_op *op, struct mdraid_piece *pc, uint32_t role)
{

	io->io_sc = sc;
	io->io_buf = getiobuf(NULL, true);
	io->io_op = op;
	io->io_piece = pc;
	io->io_role = role;
}

/*
 * The buffers of the operations.  All copies are written from the same one;
 * with parity each role has its own.
 */
static void
mdraid_ops_init(struct mdraid_softc *sc)
{
	const struct mdc_geom *g = &sc->sc_array.geom;
	const uint32_t nbufs = mdraid_parity(sc) ? g->n : 1;
	const uint32_t nios = g->level == 10 ? 1 : g->n;
	struct mdraid_op *op;
	uint8_t *buf;
	size_t size;
	uint32_t i, r;

	sc->sc_nops = mdraid_parity(sc) ? MDRAID_NOPS / 2 : MDRAID_NOPS;
	sc->sc_oplen = MDRAID_MAXLEN;
	if (g->level != 1 && g->chunk < sc->sc_oplen)
		sc->sc_oplen = g->chunk;
	size = (size_t)sc->sc_oplen * MDC_SECTOR;
	sc->sc_ops = kmem_zalloc((sc->sc_nops + 1) * sizeof(*sc->sc_ops),
	    KM_SLEEP);
	sc->sc_buffersize = (sc->sc_nops + 1) * nbufs * size;
	buf = sc->sc_buffer = kmem_zalloc(sc->sc_buffersize, KM_SLEEP);
	for (i = 0; i <= sc->sc_nops; i++) {
		op = &sc->sc_ops[i];
		op->op_r5.roles = op->op_roles;
		for (r = 0; r < g->n; r++)
			op->op_roles[r].buf = buf + (nbufs == 1 ? 0 : r * size);
		buf += nbufs * size;
		for (r = 0; r < nios; r++)
			mdraid_io_init(sc, &op->op_io[r], op, NULL, r);
		if (i < sc->sc_nops)
			SIMPLEQ_INSERT_TAIL(&sc->sc_freeops, op, op_link);
	}
	sc->sc_resync = &sc->sc_ops[sc->sc_nops];
}

int
mdraid_io_attach(struct mdraid_softc *sc)
{
	u_int i;

	sc->sc_reqs = kmem_zalloc(MDRAID_NREQS * sizeof(*sc->sc_reqs),
	    KM_SLEEP);
	for (i = 0; i < MDRAID_NREQS; i++)
		SLIST_INSERT_HEAD(&sc->sc_freereqs, &sc->sc_reqs[i], rq_link);
	sc->sc_pieces = kmem_zalloc(MDRAID_NPIECES * sizeof(*sc->sc_pieces),
	    KM_SLEEP);
	for (i = 0; i < MDRAID_NPIECES; i++) {
		mdraid_io_init(sc, &sc->sc_pieces[i].pc_io, NULL,
		    &sc->sc_pieces[i], 0);
		SIMPLEQ_INSERT_TAIL(&sc->sc_freepieces, &sc->sc_pieces[i],
		    pc_link);
	}
	/* Linear and RAID0 have nothing to go to if a member fails. */
	if (sc->sc_array.geom.level >= 1)
		mdraid_ops_init(sc);
	return 0;
}

void
mdraid_io_detach(struct mdraid_softc *sc)
{
	u_int i, r;

	if (sc->sc_ops != NULL) {
		for (i = 0; i <= sc->sc_nops; i++)
			for (r = 0; r < MDRAID_MAXDEV; r++)
				if (sc->sc_ops[i].op_io[r].io_buf != NULL)
					putiobuf(sc->sc_ops[i].op_io[r].io_buf);
		kmem_free(sc->sc_ops, (sc->sc_nops + 1) * sizeof(*sc->sc_ops));
		kmem_free(sc->sc_buffer, sc->sc_buffersize);
	}
	if (sc->sc_pieces != NULL) {
		for (i = 0; i < MDRAID_NPIECES; i++)
			putiobuf(sc->sc_pieces[i].pc_io.io_buf);
		kmem_free(sc->sc_pieces,
		    MDRAID_NPIECES * sizeof(*sc->sc_pieces));
	}
	if (sc->sc_reqs != NULL)
		kmem_free(sc->sc_reqs, MDRAID_NREQS * sizeof(*sc->sc_reqs));
}

int
mdraid_start(struct mdraid_softc *sc)
{

	sc->sc_insync = mdc_insync(&sc->sc_array);
	mdraid_status(sc);
	return kthread_create(PRI_BIO, KTHREAD_MPSAFE | KTHREAD_MUSTJOIN, NULL,
	    mdraid_worker, sc, &sc->sc_lwp, "mdraid");
}

/* All requests end, and the array becomes clean. */
void
mdraid_stop(struct mdraid_softc *sc)
{

	if (sc->sc_lwp == NULL)
		return;
	mutex_enter(&sc->sc_lock);
	sc->sc_stopping = true;
	mdraid_kick(sc);
	mutex_exit(&sc->sc_lock);
	kthread_join(sc->sc_lwp);
	sc->sc_lwp = NULL;
}
