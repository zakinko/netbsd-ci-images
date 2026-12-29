/*
 * lt load <dev> <procs>: random reads of 512 bytes to 8 KB, for good
 * lt sync <dev> <n>: n times DIOCCACHESYNC, with the results
 * lt lat <dev> <procs> <secs>: procs processes read 512 bytes at a time, and
 *	how long each DIOCCACHESYNC takes meanwhile; the readers stop after
 *	secs + 60, so that a call that lasts as long as the load is seen
 * lt mix <dev> <readers> <syncers> <secs>: readers and writers next to syncers;
 *	the longest read and sync, and whether reads go on after the last sync
 */
#include <sys/types.h>
#include <sys/dkio.h>
#include <sys/ioctl.h>
#include <sys/mman.h>
#include <sys/wait.h>
#include <err.h>
#include <errno.h>
#include <fcntl.h>
#include <signal.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
#include <time.h>
#include <unistd.h>

static int done, eagain, other;

static void
onalarm(int sig __unused)
{
	char b[128];
	int n;

	n = snprintf(b, sizeof(b), "R sync STUCK in call %d, before it %d "
	    "EAGAIN, %d other errors\n", done + 1, eagain, other);
	write(1, b, (size_t)n);
}

static pid_t kid[1000];
static int nkid;
static volatile sig_atomic_t stopped;

static double
now(void)
{
	struct timespec t;

	clock_gettime(CLOCK_MONOTONIC, &t);
	return (double)t.tv_sec + (double)t.tv_nsec / 1e9;
}

static int
cmp(const void *a, const void *b)
{
	const double *x = a, *y = b;

	return (*x > *y) - (*x < *y);
}

static void
onlate(int sig __unused)
{
	int i;

	if (stopped++ == 0) {
		write(1, "R lat the readers are stopped\n", 30);
		for (i = 0; i < nkid; i++)
			kill(kid[i], SIGKILL);
		alarm(60);
	} else
		write(1, "R lat STUCK with no load for 60 s\n", 34);
}

static void
lat(int fd, int procs, unsigned secs)
{
	static char buf[4096] __aligned(4096);
	static double l[1000000];
	volatile uint64_t *cnt;
	double t0, t, sum = 0;
	uint64_t r0, r1;
	int again = 0, bad = 0, i, n = 0, one = 1;

	cnt = mmap(NULL, 1000 * sizeof(*cnt), PROT_READ | PROT_WRITE, MAP_ANON | MAP_SHARED,
	    -1, 0);
	if (cnt == MAP_FAILED)
		err(1, "mmap");
	for (i = 0; i < procs; i++)
		switch (kid[nkid] = fork()) {
		case -1:
			err(1, "fork %d", i);
		case 0:
			srandom((unsigned)getpid());
			for (;;) {
				if (pread(fd, buf, 512,
				    (off_t)(random() % 8192) * 4096) != 512)
					err(1, "pread");
				cnt[i]++;
			}
		default:
			nkid++;
		}
	sleep(5);
	signal(SIGALRM, onlate);
	alarm(secs + 60);
	for (r0 = 0, i = 0; i < procs; i++)
		r0 += cnt[i];
	t0 = now();
	while (n < 1000000 && now() - t0 < secs && !stopped) {
		t = now();
		if (ioctl(fd, DIOCCACHESYNC, &one) == -1) {
			if (errno == EAGAIN)
				again++;
			else
				bad++;
		}
		l[n] = now() - t;
		sum += l[n++];
	}
	t = now() - t0;
	for (r1 = 0, i = 0; i < procs; i++)
		r1 += cnt[i];
	r0 = r1 - r0;
	alarm(0);
	for (i = 0; i < nkid; i++)
		kill(kid[i], SIGKILL);
	while (wait(NULL) != -1)
		continue;
	qsort(l, (size_t)n, sizeof(l[0]), cmp);
	printf("R lat %d readers, %.0f reads/s, %d syncs, %d EAGAIN, %d other "
	    "errors; ms: mean %.2f p50 %.2f p90 %.2f p99 %.2f max %.2f%s\n",
	    procs, (double)r0 / t, n, again, bad, sum / n * 1e3, l[n / 2] * 1e3,
	    l[n * 9 / 10] * 1e3, l[n * 99 / 100] * 1e3, l[n - 1] * 1e3,
	    stopped ? ", the last only when the readers were stopped" : "");
}

struct cnt {
	uint64_t n, err;
	double max, since;
};

static void
work(int fd, struct cnt *c, int sync)
{
	static char buf[8192] __aligned(4096);
	size_t len;
	off_t off;
	double t;
	int bad, one = 1;

	srandom((unsigned)getpid());
	for (;;) {
		c->since = now();
		if (sync)
			bad = ioctl(fd, DIOCCACHESYNC, &one) == -1;
		else {
			len = random() % 4 == 0 ? 4096 : 512;
			off = (off_t)(random() % 8192) * 4096;
			if (random() % 8 == 0)
				bad = pwrite(fd, buf, len, off) == -1;
			else
				bad = pread(fd, buf, len, off) == -1;
		}
		t = now() - c->since;
		if (t > c->max)
			c->max = t;
		c->n++;
		c->err += (uint64_t)bad;
	}
}

static void
total(const volatile struct cnt *c, int n, const char *what)
{
	double max = 0, t;
	uint64_t sum = 0, err = 0;
	int i;

	for (i = 0; i < n; i++) {
		t = c[i].since ? now() - c[i].since : 0;
		if (c[i].max > t)
			t = c[i].max;
		if (t > max)
			max = t;
		sum += c[i].n;
		err += c[i].err;
	}
	printf("R mix %s: %llu, %llu errors, longest %.1f ms\n", what,
	    (unsigned long long)sum, (unsigned long long)err, max * 1e3);
	fflush(stdout);
}

static void
mix(int fd, int nr, int ns, unsigned secs)
{
	struct cnt *c;
	uint64_t r0 = 0;
	int i, quiet = 0;

	c = mmap(NULL, 1 << 20, PROT_READ | PROT_WRITE, MAP_ANON | MAP_SHARED,
	    -1, 0);
	if (c == MAP_FAILED)
		err(1, "mmap");
	for (i = 0; i < nr + ns; i++)
		switch (kid[i] = fork()) {
		case -1:
			err(1, "fork %d", i);
		case 0:
			if (i >= nr)
				sleep(3);
			work(fd, &c[i], i >= nr);
		}
	sleep(secs);
	total(c, nr, "reads and writes");
	total(c + nr, ns, "syncs");
	for (i = nr; i < nr + ns; i++)
		kill(kid[i], SIGKILL);
	sleep(2);
	for (i = 0; i < nr; i++)
		r0 += c[i].n;
	sleep(5);
	for (i = 0; i < nr; i++) {
		r0 -= c[i].n;
		quiet += now() - c[i].since > 5;
	}
	printf("R mix after the syncs: %llu in 5 s, %d of %d stand still\n",
	    (unsigned long long)-r0, quiet, nr);
	fflush(stdout);
	for (i = 0; i < nr; i++)
		kill(kid[i], SIGKILL);
	signal(SIGALRM, onlate);
	stopped = 1;
	alarm(60);
	while (wait(NULL) != -1 || errno == EINTR)
		continue;
	printf("R mix all gone\n");
}

int
main(int argc, char **argv)
{
	static char buf[16384] __aligned(4096);
	int fd, i, n, one = 1;

	if (argc < 4 || argc > 6)
		errx(1, "usage");
	if ((fd = open(argv[2], O_RDWR)) == -1)
		err(1, "%s", argv[2]);
	n = atoi(argv[3]);
	if (strcmp(argv[1], "lat") == 0 && argc == 5) {
		lat(fd, n, (unsigned)atoi(argv[4]));
		return 0;
	}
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
	if (strcmp(argv[1], "mix") == 0 && argc == 6) {
		mix(fd, n, atoi(argv[4]), (unsigned)atoi(argv[5]));
		return 0;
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
