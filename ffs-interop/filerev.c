/* FreeBSD: filerev <file>...: st_filerev (di_modrev) */
#include <sys/stat.h>
#include <err.h>
#include <stdio.h>
int
main(int argc, char **argv)
{
	struct stat st;
	int i;

	for (i = 1; i < argc; i++) {
		if (stat(argv[i], &st))
			err(1, "%s", argv[i]);
		printf("%s%ju", i > 1 ? " " : "", (uintmax_t)st.st_filerev);
	}
	printf("\n");
	return 0;
}
