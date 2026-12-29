/*
 * lt load <dev> <procs>: random reads of 512 bytes to 8 KB, for good
 * lt sync <dev> <n>: n times DIOCCACHESYNC, with the results
 */
#include <sys/types.h>
#include <sys/dkio.h>
#include <sys/ioctl.h>
#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <unistd.h>

static int done, eagain, other;

static void
onalarm(int sig)
{
	char b[128];
	int n;

	n = snprintf(b, sizeof(b), "R sync STUCK in call %d, before it %d "
	    "EAGAIN, %d other errors\n", done + 1, eagain, other);
	write(1, b, (size_t)n);
}

int
main(int argc, char **argv)
{
	static char buf[16384] __aligned(4096);
	int fd, i, n, one = 1;

	if (argc != 4)
		errx(1, "usage");
	if ((fd = open(argv[2], O_RDWR)) == -1)
		err(1, "%s", argv[2]);
	n = atoi(argv[3]);
	if (strcmp(argv[1], "load") == 0) {
		for (i = 1; i < n; i++)
			if (fork() == 0)
				break;
		srandom((unsigned)getpid());
		for (;;) {
			size_t len = 512, off = 0;

			if (random() % 4 == 0) {
				len = 4096;
				off = 2048;
			}
			if (pread(fd, buf + off, len,
			    (off_t)(random() % 8192) * 4096) == -1)
				err(1, "pread");
		}
	}
	signal(SIGALRM, onalarm);
	for (; done < n; done++) {
		alarm(30);
		if (ioctl(fd, DIOCCACHESYNC, &one) == -1) {
			if (errno == EAGAIN)
				eagain++;
			else
				other++;
		}
	}
	printf("R sync %d calls, %d EAGAIN, %d other errors\n", done, eagain,
	    other);
	return 0;
}
