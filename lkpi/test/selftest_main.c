/* Host entry point for the shim unit tests. SPDX-License-Identifier: GPL-2.0-only */
#include <stdio.h>
#include <unistd.h>
#include "lkpi/os.h"

extern int lkpi_selftest(void);

int main(void)
{
	int fails;

	if (lkpi_init()) {
		fprintf(stderr, "lkpi_init failed\n");
		return 2;
	}
	fails = lkpi_selftest();
	fprintf(stderr, "%s: %d failure(s)\n", fails ? "FAILED" : "PASSED", fails);
	fflush(stderr);
	_exit(fails ? 1 : 0);	/* worker threads are still running */
}
