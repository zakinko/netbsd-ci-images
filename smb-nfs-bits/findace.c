/*
 * Scan a file (a raw block, or a whole vdev) for ZFS FUID ACE headers of
 * an everyone@ ACE (z_type 0, z_flags ACE_EVERYONE 0x4000, host byte
 * order) whose mask carries the base bits 0x00120081, and print the
 * stored mask.
 */
#include <sys/types.h>
#include <sys/mman.h>
#include <sys/stat.h>
#include <fcntl.h>
#include <stdint.h>
#include <stdio.h>
#include <string.h>

int
main(int argc, char **argv)
{
	const unsigned char *b;
	struct stat st;
	size_t n, i;
	uint16_t t, f;
	uint32_t m;
	int fd;

	if (argc < 2 || (fd = open(argv[1], O_RDONLY)) < 0 ||
	    fstat(fd, &st) != 0)
		return (2);
	n = st.st_size;
	if (n == 0)
		return (0);
	b = mmap(NULL, n, PROT_READ, MAP_PRIVATE, fd, 0);
	if (b == MAP_FAILED)
		return (2);
	for (i = 0; i + 8 <= n; i += 4) {
		memcpy(&t, b + i, 2);
		memcpy(&f, b + i + 2, 2);
		memcpy(&m, b + i + 4, 4);
		if (t == 0 && f == 0x4000 && (m & 0x001fffff) == 0x00120081)
			printf("ondisk %s +0x%zx: everyone@ allow mask 0x%08x\n",
			    argc > 2 ? argv[2] : argv[1], i, m);
	}
	return (0);
}
