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

/* Devices and files that are members of an array. */

#define	_FILE_OFFSET_BITS 64

#include <sys/types.h>
#include <sys/stat.h>
#if defined(__NetBSD__) || defined(__FreeBSD__)
#include <sys/ioctl.h>
#include <sys/disk.h>
#endif

#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

#include "member.h"

void *
xalloc(size_t n, size_t size)
{
	void *p = calloc(n, size);

	if (p == NULL)
		err(2, "calloc");
	return p;
}

int
readat(const struct file *f, void *buf, size_t len, uint64_t sector)
{
	uint8_t *p = buf;
	off_t off = (off_t)(sector * MDC_SECTOR);
	ssize_t n;

	while (len > 0) {
		n = pread(f->fd, p, len, off);
		if (n < 0 && errno == EINTR)
			continue;
		if (n <= 0) {
			if (n < 0)
				warn("%s: sector %" PRIu64, f->path, sector);
			else
				warnx("%s: sector %" PRIu64 ": end of file",
				    f->path, sector);
			return -1;
		}
		p += n;
		off += n;
		len -= (size_t)n;
	}
	return 0;
}

/* Returns -1 with errno set if it cannot be used. */
int
trymember(struct file *f, const char *path, int flags)
{
	struct stat st;
	off_t size = 0;
	int error;

	f->path = path;
	f->lbs = MDC_SECTOR;
	f->group = -1;
	if ((f->fd = open(path, flags)) == -1)
		return -1;
	if (fstat(f->fd, &st) == -1)
		goto fail;
	if (S_ISREG(st.st_mode))
		size = st.st_size;
	else {
#ifdef DIOCGMEDIASIZE
		unsigned int secsize;

		if (ioctl(f->fd, DIOCGMEDIASIZE, &size) == -1)
			goto fail;
		if (ioctl(f->fd, DIOCGSECTORSIZE, &secsize) == 0)
			f->lbs = secsize;
#else
		if ((size = lseek(f->fd, 0, SEEK_END)) == -1)
			goto fail;
#endif
	}
	f->size = (uint64_t)size / MDC_SECTOR;
	return 0;
fail:
	error = errno;
	close(f->fd);
	errno = error;
	return -1;
}

void
openmember(struct file *f, const char *path, int flags)
{

	if (trymember(f, path, flags) == -1)
		err(2, "%s", path);
}

/* Find the superblock, and read what hangs on it. */
void
probe(const struct file *f, struct mdc_member *m)
{
	struct mdc_sb sb;
	uint8_t *raw = xalloc(1, MDC_SBSIZE), *p;
	enum mdc_error e;
	uint64_t sector;
	int v, found = 0;

	m->raw = xalloc(1, MDC_SBSIZE);
	m->devsize = f->size;
	m->why = MDC_E_MAGIC;
	for (v = 0; v < MDC_NVERSIONS; v++) {
		e = mdc_sb_position((enum mdc_version)v, f->size, &sector);
		if (e == MDC_OK && readat(f, raw, MDC_SBSIZE, sector) == -1)
			e = MDC_E_MAGIC;
		if (e == MDC_OK)
			e = mdc_sb_decode(raw, (enum mdc_version)v, f->size,
			    f->lbs, MDC_ORDER_LE | MDC_ORDER_BE, &sb);
		else
			memset(&sb, 0, sizeof(sb));
		if (e == MDC_OK && found) {
			warnx("%s: has superblocks of versions %s and %s",
			    f->path, mdc_strversion(m->sb.version),
			    mdc_strversion(sb.version));
			if (!mdc_sb_newer(&sb, &m->sb))
				continue;
		}
		/* A good one wins; of the bad, one that looks like any. */
		if (e == MDC_OK || (!found && m->why == MDC_E_MAGIC)) {
			memcpy(m->raw, raw, MDC_SBSIZE);
			m->sb = sb;
			m->why = e;
		}
		if (e == MDC_OK)
			found = 1;
	}
	free(raw);
	if (!found)
		return;

	if ((m->sb.features & MDC_F_BITMAP) && m->sb.bitmap_off != 0) {
		sector = m->sb.sector + (uint64_t)(int64_t)m->sb.bitmap_off;
		if (sector < f->size) {
			p = xalloc(1, MDC_SECTOR);
			if (readat(f, p, MDC_SECTOR, sector) == 0)
				m->bitmap = p;
			else
				free(p);
		}
	}
	if (m->sb.features & MDC_F_BADBLOCKS) {
		sector = m->sb.sector + (uint64_t)(int64_t)m->sb.bb_off;
		p = xalloc(m->sb.bb_secs, MDC_SECTOR);
		if (readat(f, p, m->sb.bb_secs * MDC_SECTOR, sector) == 0)
			m->badlog = p;
		else
			free(p);
	}
}
