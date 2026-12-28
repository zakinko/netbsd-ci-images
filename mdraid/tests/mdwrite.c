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

/* The write-intent bitmap and the bad block log: the specification section 5. */

/*
 * Write to an array through the core, and die in the middle on request, so
 * that Linux can be asked what it makes of the result.  For tests only: it
 * overwrites the array with noise.
 *
 * usage: mdwrite [-cd] [-f member] [-k writes] [-n batches] [-r sectors]
 *	    [-s seed] model member ...
 *
 * model gets what the array must contain afterwards, model.new the same with
 * the writes that were not acknowledged; a sector may be as in either.  With
 * -k the machine "dies" after so many writes to members: of those under way
 * some are done, some in part and some not at all.  -c leaves the array
 * clean at the end, otherwise it stays as the last write left it.  -f makes
 * all writes to that member fail half way through.  -d writes to a RAID5 that
 * lacks a member.  -r does so much of the resync of a RAID5 after the writes.
 */

#include <err.h>
#include <fcntl.h>
#include <limits.h>
#include <time.h>
#include <unistd.h>

#include "t_lib.h"
#include "../tools/member.h"

#define	MAXFILES	32U
#define	BATCH		4U
#define	MAXWRITE	256U		/* sectors */
#define	MAXOPS		4U
#define	OPLEN		64U		/* sectors */

/* One write to a member. */
struct io {
	uint32_t	member;
	uint64_t	sector;
	uint32_t	nsect;
	const uint8_t	*buf;
};

/* One operation of md_raid5.c. */
struct op {
	struct mdc_r5op		r5;
	int			used;
};

static struct file files[MAXFILES];
static struct mdc_member members[MAXFILES];
static struct mdc_role roles[MDC_MAXDEV];
static struct mdc_array a;
static struct io ios[4096];
static unsigned nios, ndone;
static unsigned long budget = ULONG_MAX;
static uint8_t *old, *new;
static const char *model;
static int sick = -1;
static struct op ops[MAXOPS];
static struct mdc_r5queue queue;

static void
save(const char *suffix, const uint8_t *p)
{
	char path[1024];
	FILE *fp;

	snprintf(path, sizeof(path), "%s%s", model, suffix);
	if ((fp = fopen(path, "wb")) == NULL ||
	    fwrite(p, MDC_SECTOR, (size_t)a.geom.sectors, fp) !=
	    a.geom.sectors || fclose(fp) == EOF)
		err(2, "%s", path);
}

static void __attribute__((__noreturn__))
finish(const char *how)
{
	unsigned i;

	for (i = 0; i < a.nmembers; i++)
		if (fsync(files[i].fd) == -1)
			err(2, "%s", files[i].path);
	save("", old);
	save(".new", new);
	printf("%s after %u writes, events %" PRIu64 "\n", how, ndone,
	    a.events);
	exit(0);
}

static void
add(uint32_t member, uint64_t sector, uint32_t nsect, const uint8_t *buf)
{

	if (nios == sizeof(ios) / sizeof(ios[0]))
		errx(2, "too many writes at once");
	ios[nios].member = member;
	ios[nios].sector = sector;
	ios[nios].nsect = nsect;
	ios[nios++].buf = buf;
}

static void
put(const struct io *io, uint32_t nsect)
{
	const size_t len = (size_t)nsect * MDC_SECTOR;

	if (pwrite(files[io->member].fd, io->buf, len,
	    (off_t)(io->sector * MDC_SECTOR)) != (ssize_t)len)
		err(2, "%s: write", files[io->member].path);
}

/* Do all that has been added, in any order.  Returns members that failed. */
static uint32_t
flush(void)
{
	uint32_t failed = 0;
	unsigned i, j;
	struct io t;

	for (i = nios; i > 1; i--) {
		j = t_rand() % i;
		t = ios[i - 1];
		ios[i - 1] = ios[j];
		ios[j] = t;
	}
	if (nios > budget) {
		/* These are done, of the rest some may be as well. */
		for (i = 0; i < nios; i++) {
			if (sick == (int)ios[i].member)
				continue;
			if (i < budget || t_rand() % 3 == 0)
				put(&ios[i], ios[i].nsect);
			else if (t_rand() % 2 == 0)
				put(&ios[i], t_rand() % ios[i].nsect);
		}
		ndone += (unsigned)budget;
		finish("dead");
	}
	for (i = 0; i < nios; i++) {
		if (sick == (int)ios[i].member)
			failed |= 1U << ios[i].member;
		else
			put(&ios[i], ios[i].nsect);
	}
	budget -= nios;
	ndone += nios;
	nios = 0;
	return failed;
}

/* Tell the superblocks. */
static void
update(enum mdc_event ev, uint64_t arg)
{
	enum mdc_error e;
	uint64_t sec;
	uint32_t i, n, failed;

	e = mdc_update_begin(&a, ev, arg, (uint64_t)time(NULL));
	if (e != MDC_OK)
		errx(1, "update: %s", mdc_strerror(e));
	if (a.rounds == 0)
		return;
	do {
		for (i = 0; i < a.nmembers; i++)
			if (mdc_update_fill(&a, i, &sec, &n))
				add(i, sec, n, members[i].raw);
		failed = flush();
		for (i = 0; i < a.nmembers; i++)
			if ((failed >> i & 1) && (e = mdc_update_failed(&a,
			    i)) != MDC_OK)
				errx(1, "update: %s", mdc_strerror(e));
	} while (mdc_update_done(&a));
}

/* The I/O that an operation has asked for. */
static void
transfer(struct op *op)
{
	struct mdc_r5role *role;
	uint32_t r, i, failed;
	uint64_t sec;

	for (r = 0; r < a.geom.n; r++) {
		role = &op->r5.roles[r];
		if (role->todo == MDC_R5_NOTHING)
			continue;
		if (mdc_role_map(&a, r, op->r5.msec, op->r5.len, &i, &sec) !=
		    MDC_OK)
			errx(2, "role map");
		if (role->todo == MDC_R5_PUT)
			add(i, sec, op->r5.len, role->buf);
		else if (readat(&files[i], role->buf,
		    (size_t)op->r5.len * MDC_SECTOR, sec) == -1)
			errx(1, "cannot read");
	}
	failed = flush();
	for (r = 0; r < a.geom.n; r++) {
		role = &op->r5.roles[r];
		i = a.roles[r].member;
		if (role->todo == MDC_R5_PUT && (failed >> i & 1))
			role->failed = 1;
	}
}

/* Start what may start, and do one step of one of the operations. */
static void
step(void)
{
	struct op *op;

	while (mdc_raid5_next(&queue) != NULL)
		continue;
	do
		op = &ops[t_rand() % MAXOPS];
	while (!op->used || !op->r5.running);
	switch (mdc_raid5_step(&a, &op->r5)) {
	case MDC_R5_IO:
		transfer(op);
		break;
	case MDC_R5_FAIL:
		update(MDC_EV_FAIL, a.roles[op->r5.bad].member);
		break;
	default:
		if (op->r5.error != MDC_OK)
			errx(1, "write: %s", mdc_strerror(op->r5.error));
		(void)mdc_raid5_leave(&a, &queue, &op->r5);
		op->used = 0;
		break;
	}
}

static struct op *
freeop(void)
{
	unsigned i;

	for (i = 0; i < MAXOPS; i++)
		if (!ops[i].used)
			return &ops[i];
	return NULL;
}

static void
finishops(void)
{

	while (queue.first != NULL)
		step();
}

static void
parity(enum mdc_r5kind kind, uint64_t from, uint64_t to, uint8_t *data)
{
	struct mdc_r5req rq;
	struct op *op;

	if (mdc_raid5_request(&a, &rq, kind, from, to - from, data) != MDC_OK)
		errx(2, "request");
	for (;;) {
		while ((op = freeop()) == NULL)
			step();
		if (!mdc_raid5_cut(&a, &rq, OPLEN, &op->r5))
			return;
		op->used = 1;
		mdc_raid5_enter(&queue, &op->r5);
	}
}

/* Correct the parity in so many sectors of each member. */
static void
resync(uint64_t todo)
{
	struct op *op = &ops[0];

	if (a.resync == MDC_INSYNC)
		return;
	while (todo > 0 && mdc_raid5_resync(&a, OPLEN, &op->r5)) {
		op->used = 1;
		mdc_raid5_enter(&queue, &op->r5);
		finishops();
		todo -= op->r5.len < todo ? op->r5.len : todo;
	}
	update(MDC_EV_RESYNC, todo > 0 ? a.size : mdc_resync_reached(&a));
}

static void
opsinit(void)
{
	unsigned i;
	uint32_t r;

	for (i = 0; i < MAXOPS; i++) {
		ops[i].r5.roles = t_alloc(a.geom.n, sizeof(*ops[i].r5.roles));
		for (r = 0; r < a.geom.n; r++)
			ops[i].r5.roles[r].buf = t_alloc(OPLEN, MDC_SECTOR);
	}
}

/* Write to all copies at once. */
static void
copies(uint64_t from, uint64_t to)
{
	uint64_t s, sec, len;
	uint32_t c, i, role;

	for (c = 0; c < mdc_ncopies(&a.geom); c++)
		for (s = from; s < to; s += len) {
			if (mdc_map(&a.geom, s, c, &role, &sec, &len) !=
			    MDC_OK)
				errx(2, "map");
			if (len > to - s)
				len = to - s;
			i = a.roles[role].member;
			if (i == MDC_NOMEMBER ||
			    members[i].state != MDC_M_ACTIVE)
				continue;
			add(i, members[i].sb.data_offset + sec,
			    (uint32_t)len, new + s * MDC_SECTOR);
		}
}

static void
writes(void)
{
	uint64_t s, sec, len, from[BATCH], to[BATCH];
	uint32_t failed;
	unsigned n, j, k, nw = 1 + t_rand() % BATCH;

	update(MDC_EV_DIRTY, 0);
	for (n = 0; n < nw; n++) {
		s = t_rand() % a.geom.sectors;
		len = 1 + t_rand() % MAXWRITE;
		if (len > a.geom.sectors - s)
			len = a.geom.sectors - s;
		from[n] = s;
		to[n] = s + len;
		for (j = 0; j < n; j++)
			if (from[n] < to[j] && from[j] < to[n])
				break;
		if (j < n) {
			nw = n;
			break;
		}
		for (sec = s * MDC_SECTOR; sec < (s + len) * MDC_SECTOR; sec++)
			new[sec] = (uint8_t)t_rand();
	}
	for (n = 0; n < nw; n++)
		if (a.geom.level == 5)
			parity(MDC_R5_WRITE, from[n], to[n],
			    new + from[n] * MDC_SECTOR);
		else
			copies(from[n], to[n]);
	finishops();
	failed = flush();
	for (k = 0; k < a.nmembers; k++)
		if ((failed >> k & 1) && members[k].state == MDC_M_ACTIVE)
			update(MDC_EV_FAIL, k);
	for (n = 0; n < nw; n++)
		memcpy(old + from[n] * MDC_SECTOR, new + from[n] * MDC_SECTOR,
		    (size_t)(to[n] - from[n]) * MDC_SECTOR);
}

static void
contents(void)
{
	uint64_t s, sec, len;
	uint32_t i;
	enum mdc_error e;

	if (a.geom.level == 5) {
		parity(MDC_R5_READ, 0, a.geom.sectors, old);
		finishops();
		return;
	}
	for (s = 0; s < a.geom.sectors; s += len)
		if ((e = mdc_read_map(&a, s, a.geom.sectors - s, &i, &sec,
		    &len)) != MDC_OK || readat(&files[i],
		    old + s * MDC_SECTOR, (size_t)len * MDC_SECTOR, sec) == -1)
			errx(1, "cannot read: %s", mdc_strerror(e));
}

int
main(int argc, char **argv)
{
	unsigned long n, nbatch = 40;
	uint64_t todo = 0;
	enum mdc_error e;
	int ch, clean = 0, degraded = 0, fail = -1, j;

	while ((ch = getopt(argc, argv, "cdf:k:n:r:s:")) != -1)
		switch (ch) {
		case 'c':
			clean = 1;
			break;
		case 'd':
			degraded = 1;
			break;
		case 'f':
			fail = atoi(optarg);
			break;
		case 'k':
			budget = strtoul(optarg, NULL, 10);
			break;
		case 'n':
			nbatch = strtoul(optarg, NULL, 10);
			break;
		case 'r':
			todo = strtoul(optarg, NULL, 10);
			break;
		case 's':
			for (n = strtoul(optarg, NULL, 10); n > 0; n--)
				(void)t_rand();
			break;
		default:
			return 2;
		}
	argc -= optind;
	argv += optind;
	if (argc < 2 || argc - 1 > (int)MAXFILES)
		return 2;
	model = argv[0];
	for (j = 1; j < argc; j++) {
		openmember(&files[j - 1], argv[j], O_RDWR);
		probe(&files[j - 1], &members[j - 1]);
	}
	e = mdc_assemble(&a, members, (unsigned)argc - 1, roles, MDC_MAXDEV);
	if (degraded)
		mdc_allow_degraded(&a);
	if (e != MDC_OK || a.writev != MDC_OK)
		errx(1, "cannot be written: %s", mdc_strerror(a.writev));
	if (a.geom.level == 5)
		opsinit();
	else if (a.geom.level == 4 || a.geom.level == 6)
		errx(1, "cannot write to this level");

	old = t_alloc((size_t)a.geom.sectors, MDC_SECTOR);
	new = t_alloc((size_t)a.geom.sectors, MDC_SECTOR);
	contents();
	memcpy(new, old, (size_t)a.geom.sectors * MDC_SECTOR);

	for (n = 0; n < nbatch; n++) {
		if (n == nbatch / 2)
			sick = fail;
		writes();
		if (t_rand() % 6 == 0)
			update(MDC_EV_CLEAN, 0);
	}
	if (todo != 0)
		resync(todo);
	if (clean)
		update(MDC_EV_CLEAN, 0);
	finish(clean ? "clean" : "stopped");
}
