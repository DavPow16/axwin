/*
 * Host test of the whole wireless stack on software radios.
 *
 * mac80211_hwsim creates two radios (wlan0, wlan1); hwsim_ap.c makes wlan1
 * a beaconing AP; scantest brings wlan0 up and scans through nl80211.
 * Passes when the AP is found and everything is freed after lkpi_exit().
 * SPDX-License-Identifier: GPL-2.0-only
 */
#include <stdio.h>
#include <stdlib.h>
#include <unistd.h>
#include "lkpi/os.h"

extern int lkpi_test_live_allocs;
extern int lkpi_test_track;
extern void lkpi_test_dump_leaks(void);
extern int scantest_rounds, scantest_pause_ms, scantest_finished, scantest_last_nbss;
extern int hwsim_ap_ready;

int main(void)
{
	int before, leaked, i, ok;

	scantest_rounds = 2;
	scantest_pause_ms = 300;
	before = lkpi_test_live_allocs;
	lkpi_test_track = 1;
	if (lkpi_init()) {
		fprintf(stderr, "hwsim: lkpi_init failed\n");
		return 2;
	}
	for (i = 0; i < 600 && !__atomic_load_n(&scantest_finished, __ATOMIC_RELAXED); i++)
		usleep(100000);
	lkpi_exit();
	usleep(200000);
	leaked = lkpi_test_live_allocs - before;
	if (leaked)
		lkpi_test_dump_leaks();
	ok = hwsim_ap_ready == 1 && scantest_finished && scantest_last_nbss >= 1 && !leaked;
	fprintf(stderr, "hwsim: AP %s, scan %s (%d BSS), %d allocation(s) not freed: %s\n",
		hwsim_ap_ready == 1 ? "up" : "FAILED",
		scantest_finished ? "finished" : "TIMED OUT", scantest_last_nbss, leaked,
		ok ? "PASS" : "FAIL");
	fflush(stderr);
	_exit(ok ? 0 : 1);
}
