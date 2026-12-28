/* ec <path> <cmd>: extattrctl(2) without file and name */
#include <sys/types.h>
#include <sys/extattr.h>
#include <errno.h>
#include <stdio.h>
#include <stdlib.h>
#include <string.h>
int
main(int argc, char **argv)
{
	int r = extattrctl(argv[1], atoi(argv[2]), NULL, 1, NULL);

	printf("R extattrctl %d %s\n", r, r ? strerror(errno) : "");
	return 0;
}
