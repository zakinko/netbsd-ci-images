/* ends device size other [m]: what the block device gives at its end */
#include <sys/types.h>
#include <sys/mman.h>
#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int bad;

/* other has Q in every byte; its blocks are put into the buffers first. */
static void
spoil(const char *other)
{
	static char b[65536];
	int fd = open(other, O_RDONLY);

	if (fd == -1)
		err(1, "%s", other);
	while (read(fd, b, sizeof(b)) > 0)
		;
	close(fd);
}

static void
check(const char *what, off_t size, off_t off, size_t len, ssize_t n, int e,
    const char *b)
{
	size_t i, z = 0, q = 0;
	ssize_t want = off > size ? 0 :
	    (off_t)len > size - off ? (ssize_t)(size - off) : (ssize_t)len;

	for (i = 0; n > 0 && i < (size_t)n; i++) {
		z += b[i] == 'Z';
		q += b[i] == 'Q';
	}
	/* Beyond the end the driver may also say EINVAL, as it always did. */
	if (off > size && n == -1 && e == EINVAL)
		want = -1;
	if (n != want || (n > 0 && z != (size_t)n))
		bad++, printf("BAD ");
	else
		printf("ok  ");
	printf("%s offset end%+jd length %zu: %zd (%s), Z %zu, Q %zu\n", what,
	    (intmax_t)(off - size), len, n, n == -1 ? strerror(e) : "", z, q);
}

int
main(int argc, char **argv)
{
	static const int off[] = { -65536, -4096, -2048, -1536, -1025, -1024,
	    -513, -512, -1, 0, 1, 512, 1024, 4096 };
	static const size_t len[] = { 1, 512, 2048, 3000, 65536, 1048576 };
	static char b[1048576];
	off_t size = strtoll(argv[2], NULL, 0);
	unsigned i, j, k;
	ssize_t n;
	char *p;
	int fd;

	setvbuf(stdout, NULL, _IOLBF, 0);
	if (argc == 5)
		goto map;
	for (i = 0; i < sizeof(off) / sizeof(off[0]); i++)
		for (j = 0; j < sizeof(len) / sizeof(len[0]); j++) {
			spoil(argv[3]);
			if ((fd = open(argv[1], O_RDONLY)) == -1)
				err(1, "%s", argv[1]);
			/* the second time it is in the cache */
			for (k = 0; k < 2; k++) {
				memset(b, 'X', sizeof(b));
				n = pread(fd, b, len[j], size + off[i]);
				check(k ? "again" : "read ", size,
				    size + off[i], len[j], n, errno, b);
			}
			close(fd);
		}
	printf("%s: %d bad\n", argv[1], bad);
	return bad != 0;
map:	/* the last page through mmap */
	spoil(argv[3]);
	fd = open(argv[1], O_RDONLY);
	p = mmap(NULL, 4096, PROT_READ, MAP_SHARED, fd, size & ~4095);
	if (p == MAP_FAILED)
		printf("mmap: %s\n", strerror(errno));
	else {
		unsigned zero = 0, q = 0, other = 0;

		for (i = size & 4095; i < 4096; i++)
			p[i] == 0 ? zero++ : p[i] == 'Q' ? q++ : other++;
		printf("mmap beyond the end: 0 %u, Q %u, other %u\n", zero, q,
		    other);
	}
	return 0;
}
