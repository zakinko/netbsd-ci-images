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

#ifndef _MDRAID_H_
#define	_MDRAID_H_

/*
 * Linux MD arrays as a target of dm: what its files have in common.  The
 * design is in a document of its own, and numbers of sections in the comments refer
 * to the specification.
 *
 * sc_lock guards the queues between the outside and the worker thread.  All
 * the rest of struct mdraid_softc belongs to the worker as soon as that runs.
 */

#include <sys/types.h>
#include <sys/buf.h>
#include <sys/condvar.h>
#include <sys/lwp.h>
#include <sys/mutex.h>
#include <sys/queue.h>

#include "mdcore.h"

#define	MDRAID_MAXDEV	32
#define	MDRAID_MAXLEN	128U	/* sectors in an operation */
#define	MDRAID_MINLEN	8U	/* the same, where others cannot be read */
#define	MDRAID_NREQS	64
#define	MDRAID_NPIECES	64
#define	MDRAID_NOPS	16	/* half of it with parity */
#define	MDRAID_NRECORDS	16	/* the resync writes its position */
#define	MDRAID_RETRY	60	/* s, after a resync has stopped */
#define	MDRAID_IDLE	5	/* s without a write, then clean */

struct mdraid_softc;
struct mdraid_op;
struct mdraid_piece;

/* A transfer from or to one member. */
struct mdraid_io {
	SIMPLEQ_ENTRY(mdraid_io) io_link;	/* sc_done */
	struct mdraid_softc	*io_sc;
	struct buf		*io_buf;
	struct mdraid_op	*io_op;		/* one of these two */
	struct mdraid_piece	*io_piece;
	uint32_t		io_role;
};

/* A request of the user. */
struct mdraid_req {
	SLIST_ENTRY(mdraid_req)	rq_link;	/* sc_freereqs */
	struct buf		*rq_buf;
	u_int			rq_pending;	/* pieces, and 1 while cut */
	int			rq_error;
	bool			rq_write;
};

/*
 * A part of a request.  It goes directly between a member and the memory of the
 * user, or, if that cannot be done or has failed, in operations.
 */
struct mdraid_piece {
	SIMPLEQ_ENTRY(mdraid_piece) pc_link;	/* sc_freepieces, sc_cutting */
	struct mdraid_req	*pc_req;
	uint64_t		pc_sector;
	uint32_t		pc_len;
	uint32_t		pc_pos;		/* of pc_len, cut so far */
	uint32_t		pc_max;		/* length of operations */
	uint8_t			*pc_data;
	u_int			pc_pending;	/* operations, 1 while cut */
	enum mdc_error		pc_error;
	struct mdc_r5req	pc_r5;		/* RAID5: the rest */
	struct mdraid_io	pc_io;
};

/* The same sectors on all members that have a share in them. */
struct mdraid_op {
	SIMPLEQ_ENTRY(mdraid_op) op_link;	/* sc_freeops, sc_parked */
	struct mdc_r5op		op_r5;
	struct mdc_r5role	op_roles[MDRAID_MAXDEV];
	struct mdraid_io	op_io[MDRAID_MAXDEV];
	struct mdraid_piece	*op_piece;	/* NULL: resync */
	uint32_t		op_copy;	/* RAID10: the next to try */
	uint32_t		op_member;	/* RAID10: where it is */
	uint64_t		op_sector;
	u_int			op_inflight;
};

enum mdraid_job {
	MDRAID_J_NONE,
	MDRAID_J_FLUSH,
	MDRAID_J_WRITE,		/* the superblock, then flush */
	MDRAID_J_EXIT
};

struct mdraid_member {
	struct dm_pdev		*mb_pdev;
	struct vnode		*mb_vp;
	const char		*mb_name;
	struct mdraid_softc	*mb_sc;
	struct lwp		*mb_lwp;
	kcondvar_t		mb_cv;
	enum mdraid_job		mb_job;		/* sc_lock */
	uint64_t		mb_sector;	/* of the superblock */
	uint32_t		mb_nsect;
	struct buf		mb_buf;		/* for the superblock */
	int			mb_error;	/* of the last job */
	bool			mb_lost;	/* its failure has been told */
	size_t			mb_rawsize, mb_bitmapsize, mb_badlogsize;
};

/* Who has given the members their jobs. */
enum mdraid_owner {
	MDRAID_O_NONE,
	MDRAID_O_CORE,		/* mdc_work() */
	MDRAID_O_USER		/* mdraid_flush() */
};

/* Somebody who waits for a flush. */
struct mdraid_flush {
	SIMPLEQ_ENTRY(mdraid_flush) fl_link;
	int			fl_error;
	bool			fl_done;
};

struct mdraid_softc {
	kmutex_t		sc_lock;
	kcondvar_t		sc_cv;		/* the worker waits */
	kcondvar_t		sc_flushcv;	/* mdraid_flush() waits */
	bool			sc_kick;
	bool			sc_stopping;
	TAILQ_HEAD(, buf)	sc_reads, sc_writes;
	SIMPLEQ_HEAD(, mdraid_io) sc_done;
	u_int			sc_jobs;	/* members with a job */
	SIMPLEQ_HEAD(, mdraid_flush) sc_flushes, sc_flushing;
	char			sc_status[128];

	/* The worker. */
	struct lwp		*sc_lwp;
	struct mdc_array	sc_array;
	struct mdc_role		sc_roles[MDRAID_MAXDEV];
	struct mdc_member	sc_mdc[MDRAID_MAXDEV];
	struct mdraid_member	sc_members[MDRAID_MAXDEV];
	u_int			sc_nmembers;
	u_int			sc_secsize;	/* sectors, not bytes */
	char			sc_name[37];	/* the uuid */
	char			sc_mode[12];

	enum mdraid_owner	sc_owner;
	bool			sc_settling;	/* failures of a flush */
	bool			sc_unflushed;	/* since the last flush */
	uint32_t		sc_noflush;	/* members, as bits */
	bool			sc_told;	/* that the array is broken */
	bool			sc_insync;	/* when it was told last */

	SLIST_HEAD(, mdraid_req) sc_freereqs;
	SIMPLEQ_HEAD(, mdraid_piece) sc_freepieces, sc_cutting;
	SIMPLEQ_HEAD(mdraid_ops, mdraid_op) sc_freeops, sc_parked;
	struct mdc_r5queue	sc_queue;
	/* The request that is being cut. */
	struct mdraid_req	*sc_req;
	uint64_t		sc_reqsector;
	uint32_t		sc_reqleft;
	uint8_t			*sc_reqdata;
	u_int			sc_nreqs;	/* in progress */
	u_int			sc_nwrites;	/* of these */
	bool			sc_wasread;	/* the last one */
	time_t			sc_lastwrite;
	bool			sc_cleaned;	/* tried while stopping */

	time_t			sc_retry;	/* not before this */
	bool			sc_resyncing;	/* sc_resync is in use */
	struct mdraid_op	*sc_resync;

	u_int			sc_nops;	/* and one for the resync */
	uint32_t		sc_oplen;	/* sectors */
	struct mdraid_req	*sc_reqs;
	struct mdraid_piece	*sc_pieces;
	struct mdraid_op	*sc_ops;
	uint8_t			*sc_buffer;
	size_t			sc_buffersize;
};

/* mdraid_meta.c */
int	mdraid_probe(struct mdraid_member *, struct mdc_member *, uint64_t,
	    u_int);
void	mdraid_forget(struct mdraid_member *, struct mdc_member *);
int	mdraid_member_start(struct mdraid_member *);
void	mdraid_member_stop(struct mdraid_member *);
void	mdraid_fail(struct mdraid_softc *, uint32_t, const char *);
bool	mdraid_meta(struct mdraid_softc *);
int	mdraid_flush(struct mdraid_softc *);

/* mdraid_io.c */
int	mdraid_io_attach(struct mdraid_softc *);
void	mdraid_io_detach(struct mdraid_softc *);
int	mdraid_start(struct mdraid_softc *);
void	mdraid_stop(struct mdraid_softc *);
void	mdraid_kick(struct mdraid_softc *);
void	mdraid_strategy(struct mdraid_softc *, struct buf *);

#endif /* !_MDRAID_H_ */
