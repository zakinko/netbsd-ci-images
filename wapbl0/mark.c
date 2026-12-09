/*
 * mark img        set FS_DOWAPBL in the superblock of a UFS2 image of
 *                 the host's byte order, with fs_journal_version and
 *                 fs_journal_location 0 (no journal recorded)
 * mark img show   print fs_flags and the journal fields
 */
#include <sys/param.h>
#include <stdio.h>
#include <string.h>
#include <fcntl.h>
#include <unistd.h>
#include <ufs/ufs/dinode.h>
#include <ufs/ffs/fs.h>

static union { struct fs fs; char b[SBLOCKSIZE]; } u;

int
main(int argc, char **argv)
{
	int fd, show = argc > 2 && strcmp(argv[2], "show") == 0;

	if (argc < 2)
		return 2;
	if ((fd = open(argv[1], show ? O_RDONLY : O_RDWR)) < 0 ||
	    pread(fd, u.b, SBLOCKSIZE, SBLOCK_UFS2) != SBLOCKSIZE ||
	    u.fs.fs_magic != FS_UFS2_MAGIC) {
		fprintf(stderr, "%s: not a UFS2 of this byte order\n", argv[1]);
		return 1;
	}
	if (!show) {
		u.fs.fs_flags |= FS_DOWAPBL;
		u.fs.fs_journal_version = 0;
		u.fs.fs_journal_location = 0;
		if (pwrite(fd, u.b, SBLOCKSIZE, SBLOCK_UFS2) != SBLOCKSIZE)
			return 1;
	}
	printf("%s: flags=%#x journal_version=%d journal_location=%d"
	    " journallocs=%ju,%ju,%ju,%ju\n", argv[1], u.fs.fs_flags,
	    u.fs.fs_journal_version, u.fs.fs_journal_location,
	    (uintmax_t)u.fs.fs_journallocs[0], (uintmax_t)u.fs.fs_journallocs[1],
	    (uintmax_t)u.fs.fs_journallocs[2], (uintmax_t)u.fs.fs_journallocs[3]);
	return 0;
}
