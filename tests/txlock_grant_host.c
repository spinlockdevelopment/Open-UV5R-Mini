/* Fork-only: the open app's TX grant (radio/txlock.c TXLOCK_Grant) against the TX lock modes. Run:
 *   gcc -std=c11 -Wall -Wextra -Werror -Isrc -o build/txlock_grant_host tests/txlock_grant_host.c src/radio/txlock.c && build/txlock_grant_host
 * and the app list build (no transmit without a grant, whatever the mode):
 *   the same line with -DLAUNCHER=1
 */
#include <stdio.h>
#include "radio/txlock.h"

static int fails;

static void check(const char *what, uint32_t f, bool low, bool narrow, bool want_ok)
{
	const char *why = TXLOCK_Check(f, low, narrow);
	if ((why == 0) != want_ok) {
		printf("FAIL %s: %s\n", what, why ? why : "allowed");
		fails++;
	} else
		printf("ok   %s\n", what);
}

int main(void)
{
	TXLOCK_Set(TXL_HAM, REGION_US);
	check("HAM, no grant: MURS 1 refused", 15182000u, true, true, false);
	check(LAUNCHER ? "app list, HAM, no grant: 146.52 refused" : "HAM, no grant: 146.52 allowed", 14652000u, false, false, !LAUNCHER);
	TXLOCK_Set(TXL_UNLOCKED, REGION_US);
	check(LAUNCHER ? "app list, UNLOCKED, no grant: 147.615 refused" : "UNLOCKED, no grant: 147.615 allowed", 14761500u, false, false, !LAUNCHER);
	TXLOCK_Set(TXL_HAM, REGION_US);

	TXLOCK_Grant(TXG_LOCAL);
	check("LOCAL: MURS 1 narrow low", 15182000u, true, true, true);
	check("LOCAL: MURS 3 narrow low", 15194000u, true, true, true);
	check("LOCAL: MURS 2 wide refused", 15188000u, true, false, false);
	check("LOCAL: MURS 1 high refused", 15182000u, false, true, false);
	check("LOCAL: MURS 4 (154.570) not ours", 15457000u, true, true, false);
	check("LOCAL: GMRS 4 wide high", 46263750u, false, false, true);
	check("LOCAL: FRS 7 narrow low", 46271250u, true, true, true);
	check("LOCAL: FRS 8 high refused", 46756250u, false, true, false);
	check("LOCAL: FRS 9 narrow low", 46758750u, true, true, true);
	check("LOCAL: Ln FIRE refused", 15916500u, true, true, false);
	check("LOCAL: Ga FIRE refused", 15140000u, true, true, false);
	check(LAUNCHER ? "app list, LOCAL: 146.52 (not a local channel) refused" : "LOCAL: 146.52 left to the mode (HAM)", 14652000u, false, false, !LAUNCHER);

	TXLOCK_Set(TXL_LOCKED, REGION_US);
	check("LOCKED + LOCAL: MURS 1 still the grant's", 15182000u, true, true, true);
	check("LOCKED + LOCAL: 146.52 locked", 14652000u, false, false, false);

	TXLOCK_Grant(TXG_ANY);
	check("LOCKED + ANY: 147.615", 14761500u, false, false, true);

	TXLOCK_Grant(TXG_NONE);
	check("LOCKED, grant gone: MURS 1 refused", 15182000u, true, true, false);
	check("LOCKED, grant gone: 147.615 refused", 14761500u, false, false, false);

	printf(fails ? "FAIL: %d\n" : "all ok\n", fails);
	return fails != 0;
}
