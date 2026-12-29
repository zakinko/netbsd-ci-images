/* fds file: write to it and call fsync_range() with FDISKSYNC */
#include <err.h>
#include <fcntl.h>
#include <unistd.h>

int
main(int argc, char **argv)
{
	int fd;

	if (argc != 2 || (fd = open(argv[1], O_RDWR | O_CREAT, 0644)) == -1 ||
	    write(fd, "x", 1) != 1)
		err(2, "open or write");
	if (fsync_range(fd, FFILESYNC | FDISKSYNC, 0, 0) == -1)
		err(1, "fsync_range");
	return 0;
}
