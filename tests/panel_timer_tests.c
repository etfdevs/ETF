/*
===========================================================================

Wolfenstein: Enemy Territory GPL Source Code
Copyright (C) 1999-2010 id Software LLC, a ZeniMax Media company.

Enemy Territory Fortress
Copyright (C) 2000-2006 Quake III Fortress (Q3F) Development Team / Splash Damage Ltd.
Copyright (C) 2005-2026 Enemy Territory Fortress Development Team

This file is part of Enemy Territory Fortress (ETF).

ETF is free software: you can redistribute it and/or modify
it under the terms of the GNU General Public License as published by
the Free Software Foundation, either version 3 of the License, or
(at your option) any later version.

ETF is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with ETF. If not, see <http://www.gnu.org/licenses/>.

In addition, the Wolfenstein: Enemy Territory GPL Source Code is also subject to certain additional terms. You should
have received a copy of these additional terms immediately following the terms and conditions of the GNU General Public
License which accompanied the ETF Source Code.  If not, please request a copy in writing from id Software at the address
below.

If you have questions concerning this license or the applicable additional terms, you may contact in writing id Software
LLC, c/o ZeniMax Media Inc., Suite 120, Rockville, Maryland 20850 USA.

===========================================================================
*/

// Standalone checks for panel_timer countdown math and display formatting.

#include "../code/api/et/q_shared.h"
#include "../code/game/bg_public.h"
#include "../code/game/bg_q3f_util.h"

#include <stdio.h>
#include <string.h>

static int failures;

#define CHECK( cond )                                                                                                  \
	do {                                                                                                               \
		if ( !( cond ) ) {                                                                                             \
			printf( "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond );                                                   \
			failures++;                                                                                                \
		}                                                                                                              \
	} while ( 0 )

static void CheckFormat( int msec, const char *expected ) {
	char buffer[16];

	Q3F_FormatPanelTimerCountdown( msec, buffer, sizeof( buffer ) );
	if ( strcmp( buffer, expected ) != 0 ) {
		printf( "FAIL format %d: got '%s', expected '%s'\n", msec, buffer, expected );
		failures++;
	}
}

int main( void ) {
	// Full duration is shown first; each second remains displayed until it has
	// completely elapsed, and 00 only appears after the timer expires.
	CHECK( Q3F_PanelTimerRemainingMsec( 30.0f, 10000.0f, 10000 ) == 30000 );
	CHECK( Q3F_PanelTimerRemainingMsec( 30.0f, 10000.0f, 9999 ) == 30000 );
	CHECK( Q3F_PanelTimerRemainingMsec( 30.0f, 10000.0f, 10001 ) == 29999 );
	CHECK( Q3F_PanelTimerRemainingMsec( 30.0f, 10000.0f, 39999 ) == 1 );
	CHECK( Q3F_PanelTimerRemainingMsec( 30.0f, 10000.0f, 40000 ) == 0 );
	CHECK( Q3F_PanelTimerRemainingMsec( 30.0f, 10000.0f, 50000 ) == 0 );

	CheckFormat( 30000, ":30" );
	CheckFormat( 29999, ":30" );
	CheckFormat( 29000, ":29" );
	CheckFormat( 1000, ":01" );
	CheckFormat( 1, ":01" );
	CheckFormat( 0, ":00" );
	CheckFormat( -500, ":00" );
	CheckFormat( 59000, ":59" );
	CheckFormat( 60000, "01:00" );
	CheckFormat( 59999, "01:00" );
	CheckFormat( 59001, "01:00" );
	CheckFormat( 90000, "01:30" );
	CheckFormat( 3600000, "60:00" );
	CheckFormat( 2147483647, "35791:24" );

	if ( failures ) {
		printf( "%d panel_timer check(s) failed\n", failures );
		return 1;
	}
	printf( "panel_timer countdown checks passed\n" );
	return 0;
}
