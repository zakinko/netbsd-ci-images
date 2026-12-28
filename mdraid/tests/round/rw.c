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
 * Write to a disk so that every sector says by which write it got there, and
 * read that back.  Used by round.py, which knows from the numbers alone what
 * each write was, whether or not it ended.
 *
 *	rw write device seed threads writes [milliseconds [noflush]]
 *	rw fill device seed
 *	rw put device seed sector
 *	rw read device [sector ...]
 *
 * The device is divided between the threads.  Each writes one after the other
 * and now and then flushes; it stops at the first error.  In the end there is
 * another flush, unless told not to.  The output is, for each, how many writes
 * and how many flushes have ended well, and the error.
 *
 * put writes 8 sectors.  The 8 sectors at each of the numbers after read are
 * lost: reading them has to fail.
 */

#define	_FILE_OFFSET_BITS 64
#ifdef __linux__
#define	_GNU_SOURCE
#endif

#include <sys/types.h>
#include <sys/ioctl.h>
#if defined(__FreeBSD__) || defined(__NetBSD__)
#include <sys/disk.h>
#endif
#ifdef __NetBSD__
#include <sys/dkio.h>
#endif

#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <pthread.h>
#include <stdint.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#define	SECTOR		512
#define	MAXSECS		128		/* in one write */
#define	MAXTHREADS	16
#define	FLUSH		8		/* writes between two flushes */
#define	READSIZE	(1 << 20)

struct job {
	pthread_t	thread;
	uint64_t	tag;		/* of the first write */
	uint64_t	first, size;	/* sectors */
	unsigned	writes, done, flushed;
	int		error;
};

static int fd;
static useconds_t pause_us;

/* The same in round.py. */
static uint64_t
next(uint64_t *x)
{
	uint64_t z;

	z = *x += 0x9e3779b97f4a7c15ULL;
	z = (z ^ z >> 30) * 0xbf58476d1ce4e5b9ULL;
	z = (z ^ z >> 27) * 0x94d049bb133111ebULL;
	return z ^ z >> 31;
}

static void *
buffer(size_t len)
{
	void *p;

	if (posix_memalign(&p, 4096, len) != 0)
		errx(2, "no memory");
	return p;
}

static void
pattern(uint8_t *p, uint64_t tag, uint64_t sector, unsigned n)
{
	uint64_t *w = (uint64_t *)(void *)p;
	unsigned i, j;

	for (i = 0; i < n; i++)
		for (j = 0; j < SECTOR / 16; j++) {
			*w++ = tag;
			*w++ = sector + i;
		}
}

static int
flush(void)
{
#ifdef __FreeBSD__
	return ioctl(fd, DIOCGFLUSH);
#elif defined(__NetBSD__)
	static _Thread_local char p[SECTOR * 8]
	    __attribute__((__aligned__(4096)));
	int force = 1;

	/* It counts only if the disks still answer when it is over. */
	if (ioctl(fd, DIOCCACHESYNC, &force) == -1)
		return -1;
	return pread(fd, p, sizeof(p), 0) == (ssize_t)sizeof(p) ? 0 : -1;
#else
	return fsync(fd);
#endif
}

static void *
work(void *arg)
{
	struct job *j = arg;
	uint8_t *p = buffer(MAXSECS * SECTOR);
	uint64_t x = j->tag, off;
	unsigned i, n;
	ssize_t r;

	for (i = 0; i < j->writes; i++) {
		n = 8 * (unsigned)(1 + next(&x) % (MAXSECS / 8));
		off = j->first + 8 * (next(&x) % ((j->size - n) / 8 + 1));
		pattern(p, j->tag + i, off, n);
		r = pwrite(fd, p, (size_t)n * SECTOR, (off_t)(off * SECTOR));
		if (r != (ssize_t)n * SECTOR) {
			j->error = r == -1 ? errno : EIO;
			break;
		}
		j->done++;
		if (j->done % FLUSH == 0) {
			if (flush() == -1) {
				j->error = errno;
				break;
			}
			j->flushed++;
		}
		if (pause_us != 0)
			usleep(pause_us);
	}
	free(p);
	return NULL;
}

/*
 * Read all but what is lost, which gets the tag of nobody, and see that the
 * latter cannot be read.
 */
static void
readsome(uint8_t *p, uint64_t s, size_t len, char *lost[])
{
	uint64_t i, *w;
	ssize_t r;
	size_t n;
	unsigned k;
	char **l;

	for (; len > 0; p += n, s += n / SECTOR, len -= n) {
		n = 8 * SECTOR;
		r = pread(fd, p, n, (off_t)(s * SECTOR));
		for (l = lost; *l != NULL && strtoull(*l, NULL, 0) != s; l++)
			continue;
		if (*l == NULL && r != (ssize_t)n)
			err(1, "read, sector %" PRIu64, s);
		if (*l == NULL)
			continue;
		if (r != -1 || errno != EIO)
			errx(1, "sector %" PRIu64 " can be read", s);
		w = (uint64_t *)(void *)p;
		for (i = 0; i < 8; i++)
			for (k = 0; k < SECTOR / 16; k++) {
				*w++ = UINT64_MAX;
				*w++ = s + i;
			}
	}
}

/* Is some of this lost? */
static int
islost(uint64_t s, size_t len, char *lost[])
{
	uint64_t x;

	for (; *lost != NULL; lost++) {
		x = strtoull(*lost, NULL, 0);
		if (x >= s && x < s + len / SECTOR)
			return 1;
	}
	return 0;
}

static void
readall(uint64_t size, char *lost[])
{
	uint8_t *p = buffer(READSIZE);
	uint64_t s, i, *w, tag = 0, start = 0;
	size_t len;
	unsigned k;

	for (s = 0; s < size; s += READSIZE / SECTOR) {
		len = READSIZE;
		if (len > (size - s) * SECTOR)
			len = (size_t)(size - s) * SECTOR;
		if (islost(s, len, lost))
			readsome(p, s, len, lost);
		else if (pread(fd, p, len, (off_t)(s * SECTOR)) !=
		    (ssize_t)len)
			err(1, "read, sector %" PRIu64, s);
		for (i = 0; i < len / SECTOR; i++) {
			w = (uint64_t *)(void *)(p + i * SECTOR);
			for (k = 0; k < SECTOR / 16; k++)
				if (w[2 * k] != w[0] || w[2 * k + 1] != s + i)
					errx(1, "sector %" PRIu64
					    " is not ours", s + i);
			if (s + i != 0 && w[0] == tag)
				continue;
			if (s + i != 0)
				printf("%" PRIu64 " %" PRIx64 "\n",
				    s + i - start, tag);
			start = s + i;
			tag = w[0];
		}
	}
	printf("%" PRIu64 " %" PRIx64 "\n", size - start, tag);
	free(p);
}

int
main(int argc, char *argv[])
{
	struct job job[MAXTHREADS];
	uint64_t seed, size, s;
	unsigned nt, i, n;
	uint8_t *p;
	off_t end;
	int flags = 0;

	if (argc < 3)
		errx(2, "usage: rw write|fill|put|read device ...");
#ifdef O_DIRECT
	flags |= O_DIRECT;
#endif
	fd = open(argv[2], flags | (*argv[1] == 'r' ? O_RDONLY : O_RDWR));
	if (fd == -1)
		err(2, "%s", argv[2]);
#if defined(__FreeBSD__) || defined(__NetBSD__)
	if (ioctl(fd, DIOCGMEDIASIZE, &end) == -1)
		err(2, "%s", argv[2]);
#else
	end = lseek(fd, 0, SEEK_END);
#endif
	size = (uint64_t)end / SECTOR;
	if (*argv[1] == 'r') {
		readall(size, argv + 3);
		return 0;
	}
	if (argc < 4)
		errx(2, "no seed");
	seed = strtoull(argv[3], NULL, 0) << 32;
	if (*argv[1] == 'f') {
		p = buffer(READSIZE);
		for (s = 0; s < size; s += n) {
			n = READSIZE / SECTOR;
			if (n > size - s)
				n = (unsigned)(size - s);
			pattern(p, seed, s, n);
			if (pwrite(fd, p, (size_t)n * SECTOR,
			    (off_t)(s * SECTOR)) != (ssize_t)n * SECTOR)
				err(1, "write");
		}
		if (flush() == -1)
			err(1, "flush");
		printf("%" PRIu64 "\n", size);
		return 0;
	}
	if (*argv[1] == 'p') {
		if (argc < 5)
			errx(2, "usage: rw put device seed sector");
		s = strtoull(argv[4], NULL, 0);
		p = buffer(8 * SECTOR);
		pattern(p, seed, s, 8);
		if (pwrite(fd, p, 8 * SECTOR, (off_t)(s * SECTOR)) !=
		    8 * SECTOR)
			err(1, "write, sector %" PRIu64, s);
		if (flush() == -1)
			err(1, "flush");
		return 0;
	}
	if (argc < 6)
		errx(2, "usage: rw write device seed threads writes [ms [noflush]]");
	nt = (unsigned)atoi(argv[4]);
	if (nt == 0 || nt > MAXTHREADS)
		errx(2, "threads");
	if (argc > 6)
		pause_us = (useconds_t)atoi(argv[6]) * 1000;
	memset(job, 0, sizeof(job));
	for (i = 0; i < nt; i++) {
		job[i].tag = seed | (uint64_t)i << 24;
		job[i].size = size / nt / 8 * 8;
		job[i].first = job[i].size * i;
		job[i].writes = (unsigned)atoi(argv[5]);
		if (pthread_create(&job[i].thread, NULL, work, &job[i]) != 0)
			errx(2, "pthread_create");
	}
	for (i = 0; i < nt; i++) {
		pthread_join(job[i].thread, NULL);
		printf("%u %u %d\n", job[i].done, job[i].flushed,
		    job[i].error);
	}
	if (argc <= 7 && flush() == -1)
		printf("flush %d\n", errno);
	if (close(fd) == -1)
		printf("close %d\n", errno);
	return 0;
}
