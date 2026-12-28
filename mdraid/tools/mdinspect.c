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
 * mdinspect: show what the members of a Linux MD array say, whether they can
 * be assembled, and copy out the contents.  Members are only ever opened for
 * reading.
 */

#define	_FILE_OFFSET_BITS 64

#include <ctype.h>
#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <getopt.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>

#include "member.h"

#define	COPYBUF		(128U * MDC_SECTOR)

static int rflag, vflag;

static void __attribute__((__noreturn__))
usage(void)
{

	fprintf(stderr,
	    "usage: mdinspect [-v] member ...\n"
	    "       mdinspect --read [-n sectors] [-o sector] member ...\n");
	exit(2);
}

static uint64_t
number(const char *s)
{
	char *end;
	uintmax_t v;

	errno = 0;
	v = strtoumax(s, &end, 0);
	if (errno != 0 || end == s || *end != '\0' || *s == '-' ||
	    v > MDC_MAXSECTORS)
		errx(2, "%s: bad number", s);
	return v;
}

static const char *
levelname(int32_t level)
{
	static char buf[24];

	if (level == -1)
		return "linear";
	snprintf(buf, sizeof(buf), "raid%" PRId32, level);
	return buf;
}

static void
printtime(const char *what, uint64_t t)
{
	const time_t tt = (time_t)(t & (((uint64_t)1 << 40) - 1));
	const struct tm *tm = gmtime(&tt);
	char buf[40];

	if (tm == NULL ||
	    strftime(buf, sizeof(buf), "%Y-%m-%d %H:%M:%S UTC", tm) == 0)
		snprintf(buf, sizeof(buf), "%" PRIu64, t);
	printf("\t%-14s %s\n", what, buf);
}

static void
printuuid(const char *what, const uint8_t *u)
{
	unsigned i;

	printf("\t%-14s ", what);
	for (i = 0; i < 16; i++)
		printf("%s%02x", i != 0 && i % 4 == 0 ? ":" : "", u[i]);
	printf("\n");
}

static void
printposition(uint64_t pos)
{

	if (pos == MDC_INSYNC)
		printf("in sync\n");
	else
		printf("not in sync from %" PRIu64 "\n", pos);
}

static void
printbadlog(const struct mdc_member *m)
{
	uint64_t s, n;
	unsigned i;

	if (m->badlog == NULL) {
		printf("\t%-14s cannot be read\n", "bad blocks");
		return;
	}
	for (i = 0; mdc_badlog_entry(m->badlog, &m->sb, i, &s, &n); i++)
		printf("\t%-14s %" PRIu64 " + %" PRIu64 "\n", "bad blocks",
		    s, n);
}

static void
printmember(const struct file *f, const struct mdc_member *m)
{
	const struct mdc_sb *sb = &m->sb;
	struct mdc_bitmap bm;
	enum mdc_error e;
	const uint8_t *p;

	printf("%s: %" PRIu64 " sectors", f->path, f->size);
	if (m->why != MDC_OK) {
		printf(", %s", mdc_strerror(m->why));
		if (m->why != MDC_E_MAGIC && m->why != MDC_E_SMALL)
			printf(" (version %s)", mdc_strversion(sb->version));
		printf("\n");
		return;
	}
	printf(", version %s at %" PRIu64 "\n", mdc_strversion(sb->version),
	    sb->sector);
	printuuid("array", sb->uuid);
	if (sb->version != MDC_V090) {
		printuuid("member", sb->dev_uuid);
		printf("\t%-14s ", "name");
		for (p = sb->name; *p != '\0'; p++)
			putchar(isprint(*p) ? *p : '?');
		printf("\n");
	}
	printf("\t%-14s %s, layout 0x%" PRIx32 ", chunk %" PRIu32
	    ", %" PRIu32 " roles\n", "level", levelname(sb->level), sb->layout,
	    sb->chunk, sb->nroles);
	printf("\t%-14s ", "role");
	if (sb->role == MDC_ROLE_SPARE)
		printf("spare");
	else if (sb->role == MDC_ROLE_FAILED)
		printf("failed");
	else if (sb->role == MDC_ROLE_JOURNAL)
		printf("journal");
	else
		printf("%" PRIu32, sb->role);
	printf(", member number %" PRIu32 "\n", sb->number);
	printf("\t%-14s %" PRIu64 " + %" PRIu64 ", used %" PRIu64 "\n", "data",
	    sb->data_offset, sb->data_size, sb->size);
	printf("\t%-14s %" PRIu64 ", ", "events", sb->events);
	printposition(sb->resync);
	printf("\t%-14s 0x%" PRIx32 "\n", "features", sb->features);
	if (sb->features & MDC_F_RECOVERY)
		printf("\t%-14s up to %" PRIu64 "\n", "rebuilt", sb->recovery);
	if (vflag) {
		printtime("created", sb->ctime);
		printtime("updated", sb->utime);
		printf("\t%-14s 0x%08" PRIx32 "\n", "checksum", sb->checksum);
		if (sb->lbs != 0)
			printf("\t%-14s %" PRIu32 " bytes\n", "block size",
			    sb->lbs);
		if (sb->flags & MDC_DF_WRITEMOSTLY)
			printf("\t%-14s write-mostly\n", "flags");
	}
	if (m->bitmap != NULL) {
		e = mdc_bitmap_decode(m->bitmap, sb, &bm);
		printf("\t%-14s ", "bitmap");
		if (e == MDC_OK)
			printf("chunk %" PRIu32 ", events %" PRIu64
			    ", cleared %" PRIu64 "\n", bm.chunk, bm.events,
			    bm.events_cleared);
		else
			printf("%s\n", mdc_strerror(e));
	}
	if (sb->features & MDC_F_BADBLOCKS)
		printbadlog(m);
}

static const char *
statename(const struct mdc_member *m)
{

	switch (m->state) {
	case MDC_M_ACTIVE:
		return "in sync";
	case MDC_M_RECOVERING:
		return "being rebuilt";
	case MDC_M_SPARE:
		return "spare";
	case MDC_M_FAILED:
		return "failed";
	default:
		return mdc_strerror(m->refused);
	}
}

static void
printarray(const struct mdc_array *a, const struct file *const *files)
{
	static const char *const bitmap[] = {
		"none", "not usable", "out of date", "current"
	};
	const struct mdc_member *m;
	unsigned i;

	printf("array:\n");
	for (i = 0; i < a->nmembers; i++) {
		m = &a->members[i];
		printf("\t%-14s %s", files[i]->path, statename(m));
		if (m->state == MDC_M_ACTIVE || m->state == MDC_M_RECOVERING)
			printf(", role %" PRIu32, m->role);
		if (m->lag)
			printf(", missed the last update");
		printf("\n");
	}
	if (a->readv == MDC_OK) {
		printf("\t%-14s %" PRIu64 " sectors\n", "size",
		    a->geom.sectors);
		printf("\t%-14s %" PRIu32 " of %" PRIu32 "\n", "missing",
		    a->missing, a->geom.n);
		printf("\t%-14s ", "state");
		printposition(a->resync);
		printf("\t%-14s %s\n", "bitmap", bitmap[a->bitmap]);
	}
	printf("\t%-14s %s\n", "reading",
	    a->readv == MDC_OK ? "possible" : mdc_strerror(a->readv));
	printf("\t%-14s %s\n", "writing",
	    a->writev == MDC_OK ? "possible" : mdc_strerror(a->writev));
}

/* Work out from the rest of the row what no single member can supply. */
static int
rebuild(const struct mdc_array *a, const struct file *const *files,
    uint64_t start, uint64_t *lenp, uint8_t *out)
{
	static uint8_t **buf, *have, *mem;
	const uint32_t n = a->geom.n;
	/* A lot of members get less each. */
	const uint32_t max = n > 64 ? 8 : COPYBUF / MDC_SECTOR;
	uint64_t row, msec, sec;
	uint32_t role, r, i;
	enum mdc_error e;

	if (buf == NULL) {
		buf = xalloc(n, sizeof(*buf));
		have = xalloc(n, 1);
		mem = xalloc(n, max * MDC_SECTOR);
		for (r = 0; r < n; r++)
			buf[r] = mem + (size_t)r * max * MDC_SECTOR;
	}
	if (*lenp > max)
		*lenp = max;
	e = mdc_row_map(a, start, *lenp, &role, &row, &msec, lenp);
	for (r = 0; r < n && e == MDC_OK; r++)
		have[r] = r != role && mdc_role_map(a, r, msec, *lenp, &i,
		    &sec) == MDC_OK && readat(files[i], buf[r],
		    (size_t)*lenp * MDC_SECTOR, sec) == 0;
	if (e == MDC_OK)
		e = mdc_rebuild(&a->geom, row, buf, have,
		    (size_t)*lenp * MDC_SECTOR);
	if (e != MDC_OK) {
		warnx("array sector %" PRIu64 ": %s", start, mdc_strerror(e));
		return -1;
	}
	memcpy(out, buf[role], (size_t)*lenp * MDC_SECTOR);
	return 0;
}

static int
copyout(const struct mdc_array *a, const struct file *const *files,
    uint64_t start, uint64_t count)
{
	uint8_t *buf;
	uint64_t sec, len, end;
	uint32_t i;
	enum mdc_error e;

	if (start > a->geom.sectors)
		start = a->geom.sectors;
	end = count > a->geom.sectors - start ? a->geom.sectors :
	    start + count;
	buf = xalloc(1, COPYBUF);
	while (start < end) {
		len = end - start;
		if (len > COPYBUF / MDC_SECTOR)
			len = COPYBUF / MDC_SECTOR;
		e = mdc_read_map(a, start, len, &i, &sec, &len);
		if (e == MDC_E_UNREADABLE && a->geom.level >= 4 &&
		    a->geom.level <= 6) {
			if (rebuild(a, files, start, &len, buf) == -1) {
				free(buf);
				return 1;
			}
		} else if (e != MDC_OK) {
			warnx("array sector %" PRIu64 ": %s", start,
			    mdc_strerror(e));
			free(buf);
			return 1;
		} else if (readat(files[i], buf, (size_t)len * MDC_SECTOR,
		    sec) == -1) {
			free(buf);
			return 1;
		}
		if (fwrite(buf, MDC_SECTOR, (size_t)len, stdout) != len)
			err(2, "stdout");
		start += len;
	}
	free(buf);
	if (fflush(stdout) == EOF)
		err(2, "stdout");
	return 0;
}

int
main(int argc, char **argv)
{
	static const struct option opts[] = {
		{ "read", no_argument, NULL, 'r' },
		{ NULL, 0, NULL, 0 }
	};
	struct file *files;
	const struct file **gfiles;
	struct mdc_member *all, *members;
	struct mdc_role *roles;
	struct mdc_array *a;
	struct mdc_identity id;
	uint64_t start = 0, count = UINT64_MAX;
	int ch, i, j, n, group = 0, rv = 0;

	while ((ch = getopt_long(argc, argv, "n:o:v", opts, NULL)) != -1)
		switch (ch) {
		case 'n':
			count = number(optarg);
			break;
		case 'o':
			start = number(optarg);
			break;
		case 'r':
			rflag = 1;
			break;
		case 'v':
			vflag = 1;
			break;
		default:
			usage();
		}
	argc -= optind;
	argv += optind;
	if (argc == 0)
		usage();

	files = xalloc((size_t)argc, sizeof(*files));
	gfiles = xalloc((size_t)argc, sizeof(*gfiles));
	all = xalloc((size_t)argc, sizeof(*all));
	members = xalloc((size_t)argc, sizeof(*members));
	roles = xalloc(MDC_MAXDEV, sizeof(*roles));
	a = xalloc(1, sizeof(*a));

	for (i = 0; i < argc; i++) {
		openmember(&files[i], argv[i], O_RDONLY);
		probe(&files[i], &all[i]);
		if (!rflag)
			printmember(&files[i], &all[i]);
		if (all[i].why != MDC_OK) {
			if (rflag)
				warnx("%s: %s", argv[i],
				    mdc_strerror(all[i].why));
			rv = 1;
			continue;
		}
		mdc_identify(all[i].raw, &all[i].sb, &id);
		for (j = 0; j < i; j++)
			if (files[j].group != -1 && mdc_same_array(all[j].raw,
			    &all[j].sb, &id))
				break;
		files[i].group = j < i ? files[j].group : group++;
	}
	if (rflag && group != 1)
		errx(1, "need the members of one array, have %d", group);

	for (j = 0; j < group; j++) {
		for (n = 0, i = 0; i < argc; i++)
			if (files[i].group == j) {
				members[n] = all[i];
				gfiles[n++] = &files[i];
			}
		if (mdc_assemble(a, members, (unsigned)n, roles,
		    MDC_MAXDEV) != MDC_OK)
			rv = 1;
		if (!rflag)
			printarray(a, gfiles);
		else if (a->readv != MDC_OK)
			errx(1, "%s", mdc_strerror(a->readv));
		else
			rv = copyout(a, gfiles, start, count);
	}
	return rv;
}
