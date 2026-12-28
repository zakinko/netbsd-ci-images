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
 * mdassemble: find the members of Linux MD arrays and give them to dm.
 *
 *	mdassemble [-dw] [-c name [-u uuid]] [device ...]
 *
 * Without -c it says what it has found, and prints the table for each array.
 * With -c it makes /dev/mapper/name.  -w asks for an array that can be
 * written, -d also if it is a RAID4, 5 or 6 without all its members.
 */

#include <sys/param.h>
#include <sys/sysctl.h>

#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <inttypes.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>
#include <util.h>

#include "member.h"

#define	DMSETUP	"/sbin/dmsetup"
#define	MAXDEV	32		/* of the target */

struct candidate {
	struct file		file;
	struct mdc_member	member;
	char			*path;
};

static struct candidate *cand;
static size_t ncand;
static const char *mode = "ro";

static void __dead
usage(void)
{

	fprintf(stderr, "usage: %s [-dw] [-c name [-u uuid]] [device ...]\n",
	    getprogname());
	exit(2);
}

/* Two names for one disk, or for a disk and a partition that ends with it? */
static struct candidate *
twin(const struct mdc_member *m)
{
	size_t i;

	for (i = 0; i < ncand; i++)
		if (memcmp(cand[i].member.raw, m->raw, MDC_SBSIZE) == 0)
			return &cand[i];
	return NULL;
}

/* Take a device if it is a member.  "asked" if the user has named it. */
static void
consider(const char *path, int asked)
{
	struct candidate c, *old;

	memset(&c, 0, sizeof(c));
	if (trymember(&c.file, path, O_RDONLY) == -1) {
		if (asked)
			err(1, "%s", path);
		if (errno == EBUSY)
			warnx("%s: in use", path);
		return;
	}
	probe(&c.file, &c.member);
	close(c.file.fd);
	if (c.member.why != MDC_OK) {
		if (asked)
			errx(1, "%s: %s", path, mdc_strerror(c.member.why));
		free(c.member.raw);
		return;
	}
	c.path = estrdup(path);
	old = twin(&c.member);
	if (old != NULL) {
		/* The smaller one is what the array was made on. */
		if (c.file.size < old->file.size)
			*old = c;
		return;
	}
	ereallocarr(&cand, ncand + 1, sizeof(*cand));
	cand[ncand++] = c;
}

static void
considerdisk(const char *name)
{
	char path[MAXPATHLEN];
	int p;

	if (strncmp(name, "dk", 2) == 0) {
		snprintf(path, sizeof(path), "/dev/%s", name);
		consider(path, 0);
		return;
	}
	/* These have no partitions, or are not disks. */
	if (strncmp(name, "dm", 2) == 0 || strncmp(name, "cd", 2) == 0 ||
	    strncmp(name, "fd", 2) == 0)
		return;
	for (p = 0; p < getmaxpartitions(); p++) {
		snprintf(path, sizeof(path), "/dev/%s%c", name, 'a' + p);
		consider(path, 0);
	}
}

static void
considerall(void)
{
	char *names, *p, *name;
	size_t len;

	if ((names = asysctlbyname("hw.disknames", &len)) == NULL)
		err(1, "hw.disknames");
	for (p = names; (name = strsep(&p, " ")) != NULL;)
		if (*name != '\0')
			considerdisk(name);
	free(names);
}

static void
struuid(char *buf, const uint8_t *u)
{
	size_t i;

	for (i = 0; i < 16; i++)
		buf += sprintf(buf, "%s%02x", i != 0 && i % 4 == 0 ? ":" : "",
		    u[i]);
}

/*
 * The array that this one belongs to: the line for dm, or NULL if it cannot be
 * used.  Members that are out of date are named too, so that nobody else takes
 * them while the array is in use.
 */
static char *
table(size_t first, const char *uuid)
{
	struct mdc_member members[MAXDEV];
	struct mdc_role *roles = xalloc(MDC_MAXDEV, sizeof(*roles));
	struct mdc_array a;
	struct mdc_identity id;
	uint64_t size;
	uint32_t lbs = 1;
	char *line, *more;
	size_t i, n = 0;

	mdc_identify(cand[first].member.raw, &cand[first].member.sb, &id);
	line = estrdup("");
	for (i = first; i < ncand; i++) {
		if (cand[i].file.group != -1 || !mdc_same_array(
		    cand[i].member.raw, &cand[i].member.sb, &id))
			continue;
		cand[i].file.group = 0;
		if (n == MAXDEV) {
			warnx("%s: more than %d members", uuid, MAXDEV);
			free(line);
			return NULL;
		}
		members[n++] = cand[i].member;
		easprintf(&more, "%s %s", line, cand[i].path);
		free(line);
		line = more;
		lbs = MAX(lbs, cand[i].file.lbs / MDC_SECTOR);
	}
	if (mdc_assemble(&a, members, (unsigned)n, roles, MDC_MAXDEV) !=
	    MDC_OK) {
		printf("# %s: %s:%s\n", uuid, mdc_strerror(a.readv), line);
		free(line);
		return NULL;
	}
	printf("# %s \"%s\": level %d, %u of %u members%s%s\n", uuid,
	    cand[first].member.sb.name, a.geom.level, a.geom.n - a.missing,
	    a.geom.n, a.writev != MDC_OK ? ", read-only: " : "",
	    a.writev != MDC_OK ? mdc_strerror(a.writev) : "");
	lbs = MAX(lbs, a.lbs / MDC_SECTOR);
	size = a.geom.sectors - a.geom.sectors % lbs;
	easprintf(&more, "0 %" PRIu64 " mdraid %s %s%s", size, uuid, mode,
	    line);
	free(line);
	free(roles);
	return more;
}

/*
 * dm does not say when a table could not be loaded, so look whether it is
 * there.
 */
static void
create(const char *name, const char *line)
{
	char *cmd, buf[256];
	FILE *fp;
	int there = 0;

	if (strspn(name, "abcdefghijklmnopqrstuvwxyzABCDEFGHIJKLMNOPQRSTUVWXYZ"
	    "0123456789._+-") != strlen(name) || *name == '-' || *name == '\0')
		errx(1, "%s: not a name for dm", name);
	easprintf(&cmd, DMSETUP " create %s", name);
	if ((fp = popen(cmd, "w")) == NULL)
		err(1, "%s", cmd);
	fprintf(fp, "%s\n", line);
	if (pclose(fp) != 0)
		errx(1, "%s: failed", cmd);
	free(cmd);
	easprintf(&cmd, DMSETUP " status %s", name);
	if ((fp = popen(cmd, "r")) == NULL)
		err(1, "%s", cmd);
	while (fgets(buf, sizeof(buf), fp) != NULL)
		if (strstr(buf, " mdraid ") != NULL) {
			fputs(buf, stdout);
			there = 1;
		}
	pclose(fp);
	free(cmd);
	if (there)
		return;
	easprintf(&cmd, DMSETUP " remove %s", name);
	(void)system(cmd);
	errx(1, "%s: the kernel has refused it, see its messages", name);
}

int
main(int argc, char **argv)
{
	const char *name = NULL, *want = NULL;
	char uuid[40], *line, *found = NULL;
	size_t i;
	int ch;

	setprogname(argv[0]);
	while ((ch = getopt(argc, argv, "c:du:w")) != -1)
		switch (ch) {
		case 'c':
			name = optarg;
			break;
		case 'd':
			mode = "rw-degraded";
			break;
		case 'u':
			want = optarg;
			break;
		case 'w':
			if (strcmp(mode, "ro") == 0)
				mode = "rw";
			break;
		default:
			usage();
		}
	argc -= optind;
	argv += optind;
	if (argc == 0)
		considerall();
	for (; argc > 0; argc--, argv++)
		consider(*argv, 1);

	for (i = 0; i < ncand; i++) {
		if (cand[i].file.group != -1)
			continue;
		struuid(uuid, cand[i].member.sb.uuid);
		if ((line = table(i, uuid)) == NULL)
			continue;
		if (name == NULL)
			printf("%s\n", line);
		if (want != NULL && strcasecmp(want, uuid) != 0)
			continue;
		if (found != NULL && name != NULL)
			errx(1, "more than one array, use -u");
		found = line;
	}
	if (found == NULL)
		errx(1, "no array%s", ncand == 0 ? "" : " that can be used");
	if (name != NULL)
		create(name, found);
	return 0;
}
