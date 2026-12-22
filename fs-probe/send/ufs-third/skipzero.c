/*
 * LD_PRELOAD for makefs: a write of only zero bytes to a regular file
 * becomes a seek, so the 2 TiB image stays sparse.  Debian's makefs
 * (20190105) has no -Z and zeroes the whole image first.  The caller
 * truncates the image to its full size afterwards.
 */
#define _GNU_SOURCE
#include <dlfcn.h>
#include <string.h>
#include <sys/stat.h>
#include <unistd.h>

static const char zero[65536];

static int allzero(const char *p, size_t n)
{
	while (n > 0) {
		size_t k = n < sizeof(zero) ? n : sizeof(zero);
		if (memcmp(p, zero, k) != 0)
			return 0;
		p += k;
		n -= k;
	}
	return 1;
}

ssize_t write(int fd, const void *buf, size_t n)
{
	static ssize_t (*real)(int, const void *, size_t);
	struct stat st;

	if (real == NULL)
		real = (ssize_t (*)(int, const void *, size_t))dlsym(RTLD_NEXT, "write");
	if (n > 0 && fstat(fd, &st) == 0 && S_ISREG(st.st_mode) && allzero(buf, n) &&
	    lseek(fd, (off_t)n, SEEK_CUR) != (off_t)-1)
		return (ssize_t)n;
	return real(fd, buf, n);
}
