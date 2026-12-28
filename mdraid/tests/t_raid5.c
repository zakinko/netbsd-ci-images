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
 * Writing to RAID5 and RAID1 on disks that fail, with a machine that crashes.
 *
 * The code under test drives simulated disks.  A disk has a volatile cache: a
 * crash keeps any part of what has been written since the last flush.
 * Transfers finish in any order, reads and writes may fail, members die.  A
 * model knows for each sector of the array which contents are allowed.  After
 * a crash the disks alone are looked at, for the two rules of
 * the design:
 *
 *	- where the superblocks say that the parity is right it is right, and
 *	  every sector, reconstructed or not, holds something that is allowed;
 *	- an array of which that is not known is refused.
 *
 * First a number of short stories is told again and again, and the machine
 * dies at each write and flush in turn; then long ones, with crashes at random.
 *
 * With RAID1 the first rule is that below the resync position all copies are
 * the same.  Above it each may have something else that is allowed, but only
 * one of them is read as long as it is there.
 *
 * usage: t_raid5 [stories [steps [level]]]
 */

#include <setjmp.h>

#include "t_lib.h"

#define	MAXN		5
#define	MAXSECS		1024U		/* used of each member */
#define	MAXUSER		(MAXSECS * (MAXN - 1))
#define	NCAND		12
#define	NOPS		4
#define	NREQS		3
#define	MAXCUT		64U		/* sectors in an operation */
#define	MAXREQ		256U

/* The contents of a sector are one number, repeated. */
typedef uint64_t word;

struct disk {
	word		cur[MAXSECS];	/* what a read returns */
	word		safe[MAXSECS];	/* what is left after a crash */
	uint8_t		bad[MAXSECS];	/* 1: until rewritten; 2: for good */
	uint8_t		sbcur[MDC_SBSIZE], sbsafe[MDC_SBSIZE];
	int		dead;
	int		writefail;	/* the next so many writes fail */
};

/* What a sector of the array may contain, the latest last. */
struct content {
	word		cand[NCAND];
	uint8_t		n;
	uint8_t		busy;		/* being written */
	uint8_t		unsure;		/* any of them may be read */
	uint8_t		equal;		/* RAID1: on all copies */
};

struct request {
	int		used;
	enum mdc_r5kind	kind;
	uint64_t	sector;
	uint32_t	len;
	struct mdc_r5req rq;
	int		more;		/* rq is not used up */
	unsigned	nops;
	enum mdc_error	error;
	uint8_t		data[MAXREQ * MDC_SECTOR];
};

struct op {
	struct mdc_r5op	op;		/* first: found by its address */
	struct mdc_r5role roles[MAXN];
	uint8_t		buf[MAXN][MAXCUT * MDC_SECTOR];
	int		used;
	struct request	*req;		/* NULL: resync */
	uint8_t		waiting[MAXN];	/* transfer has not been done */
};

static struct {
	struct t_kit	k;
	struct disk	disk[MAXN];
	struct content	user[MAXUSER];
	struct request	req[NREQS];
	struct op	op[NOPS + 1];	/* the last one is for resync */
	struct mdc_r5queue q;
	uint32_t	maxcut, align;
	int		through;	/* no volatile caches */
	int		asking;		/* use mdc_work() */
	int		faults;		/* there may be trouble */
	int		sick;		/* there was */
	int		dirty;
	int		stuck;		/* the resync waits */
	unsigned	current;	/* RAID1: members of the last start */
} w;

static int	level = 5;
static jmp_buf	died;
static unsigned long ticks, cut;	/* the machine dies at that tick */
static uint64_t	serial;
static unsigned	ncrash, nstart, nrefused, ndegraded, nwrites, nreads, nsyncs,
		nfailed, nfixed, nerrors, nholes, nwaits, nunfit;

/*
 * Something that changes a disk is about to happen, and may be the last thing
 * that does.
 */
static void
tick(void)
{

	if (++ticks == cut)
		longjmp(died, 1);
}

static word
newword(void)
{
	word x = ++serial * 0x9e3779b97f4a7c15U;

	x = (x ^ x >> 30) * 0xbf58476d1ce4e5b9U;
	return x ^ x >> 27;
}

static void
expand(uint8_t *p, word x)
{
	size_t i;

	for (i = 0; i < MDC_SECTOR; i += sizeof(x))
		memcpy(p + i, &x, sizeof(x));
}

static word
collapse(const uint8_t *p)
{
	word x, y;
	size_t i;

	memcpy(&x, p, sizeof(x));
	for (i = 0; i < MDC_SECTOR; i += sizeof(x)) {
		memcpy(&y, p + i, sizeof(y));
		CHECK(x == y, "a sector is not all of one piece");
		if (x != y)
			break;
	}
	return x;
}

/* ---- Disks. ---- */

static int
disk_flush(struct disk *d)
{

	tick();
	if (d->dead)
		return 1;
	memcpy(d->safe, d->cur, sizeof(d->safe));
	memcpy(d->sbsafe, d->sbcur, sizeof(d->sbsafe));
	return 0;
}

static int
disk_write(struct disk *d, uint64_t sec, uint32_t len, const uint8_t *buf)
{
	uint32_t i;

	CHECK(w.k.a.writev == MDC_OK, "written although it is read-only");
	if (d->dead)
		return 1;
	if (d->writefail > 0) {
		d->writefail--;
		return 1;
	}
	for (i = 0; i < len; i++) {
		tick();
		d->cur[sec + i] = collapse(buf + (size_t)i * MDC_SECTOR);
		if (w.through || t_rand() % 4 == 0)
			d->safe[sec + i] = d->cur[sec + i];
		if (d->bad[sec + i] == 1)
			d->bad[sec + i] = 0;
	}
	return 0;
}

static int
disk_read(const struct disk *d, uint64_t sec, uint32_t len, uint8_t *buf)
{
	uint32_t i;

	if (d->dead)
		return 1;
	for (i = 0; i < len; i++) {
		if (d->bad[sec + i] != 0)
			return 1;
		expand(buf + (size_t)i * MDC_SECTOR, d->cur[sec + i]);
	}
	return 0;
}

/* The power is gone. */
static void
disk_cut(struct disk *d)
{
	unsigned i;

	for (i = 0; i < MAXSECS; i++) {
		if (t_rand() % 2 == 0)
			d->safe[i] = d->cur[i];
		d->cur[i] = d->safe[i];
	}
	if (t_rand() % 2 == 0)
		memcpy(d->sbsafe, d->sbcur, sizeof(d->sbsafe));
	memcpy(d->sbcur, d->sbsafe, sizeof(d->sbcur));
	d->writefail = 0;
}

/* ---- Superblocks, as md_linux.c does it. ---- */

/* RAID1: another copy is read from now on, 3.5. */
static void
other_copy(uint64_t s, uint64_t end)
{

	for (; s < end; s++)
		if (!w.user[s].equal)
			w.user[s].unsure = 1;
}

/* One round of superblocks. */
static void
write_round(void (*failed)(struct mdc_array *, uint32_t))
{
	struct mdc_array *a = &w.k.a;
	int err[MAXN] = { 0 }, filled[MAXN];
	uint64_t sec;
	uint32_t i, n;

	for (i = 0; i < w.k.nm; i++) {
		filled[i] = mdc_update_fill(a, i, &sec, &n);
		if (!filled[i])
			continue;
		tick();
		err[i] = w.disk[i].dead || (w.faults && t_rand() % 200 == 0);
		if (!err[i])
			memcpy(w.disk[i].sbcur, w.k.raw[i],
			    (size_t)n * MDC_SECTOR);
	}
	for (i = 0; i < w.k.nm; i++)
		if (filled[i] && !err[i])
			err[i] = disk_flush(&w.disk[i]);
	for (i = 0; i < w.k.nm; i++)
		if (err[i])
			failed(a, i);
}

static void
update_failed(struct mdc_array *a, uint32_t i)
{

	(void)mdc_update_failed(a, i);
}

static int
do_update(enum mdc_event ev, uint64_t arg)
{
	struct mdc_array *a = &w.k.a;

	if (mdc_update_begin(a, ev, arg, 1) != MDC_OK)
		return 0;
	if (a->rounds == 0)
		return 1;
	do
		write_round(update_failed);
	while (mdc_update_done(a));
	return !a->broken;
}

/* The same by asking, which also flushes. */
static int
do_work(enum mdc_event ev, uint64_t arg)
{
	struct mdc_array *a = &w.k.a;
	enum mdc_work what;
	uint32_t i;

	mdc_ask(a, ev, arg);
	while ((what = mdc_work(a, 1)) != MDC_W_NOTHING) {
		if (what == MDC_W_WRITE) {
			write_round(mdc_work_failed);
			continue;
		}
		for (i = 0; i < w.k.nm; i++)
			if (w.k.m[i].state == MDC_M_ACTIVE &&
			    disk_flush(&w.disk[i]))
				mdc_work_failed(a, i);
	}
	CHECK(mdc_settled(a), "not settled");
	if (a->broken || a->writev != MDC_OK)
		return 0;
	return ev == MDC_EV_DIRTY ? a->dirty : ev == MDC_EV_CLEAN ?
	    !a->dirty : ev != MDC_EV_FAIL || w.k.m[arg].state != MDC_M_ACTIVE;
}

static void
source_was(uint32_t source)
{

	if (source != mdc_resync_source(&w.k.a) && w.k.a.resync != MDC_INSYNC)
		other_copy(w.k.a.resync, w.k.a.geom.sectors);
}

static int
update(enum mdc_event ev, uint64_t arg)
{
	const uint32_t source = mdc_resync_source(&w.k.a);
	int done = w.asking ? do_work(ev, arg) : do_update(ev, arg);

	source_was(source);
	return done;
}

static int
fail(uint32_t i)
{

	nfailed++;
	return update(MDC_EV_FAIL, i);
}

/*
 * Make all that has been written durable; a member that cannot has failed.
 * Zero if the array cannot do without it.
 */
static int
flush_members(void)
{
	uint32_t i;
	int done = 1;

	for (i = 0; i < w.k.nm; i++)
		if (w.k.m[i].state == MDC_M_ACTIVE && disk_flush(&w.disk[i]))
			done &= fail(i);
	return done;
}

/* ---- The model. ---- */

static int
allowed(const struct content *c, word x)
{
	unsigned i;

	for (i = 0; i < c->n; i++)
		if (c->cand[i] == x)
			return 1;
	return 0;
}

/* This is the only thing that may be there from now on. */
static void
settle(struct content *c, word x)
{

	c->cand[0] = x;
	c->n = 1;
	c->unsure = 0;
}

static void
settle_all(void)
{
	struct content *c;
	uint64_t s;

	for (s = 0; s < w.k.a.geom.sectors; s++) {
		c = &w.user[s];
		if (!c->busy && !c->unsure &&
		    (level != 1 || c->equal || s < w.k.a.resync))
			settle(c, c->cand[c->n - 1]);
	}
}

static void
request_done(struct request *r)
{
	struct content *c;
	uint32_t i;
	word x;

	r->used = 0;
	if (r->error != MDC_OK) {
		nerrors++;
		CHECK(w.k.a.missing != 0 || w.sick, "error without a cause: "
		    "%s", mdc_strerror(r->error));
	}
	for (i = 0; i < r->len; i++) {
		c = &w.user[r->sector + i];
		c->busy = 0;
		if (r->kind == MDC_R5_WRITE) {
			c->equal = r->error == MDC_OK;
			if (r->error != MDC_OK)
				c->unsure = 1;
			else if (w.through && !c->unsure)
				settle(c, c->cand[c->n - 1]);
			continue;
		}
		if (r->error != MDC_OK)
			continue;
		x = collapse(r->data + (size_t)i * MDC_SECTOR);
		CHECK(c->unsure ? allowed(c, x) : x == c->cand[c->n - 1],
		    "sector %" PRIu64 " reads %" PRIx64 " of %u", r->sector +
		    i, x, c->n);
	}
}

/* ---- The caller of md_raid5.c. ---- */

static void	start_ops(void);

static struct op *
free_op(void)
{
	unsigned i;

	for (i = 0; i < NOPS; i++)
		if (!w.op[i].used)
			return &w.op[i];
	return NULL;
}

/*
 * After a write or a resync the row is right in these sectors, wherever the
 * position is, and nothing is reported as written that cannot be read.
 */
static void
op_check(const struct op *o)
{
	const struct mdc_array *a = &w.k.a;
	uint64_t msec;
	uint32_t r;
	word x;

	if (level == 1) {
		for (r = 0; r < a->geom.n; r++) {
			if (a->roles[r].member == MDC_NOMEMBER)
				continue;
			CHECK(memcmp(&w.disk[a->roles[r].member].cur[o->op.msec],
			    &w.disk[a->members[mdc_resync_source(a)].role].cur
			    [o->op.msec], o->op.len * sizeof(x)) == 0,
			    "the copies differ at %" PRIu64, o->op.msec);
		}
		return;
	}
	for (r = 0; r < a->geom.n; r++)
		CHECK(o->roles[r].user == NULL ||
		    a->roles[r].member != MDC_NOMEMBER ||
		    o->op.msec + o->op.len <= mdc_resync_reached(a) ||
		    o->op.msec + o->op.len <= a->resync,
		    "written, but it cannot be read");
	if (a->missing != 0 || o->op.unfit)
		return;
	for (msec = o->op.msec; msec < o->op.msec + o->op.len; msec++) {
		for (x = 0, r = 0; r < a->geom.n; r++)
			x ^= w.disk[a->roles[r].member].cur[msec];
		CHECK(x == 0, "the parity of %" PRIu64 " does not fit", msec);
	}
}

/* As long as all members are there, one that cannot read is no reason. */
static void
op_excuse(const struct op *o)
{
	const struct mdc_array *a = &w.k.a;
	unsigned n = 0;
	uint32_t r, i;

	if (level != 5 || a->missing != 0 || !mdc_writable(a))
		return;
	for (r = 0; r < a->geom.n; r++) {
		for (i = 0; i < o->op.len; i++)
			if (w.disk[a->roles[r].member].dead ||
			    w.disk[a->roles[r].member].bad[o->op.msec + i])
				break;
		n += i < o->op.len;
	}
	CHECK(n > 1, "a write of %" PRIu32 " at %" PRIu64 " fails: %s",
	    o->op.len, o->op.msec, mdc_strerror(o->op.error));
}

static void
op_done(struct op *o)
{
	struct request *r = o->req;
	enum mdc_r5left left;
	uint64_t reached;
	uint32_t i;

	for (i = 0; level == 1 && r == NULL && i < w.k.a.geom.n; i++)
		if (o->roles[i].repaired)
			other_copy(o->op.msec, o->op.msec + o->op.len);
	if (o->op.error == MDC_OK && o->op.kind != MDC_R5_READ) {
		op_check(o);
		nunfit += level == 5 && o->op.unfit;
	}
	if (o->op.error != MDC_OK && o->op.kind == MDC_R5_WRITE)
		op_excuse(o);
	reached = mdc_resync_reached(&w.k.a);
	left = mdc_raid5_leave(&w.k.a, &w.q, &o->op);
	CHECK(reached <= mdc_resync_reached(&w.k.a), "the resync goes back");
	o->used = 0;
	if (r != NULL) {
		if (o->op.error != MDC_OK)
			r->error = o->op.error;
		if (--r->nops == 0 && !r->more)
			request_done(r);
		return;
	}
	nfixed += o->op.corrected;
	nwaits += left == MDC_R5_WAIT;
	nholes += left == MDC_R5_HOLE;
	if (left == MDC_R5_WAIT)
		w.stuck = level == 1 ? INT32_MAX : 50;
}

static void
op_step(struct op *o)
{
	const struct mdc_array *a = &w.k.a;
	enum mdc_r5next next;
	uint32_t r, i;

	while ((next = level == 1 ? mdc_raid1_step(a, &o->op) :
	    mdc_raid5_step(a, &o->op)) == MDC_R5_FAIL) {
		i = a->roles[o->op.bad].member;
		if (i == MDC_NOMEMBER) {
			CHECK(0, "role %" PRIu32 " cannot fail", o->op.bad);
			longjmp(died, 1);
		}
		(void)fail(i);
	}
	if (next == MDC_R5_DONE) {
		op_done(o);
		return;
	}
	for (r = 0; r < a->geom.n; r++)
		o->waiting[r] = o->roles[r].todo != MDC_R5_NOTHING;
}

/* Do one of the transfers that are under way, any one.  Zero if none is. */
static int
transfer(void)
{
	const struct mdc_array *a = &w.k.a;
	struct op *o;
	unsigned i, r, n = 0, pick;
	uint32_t member;
	uint64_t sec;
	int more;

	for (i = 0; i <= NOPS; i++)
		for (r = 0; w.op[i].used && r < a->geom.n; r++)
			n += w.op[i].waiting[r];
	if (n == 0)
		return 0;
	pick = t_rand() % n;
	for (o = w.op;; o++) {
		for (r = 0; o->used && r < a->geom.n; r++)
			if (o->waiting[r] && pick-- == 0)
				goto found;
	}
found:
	o->waiting[r] = 0;
	if (mdc_role_map(a, r, o->op.msec, o->op.len, &member, &sec) !=
	    MDC_OK) {
		o->roles[r].failed = 1;
	} else {
		sec -= w.k.m[member].sb.data_offset;
		if (o->roles[r].todo == MDC_R5_PUT)
			o->roles[r].failed = disk_write(&w.disk[member], sec,
			    o->op.len, o->roles[r].buf) != 0;
		else
			o->roles[r].failed = disk_read(&w.disk[member], sec,
			    o->op.len, o->roles[r].buf) != 0;
	}
	for (more = 0, i = 0; i < a->geom.n; i++)
		more |= o->waiting[i];
	if (!more) {
		op_step(o);
		start_ops();
	}
	return 1;
}

static void
start_ops(void)
{
	struct mdc_r5op *op;

	while ((op = mdc_raid5_next(&w.q)) != NULL)
		op_step((struct op *)(void *)op);
}

static int
cut_op(struct request *r, struct op *o)
{
	struct mdc_r5req *rq = &r->rq;
	uint32_t len;

	if (level == 5)
		return mdc_raid5_cut(&w.k.a, rq, w.maxcut, &o->op);
	if (rq->len == 0)
		return 0;
	len = rq->len < w.maxcut ? (uint32_t)rq->len : w.maxcut;
	mdc_raid1_setup(&w.k.a, &o->op, r->kind, rq->sector, len, rq->data);
	rq->sector += len;
	rq->len -= len;
	rq->data += (size_t)len * MDC_SECTOR;
	return 1;
}

/* Give operations to the requests as long as there are any. */
static void
fill_ops(void)
{
	struct request *r;
	struct op *o;

	for (r = w.req; r < w.req + NREQS; r++) {
		while (r->used && r->more && (o = free_op()) != NULL) {
			if (!cut_op(r, o)) {
				r->more = 0;
				if (r->nops == 0)
					request_done(r);
				break;
			}
			o->used = 1;
			o->req = r;
			memset(o->waiting, 0, sizeof(o->waiting));
			r->nops++;
			mdc_raid5_enter(&w.q, &o->op);
		}
	}
	start_ops();
}

static void
drain(void)
{

	do
		fill_ops();
	while (transfer());
}

/* ---- The user. ---- */

static struct request *
new_request(void)
{
	const uint32_t size = (uint32_t)w.k.a.geom.sectors, row =
	    level == 1 ? 64 : w.k.a.geom.chunk * w.k.a.geom.ndata;
	struct request *r;
	uint32_t i, len;

	for (r = w.req; r->used; r++)
		if (r == w.req + NREQS - 1)
			return NULL;
	len = t_rand() % 3 == 0 ? row : t_rand() % (2 * row);
	r->sector = t_rand() % size;
	if (t_rand() % 3 == 0)
		r->sector -= r->sector % row;
	r->sector -= r->sector % w.align;
	if (len > MAXREQ)
		len = MAXREQ;
	len -= len % w.align;
	if (len == 0)
		len = w.align;
	if (len > size - r->sector)
		len = (uint32_t)(size - r->sector);
	r->len = len;
	for (i = 0; i < len; i++)
		if (w.user[r->sector + i].busy ||
		    w.user[r->sector + i].n > NCAND - 2)
			return NULL;
	return r;
}

/* Put a new word into each sector of the request; it may already be read. */
static void
scribble(struct request *r)
{
	struct content *c;
	uint32_t i;

	for (i = 0; i < r->len; i++) {
		c = &w.user[r->sector + i];
		c->cand[c->n] = newword();
		expand(r->data + (size_t)i * MDC_SECTOR, c->cand[c->n++]);
	}
}

static void
begin_request(struct request *r, enum mdc_r5kind kind)
{
	uint32_t i;

	r->kind = kind;
	if (kind == MDC_R5_WRITE && w.k.a.writev != MDC_OK)
		return;
	if (kind == MDC_R5_WRITE) {
		/* 4.1 step 1 */
		if (!w.dirty && !update(MDC_EV_DIRTY, 0))
			return;
		w.dirty = 1;
		scribble(r);
		nwrites++;
	} else
		nreads++;
	if (level == 1) {
		r->rq.sector = r->sector;
		r->rq.len = r->len;
		r->rq.data = r->data;
	} else if (mdc_raid5_request(&w.k.a, &r->rq, kind, r->sector, r->len,
	    r->data) != MDC_OK) {
		CHECK(0, "request");
		return;
	}
	for (i = 0; i < r->len; i++)
		w.user[r->sector + i].busy = 1;
	r->used = r->more = 1;
	r->nops = 0;
	r->error = MDC_OK;
}

static void
user_request(enum mdc_r5kind kind)
{
	struct request *r = new_request();

	/* mdc_lost() may have left too few. */
	if (r != NULL && w.k.a.readv == MDC_OK)
		begin_request(r, kind);
}

/* A program changes its memory while it is being written. */
static void
user_scribble(void)
{
	struct request *r = &w.req[t_rand() % NREQS];
	uint32_t i;

	if (!r->used || r->kind != MDC_R5_WRITE ||
	    w.user[r->sector].n > NCAND - 2)
		return;
	for (i = 0; i < r->len; i++)
		if (w.user[r->sector + i].n > NCAND - 2)
			return;
	scribble(r);
	for (i = 0; i < r->len; i++)
		w.user[r->sector + i].unsure = 1;
}

/* fsync */
static void
user_flush(void)
{

	drain();
	if (flush_members() && !w.k.a.broken)
		settle_all();
}

/*
 * Nothing is under way.  Is the parity right wherever it is believed, and is
 * the array called in sync only when that is everywhere?
 */
static void
check_parity(void)
{
	const struct mdc_array *a = &w.k.a;
	const uint64_t reached = mdc_resync_reached(a) > a->resync ?
	    mdc_resync_reached(a) : a->resync;
	uint64_t msec;
	uint32_t r, i, n = 0;
	word x;

	if (level != 5 || a->missing != 0 || a->broken)
		return;
	CHECK(a->nholes == 0 || a->resync != MDC_INSYNC, "in sync with holes");
	for (i = 1; i < a->nholes; i++)
		CHECK((a->holes[i - 1] | 7) < (a->holes[i] | 7),
		    "holes not sorted");
	for (msec = 0; msec < a->geom.rows * a->geom.chunk; msec++) {
		while (n < a->nholes && (a->holes[n] | 7) < msec)
			n++;
		if (msec >= reached - reached % MDC_HOLE ||
		    (n < a->nholes && (a->holes[n] | 7) - 7 <= msec))
			continue;
		for (x = 0, r = 0; r < a->geom.n; r++)
			x ^= w.disk[a->roles[r].member].cur[msec];
		CHECK(x == 0, "the parity of %" PRIu64 " is believed", msec);
	}
}

static void
idle(void)
{

	drain();
	check_parity();
	if ((w.asking || flush_members()) && w.dirty &&
	    update(MDC_EV_CLEAN, 0))
		w.dirty = 0;
}

static void
resync_some(void)
{
	struct mdc_array *a = &w.k.a;
	struct op *o = &w.op[NOPS];

	if (w.stuck > 0) {
		w.stuck--;
		return;
	}
	if (o->used || a->resync == MDC_INSYNC ||
	    (a->missing != 0 && level != 1) || a->writev != MDC_OK ||
	    (a->resync == a->size && !mdc_hole_due(a)))
		return;
	/* On disk only what is there for good, 4.4. */
	if (mdc_resync_reached(a) > a->resync && (w.dirty || t_rand() % 4 == 0)) {
		if (!w.dirty && !w.asking && !flush_members())
			return;
		if (!update(MDC_EV_RESYNC, mdc_resync_reached(a)) || a->resync == MDC_INSYNC)
			return;
	}
	if (!(level == 1 ? mdc_raid1_resync(a, w.maxcut, &o->op) :
	    mdc_raid5_resync(a, w.maxcut, &o->op))) {
		if (w.asking || flush_members())
			(void)update(MDC_EV_RESYNC, a->size);
		return;
	}
	o->used = 1;
	o->req = NULL;
	memset(o->waiting, 0, sizeof(o->waiting));
	nsyncs++;
	mdc_raid5_enter(&w.q, &o->op);
	start_ops();
}

static void
trouble(void)
{
	struct disk *d = &w.disk[t_rand() % w.k.nm];
	const uint32_t source = mdc_resync_source(&w.k.a);

	w.sick = 1;
	switch (t_rand() % 8) {
	case 0:
		d->dead = 1;
		/* It is pulled out, and the array hears of it at once. */
		if (!w.k.a.started && t_rand() % 2 == 0)
			CHECK(mdc_lost(&w.k.a, (uint32_t)(d - w.disk)) ==
			    MDC_OK, "lost");
		source_was(source);
		break;
	case 1:
		d->writefail = 1;
		break;
	default:
		d->bad[t_rand() % w.k.a.size] = t_rand() % 8 == 0 ? 2 : 1;
		break;
	}
}

static void
play(unsigned long steps)
{

	while (steps-- > 0 && !w.k.a.broken && t_failures < 20) {
		switch (t_rand() % 16) {
		case 0:
		case 1:
			user_request(MDC_R5_WRITE);
			break;
		case 2:
			user_request(MDC_R5_READ);
			break;
		case 3:
			if (t_rand() % 3 == 0)
				user_flush();
			break;
		case 4:
			if (t_rand() % 4 == 0)
				idle();
			break;
		case 5:
		case 6:
			resync_some();
			break;
		case 7:
			if (w.faults && t_rand() % 8 == 0)
				trouble();
			break;
		case 8:
			if (t_rand() % 8 == 0)
				user_scribble();
			break;
		default:
			(void)transfer();
			break;
		}
		fill_ops();
	}
}

/* ---- After a crash. ---- */

/* The same for RAID1. */
static void
inspect1(void)
{
	const struct mdc_array *a = &w.k.a;
	struct content *c, new;
	uint64_t s, sec, n;
	uint32_t r, i, source;
	word x;

	for (s = 0; s < a->geom.sectors; s++) {
		c = &w.user[s];
		CHECK(mdc_read_map(a, s, 1, &source, &sec, &n) == MDC_OK,
		    "read_map");
		memset(&new, 0, sizeof(new));
		for (r = 0; r <= a->geom.n; r++) {
			/* The one that is read comes last. */
			i = r == a->geom.n ? source : a->roles[r].member;
			if (i == MDC_NOMEMBER)
				continue;
			x = w.disk[i].cur[s];
			CHECK(allowed(c, x), "sector %" PRIu64 " of %" PRIu32
			    " has %" PRIx64 ", not one of %u", s, i, x, c->n);
			CHECK(s >= a->resync || x == w.disk[source].cur[s],
			    "copies of %" PRIu64 " differ below %" PRIu64, s,
			    a->resync);
			new.cand[new.n++] = x;
		}
		*c = new;
	}
}

/*
 * RAID1 can go on with any member, also with one that has failed long ago, if
 * the others are not there.  Nothing on it tells, so do not ask for it.
 */
static int
outdated(unsigned away)
{
	uint64_t events, all = 0, here = 0;
	unsigned i;

	if (level != 1)
		return 0;
	if (~away == 0)
		return 1;
	for (i = 0; i < w.k.nm; i++) {
		events = w.k.spec.version == MDC_V090 ?
		    mdc_word64(w.disk[i].sbcur, MDC_ORDER_LE, S0_EVENTS) :
		    mdc_le64(w.disk[i].sbcur + S1_EVENTS);
		if (events > all)
			all = events;
		if (!(away >> i & 1) && !w.disk[i].dead && events > here)
			here = events;
	}
	return here + 1 < all;
}

/*
 * Look at the disks as they are.  The array has been assembled, and nothing
 * has been written since.
 */
static void
inspect(void)
{
	const struct mdc_array *a = &w.k.a;
	const uint32_t none = MDC_NOMEMBER;
	struct content *c;
	uint64_t s, msec;
	uint32_t r, role, i;
	word x, all;

	if (level == 1) {
		for (w.current = 0, i = 0; i < w.k.nm; i++)
			if (w.k.m[i].state == MDC_M_ACTIVE)
				w.current |= 1U << i;
		inspect1();
		return;
	}
	for (s = 0; s < a->geom.sectors; s++) {
		c = &w.user[s];
		(void)mdc_map(&a->geom, s, 0, &role, &msec, NULL);
		for (all = 0, r = 0; r < a->geom.n; r++) {
			i = a->roles[r].member;
			if (i != none && r != role)
				all ^= w.disk[i].cur[msec];
		}
		i = a->roles[role].member;
		x = i != none ? w.disk[i].cur[msec] : all;
		CHECK(allowed(c, x), "sector %" PRIu64 " (%s) has %" PRIx64
		    ", not one of %u", s, i != none ? "read" : "reconstructed",
		    x, c->n);
		CHECK(a->missing != 0 || msec >= a->resync || x == all,
		    "parity of sector %" PRIu64 " is wrong below %" PRIu64, s,
		    a->resync);
		/* From now on it has to stay. */
		settle(c, x);
	}
}

/*
 * Start from what is on the disks, without those in the mask.  Zero if the
 * array is refused.
 */
static int
start(unsigned away)
{
	struct mdc_array *a = &w.k.a;
	unsigned i, r, bad;

	/*
	 * A member that was not taken the last time, when nothing has been
	 * written, is taken for current if it comes alone.
	 */
	if (level == 1 && !a->started)
		away |= ~w.current;
	if (outdated(away))
		return 0;
	nstart++;
	memset(w.req, 0, sizeof(w.req));
	for (i = 0; i <= NOPS; i++) {
		w.op[i].used = 0;
		w.op[i].op.roles = w.op[i].roles;
		for (r = 0; r < MAXN; r++)
			w.op[i].roles[r].buf = w.op[i].buf[level == 1 ? 0 : r];
	}
	w.q.first = NULL;
	w.dirty = 0;
	w.stuck = 0;
	for (i = 0; i < w.k.nm; i++) {
		memcpy(w.k.raw[i], w.disk[i].sbcur, MDC_SBSIZE);
		w.k.m[i].raw = w.k.raw[i];
	}
	for (i = 0; i < w.k.a.geom.sectors; i++)
		w.user[i].busy = 0;
	t_decode(&w.k);
	for (bad = 0, i = 0; i < w.k.nm; i++) {
		if (!(away >> i & 1) && !w.disk[i].dead)
			continue;
		w.k.m[i].why = MDC_E_MAGIC;
		bad++;
	}
	if (mdc_assemble(a, w.k.m, w.k.nm, w.k.roles, MDC_MAXDEV) != MDC_OK) {
		CHECK(a->missing != 0 || bad == w.k.nm, "refused: %s",
		    mdc_strerror(a->readv));
		nrefused++;
		return 0;
	}
	if (a->missing != 0) {
		ndegraded++;
		CHECK(level == 1 ? a->writev == MDC_OK :
		    a->writev == MDC_E_DEGRADED && a->resync == MDC_INSYNC,
		    "degraded: %s", mdc_strerror(a->writev));
		CHECK(level == 1 || mdc_update_begin(a, MDC_EV_DIRTY, 0, 1) ==
		    MDC_E_DEGRADED, "written without being asked for");
	}
	inspect();
	if (w.faults && t_rand() % 8 == 0) {
		mdc_read_only(a);
		CHECK(a->writev == MDC_E_READONLY, "read-only");
		return 1;
	}
	mdc_allow_degraded(a);
	CHECK(a->writev == MDC_OK, "not writable: %s",
	    mdc_strerror(a->writev));
	return 1;
}

static void
crash(void)
{
	unsigned i;

	ncrash++;
	for (i = 0; i < w.k.nm; i++) {
		disk_cut(&w.disk[i]);
		/* Some that seemed dead are back, with what they had. */
		if (w.disk[i].dead && t_rand() % 2 == 0)
			w.disk[i].dead = 0;
	}
}

/* Without further trouble everything has to come right again. */
static void
recover(void)
{
	struct mdc_array *a = &w.k.a;
	unsigned long guard = 0;
	unsigned i;

	w.faults = w.sick = 0;
	cut = 0;
	/* It may have been read-only. */
	if (!start(0))
		return;
	for (i = 0; i < w.k.nm; i++) {
		w.disk[i].writefail = 0;
		memset(w.disk[i].bad, 0, sizeof(w.disk[i].bad));
	}
	w.stuck = 0;
	while ((level == 1 || a->missing == 0) && a->resync != MDC_INSYNC) {
		resync_some();
		drain();
		check_parity();
		if (guard++ > 100000) {
			CHECK(0, "the resync does not end");
			return;
		}
	}
	user_request(MDC_R5_WRITE);
	idle();
	CHECK(!w.dirty, "not clean");
	/* Complete and clean now, so this checks all of the parity. */
	if (start(0))
		CHECK(a->missing != 0 || a->resync == MDC_INSYNC, "resync");
	else {
		CHECK(outdated(0), "refused after a clean stop");
		return;
	}
	/* Any one member can be missing. */
	if (a->missing == 0) {
		i = t_rand() % w.k.nm;
		if (outdated(1U << i))
			return;
		CHECK(start(1U << i), "degraded and clean");
		user_request(MDC_R5_READ);
		drain();
	}
}

/* ---- Arrays. ---- */

static void	make(const struct t_spec *);

static void
fresh(void)
{
	static const enum mdc_version v[] =
	    { MDC_V10, MDC_V11, MDC_V12, MDC_V090 };
	static const uint32_t chunks[] = { 8, 8, 16, 32, 128 };
	struct t_spec s;

	memset(&s, 0, sizeof(s));
	s.version = v[t_rand() % nitems(v)];
	s.level = level;
	s.layout = level == 1 ? 0 : t_rand() % 8 == 0 ? 4 + t_rand() % 2 : t_rand() % 4;
	s.chunk = chunks[t_rand() % nitems(chunks)];
	s.n = s.ndev = 3 + t_rand() % 3;
	s.devsize = 16384;
	s.data_offset = s.version == MDC_V11 || s.version == MDC_V12 ? 2048 :
	    0;
	s.size = s.chunk * (2 + t_rand() % 3);
	/* Not a whole number of chunks, 6.5. */
	if (t_rand() % 4 == 0 && s.version != MDC_V090)
		s.size += t_rand() % s.chunk;
	s.data_size = 14336;
	s.events = 100;
	/* The parity above a position may be anything. */
	s.resync = t_rand() % 4 == 0 ? t_rand() % s.size : MDC_INSYNC;
	s.bitmap = t_rand() % 2;
	if (level == 1) {
		s.chunk = 0;
		s.n = s.ndev = 2 + t_rand() % 3;
		s.size -= s.version == MDC_V090 ? s.size % 8 : 0;
		if (s.resync != MDC_INSYNC)
			s.resync %= s.size;
	}
	make(&s);
}

/* An array as it is described, and in it something. */
static void
make(const struct t_spec *sp)
{
	const struct t_spec s = *sp;
	unsigned i, r;
	uint64_t row;
	uint32_t p, q;
	word x;
	struct mdc_unmapped u;

	memset(&w, 0, sizeof(w));
	t_build(&w.k, &s);
	(void)t_assemble(&w.k);
	CHECK(w.k.a.writev == MDC_OK, "%s", mdc_strerror(w.k.a.writev));
	w.current = ~0U;
	w.maxcut = 8U << t_rand() % 4;
	w.align = t_rand() % 3 == 0 ? 8 : 1;
	w.through = t_rand() % 3 == 0;
	w.asking = t_rand() % 2 == 0;
	for (i = 0; i < s.n; i++)
		memcpy(w.disk[i].sbcur, w.k.raw[i], MDC_SBSIZE);
	for (i = 0; i < w.k.a.geom.sectors; i++)
		settle(&w.user[i], newword());
	for (row = 0; level == 1 && row < s.size; row++)
		for (r = 0; r < s.n; r++) {
			x = r == 0 || row < s.resync ? w.user[row].cand[0] :
			    newword();
			w.disk[r].cur[row] = x;
			w.user[row].cand[w.user[row].n++] = x;
		}
	for (row = 0; level == 5 && row < s.size; row++) {
		if (row / s.chunk >= w.k.a.geom.rows)
			break;
		mdc_parity(&w.k.a.geom, row / s.chunk, &p, &q);
		for (x = 0, r = 0; r < s.n; r++) {
			if (r == p)
				continue;
			(void)mdc_unmap(&w.k.a.geom, r, row, &u);
			w.disk[r].cur[row] = w.user[u.sector].cand[0];
			x ^= w.disk[r].cur[row];
		}
		w.disk[p].cur[row] = row < s.resync ? x : newword();
	}
	for (i = 0; i < s.n; i++) {
		memcpy(w.disk[i].safe, w.disk[i].cur, sizeof(w.disk[i].safe));
		memcpy(w.disk[i].sbsafe, w.disk[i].sbcur, MDC_SBSIZE);
	}
}

/* ---- Data that is lost, one thing after the other. ---- */

/* A request that nothing else gets in the way of. */
static enum mdc_error
io(enum mdc_r5kind kind, uint64_t sector, uint32_t len)
{
	struct request *r = &w.req[0];
	uint32_t i;

	drain();
	for (i = 0; i < len; i++)
		if (w.user[sector + i].n > NCAND - 2)
			settle(&w.user[sector + i], w.user[sector +
			    i].cand[w.user[sector + i].n - 1]);
	r->sector = sector;
	r->len = len;
	begin_request(r, kind);
	drain();
	CHECK(!r->used, "the request does not end");
	return r->error;
}

/* As far as it goes. */
static void
resync_all(void)
{
	const unsigned waits = nwaits;
	unsigned guard = 0;

	do {
		w.stuck = 0;
		resync_some();
		drain();
	} while (nwaits == waits && ++guard < 4 * MAXSECS);
	w.stuck = 0;
	check_parity();
}

/* Where a sector of the array is. */
static uint64_t
place(uint64_t sector, uint32_t *member)
{
	uint32_t role;
	uint64_t msec;

	(void)mdc_map(&w.k.a.geom, sector, 0, &role, &msec, NULL);
	*member = w.k.a.roles[role].member;
	return msec;
}

/* The sector of the data that comes next in the same columns. */
static uint64_t
neighbour(uint64_t sector)
{
	const uint64_t chunk = w.k.a.geom.chunk, width = chunk *
	    w.k.a.geom.ndata;

	return sector - sector % width + (sector % width + chunk) % width;
}

static uint64_t
spoil(uint64_t sector, uint8_t how)
{
	uint32_t member;
	const uint64_t msec = place(sector, &member);

	w.disk[member].bad[msec] = how;
	w.sick = 1;
	return msec;
}

/* Only what is lost gives an error. */
static unsigned
count_errors(void)
{
	uint64_t s;
	unsigned n = 0;

	for (s = 0; s < w.k.a.geom.sectors; s++)
		n += io(MDC_R5_READ, s, 1) != MDC_OK;
	return n;
}

static void
lost_array(uint32_t layout, uint64_t resync)
{
	struct t_spec s;

	memset(&s, 0, sizeof(s));
	s.version = MDC_V12;
	s.level = 5;
	s.layout = layout;
	s.chunk = 32;
	s.n = s.ndev = 4;
	s.devsize = 16384;
	s.data_offset = 2048;
	s.size = MAXSECS;
	s.data_size = 14336;
	s.events = 100;
	s.resync = resync;
	make(&s);
	CHECK(start(0) && w.k.a.writev == MDC_OK, "start");
	/* Away from everything else. */
	CHECK(io(MDC_R5_WRITE, w.k.a.geom.sectors - 8, 8) == MDC_OK, "write");
}

/* One sector, then two in the same place. */
static void
lost_story(uint32_t layout)
{
	const struct mdc_array *a = &w.k.a;
	const uint64_t one = 3 * 32 + 5, two = 5 * 3 * 32 + 9;
	uint64_t msec;
	uint32_t p, q;

	lost_array(layout, 0);
	msec = spoil(one, 1);
	(void)spoil(two, 1);
	(void)spoil(neighbour(two) + 2, 1);
	/* The parity can be made again. */
	mdc_parity(&a->geom, 20, &p, &q);
	w.disk[a->roles[p].member].bad[20 * 32 + 3] = 1;
	CHECK(io(MDC_R5_READ, one, 1) == MDC_E_UNREADABLE, "before it");
	resync_all();
	CHECK(mdc_unreadable(a) == 2 && a->resync == a->size, "two places: "
	    "%" PRIu32 ", %" PRIu64, mdc_unreadable(a), a->resync);
	CHECK(!mdc_insync(a) && !mdc_resyncing(a), "nothing to do");
	CHECK(count_errors() == 3, "errors");
	/* The rest of the stripe can be used, but that repairs nothing. */
	CHECK(io(MDC_R5_WRITE, neighbour(one), 1) == MDC_OK &&
	    io(MDC_R5_WRITE, neighbour(one) - 3, 8) == MDC_OK, "beside it");
	CHECK(!mdc_resyncing(a) && count_errors() == 3, "still errors");

	/* On disk the resync has not come further, and is not over. */
	idle();
	CHECK(start(0) && a->resync == msec / 8 * 8, "restart: %" PRIu64,
	    a->resync);
	CHECK(io(MDC_R5_WRITE, a->geom.sectors - 8, 8) == MDC_OK, "write");
	resync_all();
	CHECK(mdc_unreadable(a) == 2, "found again");

	/* Next to the lost one: it stays, but is looked at. */
	CHECK(io(MDC_R5_WRITE, one + 1, 1) == MDC_OK && mdc_resyncing(a),
	    "a part");
	resync_all();
	CHECK(mdc_unreadable(a) == 2 && !mdc_resyncing(a), "still there");
	CHECK(io(MDC_R5_WRITE, one, 1) == MDC_OK && mdc_resyncing(a), "it");
	resync_all();
	CHECK(mdc_unreadable(a) == 1 && !mdc_insync(a), "one is left");
	/* All of one chunk, but not of the other. */
	CHECK(io(MDC_R5_WRITE, two - 1, 8) == MDC_OK, "one of two");
	resync_all();
	CHECK(mdc_unreadable(a) == 1, "the other");
	CHECK(io(MDC_R5_WRITE, neighbour(two) - 1, 8) == MDC_OK &&
	    mdc_unreadable(a) == 0 && !mdc_insync(a), "both");
	resync_all();
	CHECK(mdc_insync(a) && count_errors() == 0, "in sync");
	idle();
	CHECK(start(0) && mdc_insync(a), "for good");
}

/* A member fails while there is lost data. */
static void
lost_degraded(uint32_t layout)
{
	const struct mdc_array *a = &w.k.a;
	const uint64_t one = 3 * 32 + 5;
	uint32_t member;
	uint64_t msec;

	lost_array(layout, 0);
	msec = spoil(one, 1);
	resync_all();
	(void)place(neighbour(one), &member);
	w.disk[member].dead = 1;
	(void)fail(member);
	CHECK(io(MDC_R5_READ, neighbour(one), 1) == MDC_E_UNREADABLE ||
	    io(MDC_R5_READ, neighbour(one), 1) == MDC_E_DIRTYDEGRADED,
	    "nobody knows this");
	/* The 8 sectors of the other member and the one that is lost. */
	CHECK(count_errors() == 9, "errors when degraded");
	CHECK(io(MDC_R5_WRITE, one, 1) == MDC_OK, "written when degraded");
	CHECK(io(MDC_R5_WRITE, neighbour(one), 1) != MDC_OK, "into nowhere");
	CHECK(count_errors() == 8, "one less");
	CHECK(!mdc_resyncing(a), "no resync");
	idle();
	CHECK(!start(0) && a->readv == MDC_E_DIRTYDEGRADED, "refused: %s",
	    mdc_strerror(a->readv));
	(void)msec;
}

/* More than can be remembered. */
static void
lost_much(uint32_t layout)
{
	const struct mdc_array *a = &w.k.a;
	const uint32_t n = MDC_MAXHOLES + 6;
	uint32_t i;

	lost_array(layout, 0);
	/* Every place of the first chunks, on the same role of each row. */
	for (i = 0; i < n; i++)
		(void)spoil((uint64_t)(i / 4) * 96 + i % 4 * 8 + 1, 1);
	resync_all();
	CHECK(mdc_unreadable(a) == MDC_MAXHOLES && mdc_resyncing(a) &&
	    a->resync == MDC_MAXHOLES * 8, "full: %" PRIu32 ", %" PRIu64,
	    mdc_unreadable(a), a->resync);
	CHECK(count_errors() == n, "errors when full");
	/* As before: a write where it waits lets it go on. */
	CHECK(io(MDC_R5_WRITE, 16 * 96, 8) == MDC_OK, "write");
	resync_all();
	CHECK(a->resync == MDC_MAXHOLES * 8 + 8, "one further: %" PRIu64,
	    a->resync);
	/* So does a place that becomes free. */
	CHECK(io(MDC_R5_WRITE, 0, 8) == MDC_OK, "write");
	resync_all();
	CHECK(mdc_unreadable(a) == MDC_MAXHOLES &&
	    a->resync == MDC_MAXHOLES * 8 + 16, "and one: %" PRIu64,
	    a->resync);
	for (i = 0; i < n; i++)
		CHECK(io(MDC_R5_WRITE, (uint64_t)(i / 4) * 96 + i % 4 * 8,
		    8) == MDC_OK, "write");
	resync_all();
	CHECK(mdc_insync(a) && count_errors() == 0, "in sync");
}

/* It cannot be read even when it has been written. */
static void
lost_for_good(uint32_t layout)
{
	const struct mdc_array *a = &w.k.a;
	const uint64_t one = 3 * 32 + 5;

	lost_array(layout, 0);
	(void)spoil(one, 2);
	resync_all();
	CHECK(io(MDC_R5_WRITE, one, 1) == MDC_OK, "a part");
	resync_all();
	CHECK(mdc_unreadable(a) == 1 && a->missing == 0, "still there");
	/* Now the parity has it, and the disk is at fault. */
	CHECK(io(MDC_R5_WRITE, one / 8 * 8, 8) == MDC_OK, "all of it");
	CHECK(mdc_unreadable(a) == 0, "known");
	CHECK(io(MDC_R5_READ, one, 1) == MDC_OK && a->missing == 1,
	    "read from the others");
}

/* The position on disk may be anything. */
static void
lost_odd(uint32_t layout)
{
	const struct mdc_array *a = &w.k.a;

	lost_array(layout, 13);
	(void)spoil(9, 1);
	(void)spoil(neighbour(9), 1);
	CHECK(io(MDC_R5_WRITE, 9, 1) == MDC_OK, "write");
	/* Stopped before the resync has come there. */
	idle();
	CHECK(start(0) && a->resync == 8, "position %" PRIu64, a->resync);
}

/* A place is written while the resync waits to look at it again. */
static void
lost_race(uint32_t layout)
{
	struct mdc_array *a = &w.k.a;
	struct request *r = &w.req[0];

	lost_array(layout, 0);
	(void)spoil(1, 1);
	(void)spoil(neighbour(1) + 16, 1);
	resync_all();
	CHECK(mdc_unreadable(a) == 2, "two");
	CHECK(io(MDC_R5_WRITE, 2, 1) == MDC_OK && mdc_resyncing(a), "a part");
	r->sector = 0;
	r->len = 8;
	begin_request(r, MDC_R5_WRITE);
	/* As the drivers do it: cut, then the resync. */
	while (r->more)
		fill_ops();
	resync_some();
	drain();
	CHECK(mdc_unreadable(a) == 1 && !mdc_resyncing(a), "one is left");
}

/* The chunk of a member that is missing stays what it was wherever it can. */
static void
lost_little(uint32_t layout, uint32_t at, uint32_t len, uint32_t bad,
    uint32_t left)
{
	const struct mdc_array *a = &w.k.a;
	const uint64_t from = 3 * 32;
	uint64_t msec;
	uint32_t member, r, i, p, wrong = 0;
	word x;

	lost_array(layout, 0);
	w.maxcut = 64;
	/* As in nearly all rows after a crash: the parity is right. */
	msec = place(from, &member);
	mdc_parity(&a->geom, 1, &p, &r);
	p = a->roles[p].member;
	for (i = 0; i < 32; i++) {
		for (x = 0, r = 0; r < w.k.nm; r++)
			if (r != p)
				x ^= w.disk[r].cur[msec + i];
		w.disk[p].cur[msec + i] = x;
	}
	(void)place(neighbour(from), &member);
	w.disk[member].dead = 1;
	(void)fail(member);
	(void)spoil(from + bad, 1);
	CHECK(io(MDC_R5_WRITE, from + at, len) == MDC_OK, "write");
	CHECK(io(MDC_R5_READ, from + at, len) == MDC_OK, "read");
	for (i = 0; i < 32; i++) {
		for (x = 0, r = 0; r < w.k.nm; r++)
			x ^= w.disk[r].cur[msec + i];
		wrong += x != 0;
	}
	CHECK(wrong == left, "%" PRIu32 " sectors of nobody", wrong);
}

static void
lost_data(void)
{
	uint32_t layout;

	for (layout = 0; layout < 6; layout++) {
		lost_story(layout);
		lost_degraded(layout);
		lost_much(layout);
		lost_for_good(layout);
		lost_odd(layout);
		lost_race(layout);
		lost_little(layout, 0, 32, 13, 8);
		lost_little(layout, 4, 8, 9, 4);
	}
}

/* One array after the other, each until it is refused. */
static void
history(unsigned long steps)
{
	volatile unsigned long n;

	fresh();
	(void)start(0);
	for (n = 0; n < steps && t_failures < 20; n++) {
		w.faults = t_rand() % 3 == 0;
		ticks = 0;
		cut = 1 + t_rand() % 3000;
		if (setjmp(died) == 0) {
			play(200 + t_rand() % 400);
			/* Or leave it as it is. */
			if (t_rand() % 2 == 0 && !w.k.a.broken)
				idle();
		}
		cut = 0;
		crash();
		if (!start(t_rand() % 8 == 0 ? 1U << t_rand() % w.k.nm : 0) &&
		    !start(0)) {
			fresh();
			(void)start(0);
		}
	}
	recover();
}

#ifdef LIBFUZZER
int	LLVMFuzzerTestOneInput(const uint8_t *, size_t);

/* The input takes the place of the random numbers. */
int
LLVMFuzzerTestOneInput(const uint8_t *p, size_t size)
{

	t_seed(1);
	t_feed(p, size);
	serial = 0;
	history(3);
	t_feed(NULL, 0);
	if (t_failures != 0)
		abort();
	return 0;
}
#else
/*
 * Tell the same story, dying one tick later each time.  The seed fixes the
 * story up to that point.
 */
static void
story(uint64_t seed)
{
	volatile unsigned long at;
	volatile int alive;
	int faults;

	for (at = 1, alive = 0; !alive && t_failures < 20;
	    at += 1 + (at > 400) * (at / 100)) {
		t_seed(seed);
		serial = 0;
		fresh();
		(void)start(0);
		faults = t_rand() % 3 != 0;
		/* Start clean or in the middle of a resync. */
		if (t_rand() % 3 == 0) {
			cut = 0;
			play(60);
			crash();
			if (!start(0))
				return;
		}
		w.faults = faults;
		ticks = 0;
		cut = at;
		if (setjmp(died) == 0) {
			play(120);
			drain();
			alive = 1;
		}
		cut = 0;
		/* Let the crash itself differ from one to the next. */
		t_seed(seed * 1000003 + at);
		crash();
		if (start(0))
			recover();
	}
}

int
main(int argc, char **argv)
{
	unsigned long i, stories = 300, steps = 20000;

	if (argc > 1)
		stories = strtoul(argv[1], NULL, 10);
	if (argc > 2)
		steps = strtoul(argv[2], NULL, 10);
	if (argc > 3 && strcmp(argv[3], "1") == 0)
		level = 1;
	for (i = 1; i <= stories && t_failures < 20; i++) {
		story(i);
		if (t_failures != 0) {
			printf("story %lu, at %lu\n", i, ticks);
			break;
		}
	}
	t_seed(1);
	if (t_failures == 0 && level == 5)
		lost_data();
	if (t_failures == 0)
		history(steps);
	printf("t_raid5, level %d: %u crashes, %u starts (%u refused, %u degraded), "
	    "%u writes, %u reads, %u resync steps (%u corrected, %u places left out, "
	    "%u waits), %u writes without parity, %u members failed, %u errors\n", level, ncrash, nstart, nrefused, ndegraded,
	    nwrites, nreads, nsyncs, nfixed, nholes, nwaits, nunfit, nfailed,
	    nerrors);
	return t_result("t_raid5");
}
#endif /* LIBFUZZER */
