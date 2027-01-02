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

// Standalone pmove weapon/reload simulation tests.
//
// These tests drive the real bg_pmove.c and the real Q3F weapon/class table
// through Pmove(), with a flat-floor trace, and assert on playerState fields
// and the predictable event stream.  No engine or game module is required.

#include "../code/api/et/q_shared.h"
#include "../code/game/bg_public.h"
#include "../code/game/bg_q3f_playerclass.h"
#include "../code/game/bg_q3f_util.h"
#include "../code/game/bg_q3f_weapon.h"
#include "../code/include/animations.h"

#include <stdio.h>
#include <string.h>

extern int g_test_now;
extern int g_fire_event_count;
extern int g_fire_event_times[256];
extern int g_fire_event_count_times;

static pmove_t		 pm;
static playerState_t ps;
static usercmd_t	 cmd;
static int			 failures;
static float		 testWaterTop = -100000.0f;

#define CHECK( cond )                                                                                                  \
	do {                                                                                                               \
		if ( !( cond ) ) {                                                                                             \
			printf( "FAIL %s:%d: %s\n", __FILE__, __LINE__, #cond );                                                   \
			failures++;                                                                                                \
		}                                                                                                              \
	} while ( 0 )

static void Test_Trace( trace_t *results, const vec3_t start, const vec3_t mins, const vec3_t maxs, const vec3_t end,
						int passEntityNum, int contentMask ) {
	( void )mins;
	( void )maxs;
	( void )passEntityNum;
	( void )contentMask;

	memset( results, 0, sizeof( *results ) );
	results->fraction	  = 1.0f;
	results->entityNum	  = ENTITYNUM_NONE;
	results->surfaceFlags = 0;
	results->contents	  = 0;
	VectorCopy( end, results->endpos );

	// Flat floor at z = 0.  PM_GroundTrace expects an immediate hit when the
	// player is standing on it (fraction must be ~0).
	if ( start[2] <= 0.0f && end[2] < start[2] ) {
		results->fraction  = 0.0f;
		results->endpos[0] = start[0];
		results->endpos[1] = start[1];
		results->endpos[2] = start[2];
		VectorSet( results->plane.normal, 0.0f, 0.0f, 1.0f );
		results->plane.dist = start[2];
	}
}

static int Test_PointContents( const vec3_t point, int passEntityNum ) {
	( void )passEntityNum;

	if ( point[2] <= testWaterTop ) {
		return CONTENTS_WATER;
	}
	return 0;
}

static void ResetPlayer( int weapon, int playerClass ) {
	bg_q3f_weapon_t *wp;
	int				 i;

	memset( &ps, 0, sizeof( ps ) );
	memset( &pm, 0, sizeof( pm ) );
	memset( &cmd, 0, sizeof( cmd ) );
	memset( g_fire_event_times, 0, sizeof( g_fire_event_times ) );

	g_test_now				 = 0;
	g_fire_event_count		 = 0;
	g_fire_event_count_times = 0;
	testWaterTop			 = -100000.0f;

	ps.pm_type					  = PM_NORMAL;
	ps.clientNum				  = 0;
	ps.persistant[PERS_TEAM]	  = Q3F_TEAM_RED;
	ps.persistant[PERS_CURRCLASS] = playerClass;
	ps.stats[STAT_HEALTH]		  = 100;
	ps.stats[STAT_WEAPONS]		  = ( 1 << WP_AXE ) | ( 1 << WP_SHOTGUN ) | ( 1 << WP_NAILGUN );
	ps.weapon					  = weapon;
	ps.weaponstate				  = WEAPON_READY;
	ps.speed					  = 320;
	ps.origin[0]				  = 0;
	ps.origin[1]				  = 0;
	ps.origin[2]				  = 0;
	ps.velocity[0]				  = 0;
	ps.velocity[1]				  = 0;
	ps.velocity[2]				  = 0;
	ps.commandTime				  = 0;
	ps.ammo[AMMO_NAILS]			  = 200;
	ps.ammo[AMMO_SHELLS]		  = 50;
	ps.ammo[AMMO_ROCKETS]		  = 50;
	ps.ammo[AMMO_CELLS]			  = 200;
	ps.stats[STAT_Q3F_FLAGS]	  = 0;

	for ( i = 0; i < WP_NUM_WEAPONS; i++ ) {
		if ( i != weapon ) {
			Q3F_SetClipValue( i, 0, &ps );
		}
	}

	wp = BG_Q3F_GetWeapon( weapon );
	Q3F_SetClipValue( weapon, wp->clipsize, &ps );

	pm.ps			 = &ps;
	pm.trace		 = Test_Trace;
	pm.pointcontents = Test_PointContents;
	pm.tracemask	 = MASK_PLAYERSOLID;
	pm.pmove_fixed	 = 0;
	pm.pmove_msec	 = 8;
	pm.autoreload	 = 0;
	pm.retflags		 = 0;
	pm.agentclass	 = 0;

	cmd.weapon	   = weapon;
	cmd.serverTime = 0;
}

static void Step( int dt, int buttons, int wbuttons, int cmdFlags, int retflags ) {
	g_test_now += dt;

	cmd.serverTime = g_test_now;
	cmd.buttons	   = buttons;
	cmd.wbuttons   = wbuttons;
	cmd.flags	   = cmdFlags;

	pm.cmd		= cmd;
	pm.retflags = retflags;

	Pmove( &pm );
}

typedef struct {
	qboolean tauntHeld;
	int		 tauntNextTime;
} gesture_state_t;

// Mirrors the taunt bookkeeping in g_active.c.  Hand signals are not latched
// (they hold/repeat while the key is down); only the taunt is one-shot.
static int GestureRetflags( gesture_state_t *state, int now, int cmdFlags ) {
	int flags = 0;

	if ( state->tauntHeld && ( cmdFlags & UCMDF_GESTURE_MASK ) != GESTURE_TAUNT ) {
		state->tauntHeld = qfalse;
	}
	if ( state->tauntHeld || now < state->tauntNextTime ) {
		flags |= PMRF_SKIP_TAUNT;
	}

	return flags;
}

static void GestureAfterPmove( gesture_state_t *state, int now ) {
	if ( pm.retflags & PMRF_DONE_TAUNT ) {
		state->tauntHeld	 = qtrue;
		state->tauntNextTime = now + Q_max( pm.ps->torsoTimer, Q3F_TAUNT_SOUND_MS );
	}
}

static int MinFireInterval( int firetime ) {
	int i;
	int minInterval = 0x7fffffff;

	for ( i = 1; i < g_fire_event_count_times; i++ ) {
		int interval = g_fire_event_times[i] - g_fire_event_times[i - 1];
		if ( interval < minInterval ) {
			minInterval = interval;
		}
	}

	// A fire is allowed as soon as weaponTime reaches zero; with a step of
	// dt milliseconds the earliest possible next shot is firetime - dt.
	if ( g_fire_event_count_times > 1 && minInterval < firetime - 8 ) {
		printf( "  min fire interval was %d ms (firetime %d)\n", minInterval, firetime );
	}
	return minInterval;
}

static int RunFireEx( int weapon, int duration, int dt, int cmdFlags, qboolean spamGesture, qboolean fixedPmove ) {
	int				elapsed;
	int				firetime;
	gesture_state_t gesture;

	memset( &gesture, 0, sizeof( gesture ) );
	ResetPlayer( weapon, Q3F_CLASS_SOLDIER );
	firetime	   = BG_Q3F_GetWeapon( weapon )->firetime;
	pm.pmove_fixed = fixedPmove ? 1 : 0;
	pm.pmove_msec  = 8;

	for ( elapsed = 0; elapsed < duration; elapsed += dt ) {
		int flags = cmdFlags;
		int retflags;

		if ( spamGesture ) {
			flags = ( ( elapsed / dt ) & 1 ) ? GESTURE_TAUNT : 0;
		}

		retflags = GestureRetflags( &gesture, g_test_now + dt, flags );
		Step( dt, BUTTON_ATTACK, 0, flags, retflags );
		GestureAfterPmove( &gesture, g_test_now );
	}

	CHECK( g_fire_event_count > 0 );
	CHECK( MinFireInterval( firetime ) >= firetime - ( fixedPmove ? 8 : dt ) );
	return g_fire_event_count;
}

static int RunFire( int weapon, int duration, int cmdFlags, qboolean spamGesture, qboolean fixedPmove ) {
	return RunFireEx( weapon, duration, 8, cmdFlags, spamGesture, fixedPmove );
}

static int RunReloadUntilReady( int weapon, int maxMs ) {
	int elapsed = 0;

	while ( elapsed < maxMs && ps.weaponstate != WEAPON_READY ) {
		Step( 8, 0, 0, 0, 0 );
		elapsed += 8;
	}
	return elapsed;
}

static void TestFreefallDoesNotRestartJumpAnim( void ) {
	int legsAnim;

	ResetPlayer( WP_NAILGUN, Q3F_CLASS_SOLDIER );
	ps.origin[2]	   = 256.0f;
	ps.groundEntityNum = 0; // was on a ledge; the next ground trace misses
	ps.legsAnim		   = ANI_MOVE_IDLESTAND;
	ps.legsTimer	   = 0;

	// Leaving the ground forces the jump animation once.
	Step( 8, 0, 0, 0, 0 );
	CHECK( ps.groundEntityNum == ENTITYNUM_NONE );
	CHECK( ( ps.legsAnim & ~ANIM_TOGGLEBIT ) == ANI_MOVE_JUMP );

	// Ongoing freefall must not force/toggle the jump animation every frame.
	ps.legsTimer = 100;
	legsAnim	 = ps.legsAnim;
	Step( 8, 0, 0, 0, 0 );
	CHECK( ps.legsAnim == legsAnim );
	CHECK( ps.legsTimer > 0 ); // only PM_DropTimers decremented it
}

static void TestFireRateNoTaunt( void ) {
	int fires = RunFire( WP_NAILGUN, 2000, 0, qfalse, qfalse );
	printf( "  no taunt: %d fires in 2000 ms\n", fires );
	CHECK( fires >= 15 && fires <= 20 );
}

static void TestFireRateTauntHeld( void ) {
	int fires = RunFire( WP_NAILGUN, 2000, GESTURE_TAUNT, qfalse, qfalse );
	printf( "  taunt held: %d fires in 2000 ms\n", fires );
	CHECK( fires >= 15 && fires <= 20 );
}

static void TestFireRateTauntSpammed( void ) {
	int fires = RunFire( WP_NAILGUN, 2000, GESTURE_TAUNT, qtrue, qfalse );
	printf( "  taunt spammed: %d fires in 2000 ms\n", fires );
	CHECK( fires >= 15 && fires <= 20 );
}

static void TestFireRateFixedPmove( void ) {
	int normal = RunFire( WP_NAILGUN, 2000, 0, qfalse, qfalse );
	int fixed  = RunFire( WP_NAILGUN, 2000, 0, qfalse, qtrue );
	printf( "  pmove_fixed 0: %d fires, pmove_fixed 1: %d fires\n", normal, fixed );
	CHECK( fixed == normal );
}

static void TestTauntDoneFlag( void ) {
	ResetPlayer( WP_NAILGUN, Q3F_CLASS_SOLDIER );

	Step( 8, 0, 0, GESTURE_TAUNT, 0 );
	CHECK( pm.retflags & PMRF_DONE_GESTURE );
	CHECK( pm.retflags & PMRF_DONE_TAUNT );
	CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) == ANI_SIGNAL_TAUNT );
	CHECK( ps.torsoTimer > 0 );

	// A held taunt does not repeat.
	ps.torsoTimer = 0;
	Step( 8, 0, 0, GESTURE_TAUNT, PMRF_SKIP_TAUNT );
	CHECK( !( pm.retflags & PMRF_DONE_GESTURE ) );
	CHECK( !( pm.retflags & PMRF_DONE_TAUNT ) );
	CHECK( ps.torsoTimer == 0 );

	// A hand signal is a gesture but not a taunt.
	ResetPlayer( WP_NAILGUN, Q3F_CLASS_SOLDIER );
	Step( 8, 0, 0, GESTURE_WAVENO, 0 );
	CHECK( pm.retflags & PMRF_DONE_GESTURE );
	CHECK( !( pm.retflags & PMRF_DONE_TAUNT ) );
	CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) == ANI_SIGNAL_WAVENO );
	CHECK( ps.torsoTimer > 0 );

	// The taunt cooldown must not block the hand signals.
	ps.torsoTimer = 0;
	Step( 8, 0, 0, GESTURE_POINT, PMRF_SKIP_TAUNT );
	CHECK( pm.retflags & PMRF_DONE_GESTURE );
	CHECK( !( pm.retflags & PMRF_DONE_TAUNT ) );
	CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) == ANI_SIGNAL_POINT );
	CHECK( ps.torsoTimer > 0 );
}

static void TestTauntCooldown( void ) {
	gesture_state_t state;
	int				retflags;

	memset( &state, 0, sizeof( state ) );
	ResetPlayer( WP_NAILGUN, Q3F_CLASS_SOLDIER );

	retflags = GestureRetflags( &state, g_test_now + 8, GESTURE_TAUNT );
	Step( 8, 0, 0, GESTURE_TAUNT, retflags );
	GestureAfterPmove( &state, g_test_now );
	CHECK( pm.retflags & PMRF_DONE_TAUNT );
	CHECK( state.tauntNextTime == g_test_now + Q_max( pm.ps->torsoTimer, Q3F_TAUNT_SOUND_MS ) );

	// Release and try again before the cooldown expires: blocked.
	state.tauntHeld = qfalse;
	ps.torsoTimer	= 0;
	retflags		= GestureRetflags( &state, g_test_now + 1, GESTURE_TAUNT );
	CHECK( retflags & PMRF_SKIP_TAUNT );
	Step( 1, 0, 0, GESTURE_TAUNT, retflags );
	CHECK( !( pm.retflags & PMRF_DONE_TAUNT ) );

	// Hand signals ignore the taunt cooldown: the server still passes the
	// skip flag, but PM_Animate only applies it to the taunt.
	ps.torsoTimer = 0;
	retflags	  = GestureRetflags( &state, g_test_now + 1, GESTURE_WAVENO );
	CHECK( retflags & PMRF_SKIP_TAUNT );
	Step( 1, 0, 0, GESTURE_WAVENO, retflags );
	GestureAfterPmove( &state, g_test_now );
	CHECK( pm.retflags & PMRF_DONE_GESTURE );
	CHECK( !( pm.retflags & PMRF_DONE_TAUNT ) );

	// Once the cooldown has elapsed the taunt is allowed again.
	state.tauntHeld = qfalse;
	ps.torsoTimer	= 0;
	retflags		= GestureRetflags( &state, state.tauntNextTime, GESTURE_TAUNT );
	CHECK( !( retflags & PMRF_SKIP_TAUNT ) );
	Step( 1, 0, 0, GESTURE_TAUNT, retflags );
	CHECK( pm.retflags & PMRF_DONE_TAUNT );
}

static void TestTauntCooldownLongAnimation( void ) {
	gesture_state_t state;
	int				retflags;

	memset( &state, 0, sizeof( state ) );
	ResetPlayer( WP_NAILGUN, Q3F_CLASS_RECON );

	// Recon's taunt animation is longer than the voice line, so the cooldown
	// follows the animation rather than Q3F_TAUNT_SOUND_MS.
	retflags = GestureRetflags( &state, g_test_now + 8, GESTURE_TAUNT );
	Step( 8, 0, 0, GESTURE_TAUNT, retflags );
	GestureAfterPmove( &state, g_test_now );
	CHECK( pm.retflags & PMRF_DONE_TAUNT );
	CHECK( ps.torsoTimer > Q3F_TAUNT_SOUND_MS );
	CHECK( state.tauntNextTime == g_test_now + ps.torsoTimer );
}

static void TestTauntPredictionSkip( void ) {
	ResetPlayer( WP_NAILGUN, Q3F_CLASS_SOLDIER );

	// Prediction skips the taunt (server owns its cooldown/latch)...
	Step( 8, 0, 0, GESTURE_TAUNT, PMRF_SKIP_TAUNT );
	CHECK( !( pm.retflags & PMRF_DONE_TAUNT ) );
	CHECK( ps.torsoTimer == 0 );

	// ...but hand signals are predicted normally.
	Step( 8, 0, 0, GESTURE_WAVENO, PMRF_SKIP_TAUNT );
	CHECK( pm.retflags & PMRF_DONE_GESTURE );
	CHECK( !( pm.retflags & PMRF_DONE_TAUNT ) );
	CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) == ANI_SIGNAL_WAVENO );
	CHECK( ps.torsoTimer > 0 );
}

static void TestGestureDuration( void ) {
	ResetPlayer( WP_NAILGUN, Q3F_CLASS_MINIGUNNER );

	// ANI_SIGNAL_BECON is 19 frames at 16 fps in the minigunner F2R.
	Step( 8, 0, 0, GESTURE_BECON, 0 );
	CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) == ANI_SIGNAL_BECON );
	CHECK( ps.torsoTimer == 1237 );
}

static void TestDeadDoesNotTaunt( void ) {
	ResetPlayer( WP_NAILGUN, Q3F_CLASS_SOLDIER );
	ps.pm_type			  = PM_DEAD;
	ps.stats[STAT_HEALTH] = 0;

	Step( 8, 0, 0, GESTURE_TAUNT, 0 );
	CHECK( !( pm.retflags & PMRF_DONE_GESTURE ) );
	CHECK( !( pm.retflags & PMRF_DONE_TAUNT ) );
	CHECK( ps.torsoTimer == 0 );
}

static void TestGestureSuppressedByFire( void ) {
	gesture_state_t state;
	int				retflags;

	memset( &state, 0, sizeof( state ) );
	ResetPlayer( WP_NAILGUN, Q3F_CLASS_SOLDIER );

	// Firing owns the torso; the gesture must not start or consume the cooldown.
	retflags = GestureRetflags( &state, g_test_now + 8, GESTURE_TAUNT );
	Step( 8, BUTTON_ATTACK, 0, GESTURE_TAUNT, retflags );
	GestureAfterPmove( &state, g_test_now );
	CHECK( !( pm.retflags & PMRF_DONE_GESTURE ) );
	CHECK( !( pm.retflags & PMRF_DONE_TAUNT ) );
	CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) != ANI_SIGNAL_TAUNT );
	CHECK( ps.torsoTimer == 0 );
	CHECK( state.tauntNextTime == 0 );
	CHECK( !state.tauntHeld );
}

static void TestGestureCancelledByFire( void ) {
	ResetPlayer( WP_NAILGUN, Q3F_CLASS_SOLDIER );

	Step( 8, 0, 0, GESTURE_TAUNT, 0 );
	CHECK( ps.torsoTimer > 0 );

	// Firing replaces the gesture and clears its timer.
	Step( 8, BUTTON_ATTACK, 0, 0, 0 );
	CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) == PM_GetAttackAnim( WP_NAILGUN, Q3F_CLASS_SOLDIER ) );
	CHECK( ps.torsoTimer == 0 );
	CHECK( !( pm.retflags & PMRF_DONE_TAUNT ) );
}

static void TestGestureCancelledByWeaponSwap( void ) {
	ResetPlayer( WP_NAILGUN, Q3F_CLASS_SOLDIER );

	Step( 8, 0, 0, GESTURE_TAUNT, 0 );
	CHECK( ps.torsoTimer > 0 );

	cmd.weapon = WP_SHOTGUN;
	Step( 8, 0, 0, 0, 0 );
	CHECK( ps.weaponstate == WEAPON_DROPPING );
	CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) == ANI_INTERACT_WPCHANGE_START );
	CHECK( ps.torsoTimer == 0 );
}

static void TestGestureSuppressedByReload( void ) {
	ResetPlayer( WP_SHOTGUN, Q3F_CLASS_SOLDIER );
	Q3F_SetClipValue( WP_SHOTGUN, 1, &ps );

	Step( 8, 0, WBUTTON_RELOAD, GESTURE_TAUNT, 0 );
	CHECK( ps.weaponstate == WEAPON_RDROPPING );
	CHECK( !( pm.retflags & PMRF_DONE_GESTURE ) );
	CHECK( !( pm.retflags & PMRF_DONE_TAUNT ) );
	CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) != ANI_SIGNAL_TAUNT );
}

static void TestGestureCancelledByBuilding( void ) {
	ResetPlayer( WP_NAILGUN, Q3F_CLASS_SOLDIER );

	Step( 8, 0, 0, GESTURE_TAUNT, 0 );
	CHECK( ps.torsoTimer > 0 );

	ps.stats[STAT_Q3F_FLAGS] |= ( 1 << FL_Q3F_BUILDING );
	Step( 8, 0, 0, 0, 0 );
	CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) == ANI_SPECIAL );
	CHECK( ps.torsoTimer == 0 );
}

static void TestSignalHoldPose( void ) {
	int i;

	ResetPlayer( WP_NAILGUN, Q3F_CLASS_SOLDIER );

	Step( 8, 0, 0, GESTURE_POINT, 0 );
	CHECK( pm.retflags & PMRF_DONE_GESTURE );
	CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) == ANI_SIGNAL_POINT );

	// Holding past the one-shot should keep the final point pose.
	for ( i = 0; i < 63; i++ ) {
		Step( 8, 0, 0, GESTURE_POINT, 0 );
	}
	CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) == ANI_SIGNAL_POINT );
	CHECK( ps.torsoTimer > Q3F_GESTURE_HOLD_THRESHOLD_MS );

	// Release ends the hold and returns to idle.
	Step( 8, 0, 0, 0, 0 );
	CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) != ANI_SIGNAL_POINT );
	CHECK( ps.torsoTimer == 0 );
}

static void TestSignalTapFinishes( void ) {
	int i;
	int restarts = 0;

	ResetPlayer( WP_NAILGUN, Q3F_CLASS_SOLDIER );

	Step( 8, 0, 0, GESTURE_POINT, 0 );
	CHECK( pm.retflags & PMRF_DONE_GESTURE );

	// Release immediately; the one-shot should finish and must not hold.
	Step( 8, 0, 0, 0, 0 );
	for ( i = 0; i < 125; i++ ) {
		Step( 8, 0, 0, 0, 0 );
		if ( pm.retflags & PMRF_DONE_GESTURE ) {
			restarts++;
		}
	}
	CHECK( restarts == 0 );
	CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) != ANI_SIGNAL_POINT );
	CHECK( ps.torsoTimer == 0 );
}

static void TestSignalHoldRepeatWave( void ) {
	int i;
	int restarts = 0;

	ResetPlayer( WP_NAILGUN, Q3F_CLASS_SOLDIER );

	Step( 8, 0, 0, GESTURE_WAVENO, 0 );
	CHECK( pm.retflags & PMRF_DONE_GESTURE );

	// Waves repeat while held instead of freezing.
	for ( i = 0; i < 300; i++ ) {
		Step( 8, 0, 0, GESTURE_WAVENO, 0 );
		if ( pm.retflags & PMRF_DONE_GESTURE ) {
			restarts++;
		}
	}
	CHECK( restarts >= 1 );
	CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) == ANI_SIGNAL_WAVENO );

	// Release; no further wave cycles should start.
	Step( 8, 0, 0, 0, 0 );
	restarts = 0;
	for ( i = 0; i < 125; i++ ) {
		Step( 8, 0, 0, 0, 0 );
		if ( pm.retflags & PMRF_DONE_GESTURE ) {
			restarts++;
		}
	}
	CHECK( restarts == 0 );
	CHECK( ps.torsoTimer == 0 );
}

static void TestSignalSwitchWhileHeld( void ) {
	int i;

	ResetPlayer( WP_NAILGUN, Q3F_CLASS_SOLDIER );

	Step( 8, 0, 0, GESTURE_POINT, 0 );
	for ( i = 0; i < 63; i++ ) {
		Step( 8, 0, 0, GESTURE_POINT, 0 );
	}
	CHECK( ps.torsoTimer > Q3F_GESTURE_HOLD_THRESHOLD_MS );

	// A different signal should replace the held pose.
	Step( 8, 0, 0, GESTURE_STOP, 0 );
	CHECK( pm.retflags & PMRF_DONE_GESTURE );
	CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) == ANI_SIGNAL_STOP );
}

static void TestFireRateHighFpsFixed( void ) {
	int dtValues[] = { 1, 3, 5, 7, 9, 13, 17 };
	int i;

	for ( i = 0; i < ( int )( sizeof( dtValues ) / sizeof( dtValues[0] ) ); i++ ) {
		int fires = RunFireEx( WP_NAILGUN, 2000, dtValues[i], 0, qfalse, qtrue );
		printf( "  pmove_fixed 1, %d ms commands: %d fires\n", dtValues[i], fires );
		// Quantisation may shift a shot by one command, but it must not add
		// a whole extra shot beyond the firetime budget.
		CHECK( fires >= 15 && fires <= 20 );
	}
}

static void TestFireRateTauntHighFpsFixed( void ) {
	int fires = RunFireEx( WP_NAILGUN, 2000, 1, GESTURE_TAUNT, qfalse, qtrue );
	printf( "  taunt held, pmove_fixed 1, 1 ms commands: %d fires\n", fires );
	CHECK( fires >= 15 && fires <= 20 );
}

static void TestFlamethrowerWaterBlocksFire( void ) {
	int startAmmo;
	int i;

	ResetPlayer( WP_FLAMETHROWER, Q3F_CLASS_FLAMETROOPER );
	startAmmo = ps.ammo[AMMO_CELLS];

	// Water up to the chest (waterlevel 2) must still block the flamethrower:
	// its flame projectile is immediately extinguished by water.
	testWaterTop = 10.0f;
	for ( i = 0; i < 10; i++ ) {
		Step( 8, BUTTON_ATTACK, 0, 0, 0 );
	}
	CHECK( pm.waterlevel == 2 );
	CHECK( g_fire_event_count == 0 );
	CHECK( ps.ammo[AMMO_CELLS] == startAmmo );

	// Leaving the water restores firing normally.
	testWaterTop = -100000.0f;
	Step( 8, BUTTON_ATTACK, 0, 0, 0 );
	Step( 8, BUTTON_ATTACK, 0, 0, 0 );
	CHECK( g_fire_event_count == 1 );
	CHECK( ps.ammo[AMMO_CELLS] == startAmmo - BG_Q3F_GetWeapon( WP_FLAMETHROWER )->numammo );
}

static void TestNoclipDoesNotFire( void ) {
	int startAmmo;
	int startClip;

	ResetPlayer( WP_SHOTGUN, Q3F_CLASS_SOLDIER );
	pm.pmove_fixed = 1;
	pm.pmove_msec  = 8;
	ps.pm_type	   = PM_NOCLIP;

	startAmmo = ps.ammo[AMMO_SHELLS];
	startClip = Q3F_GetClipValue( WP_SHOTGUN, &ps );

	// Under pmove_fixed this command is an overlapping partial frame. It must
	// not run weapon logic just because a full movement frame is skipped.
	Step( 1, BUTTON_ATTACK, 0, 0, 0 );
	CHECK( g_fire_event_count == 0 );
	CHECK( ps.ammo[AMMO_SHELLS] == startAmmo );
	CHECK( Q3F_GetClipValue( WP_SHOTGUN, &ps ) == startClip );
	CHECK( ps.weaponstate == WEAPON_READY );

	Step( 8, BUTTON_ATTACK, 0, 0, 0 );
	Step( 8, BUTTON_ATTACK, 0, 0, 0 );
	CHECK( g_fire_event_count == 0 );
	CHECK( ps.ammo[AMMO_SHELLS] == startAmmo );

	// Leaving noclip must restore normal weapon processing.
	ps.pm_type = PM_NORMAL;
	Step( 8, BUTTON_ATTACK, 0, 0, 0 );
	CHECK( g_fire_event_count == 1 );
	CHECK( ps.ammo[AMMO_SHELLS] == startAmmo - BG_Q3F_GetWeapon( WP_SHOTGUN )->numammo );
	CHECK( Q3F_GetClipValue( WP_SHOTGUN, &ps ) == startClip - BG_Q3F_GetWeapon( WP_SHOTGUN )->numammo );
}

static void TestReloadCompletes( void ) {
	int elapsed;

	ResetPlayer( WP_SHOTGUN, Q3F_CLASS_SOLDIER );
	Q3F_SetClipValue( WP_SHOTGUN, 4, &ps );

	Step( 8, 0, WBUTTON_RELOAD, 0, 0 );
	CHECK( ps.weaponstate == WEAPON_RDROPPING );
	CHECK( Q3F_GetClipValue( WP_SHOTGUN, &ps ) == 4 );

	elapsed = RunReloadUntilReady( WP_SHOTGUN, 4000 );
	printf( "  reload from 4 took %d ms\n", elapsed );
	CHECK( ps.weaponstate == WEAPON_READY );
	CHECK( Q3F_GetClipValue( WP_SHOTGUN, &ps ) == 8 );
	CHECK( g_fire_event_count == 0 );
	CHECK( ps.torsoAnim == ( BG_Q3F_GetWeapon( WP_SHOTGUN )->animNumber[0] | ( ps.torsoAnim & ANIM_TOGGLEBIT ) ) );
	CHECK( ( ps.stats[STAT_Q3F_FLAGS] & ( 1 << Q3F_WEAPON_RELOAD ) ) == 0 );
}

static void TestReloadAnimations( void ) {
	int reloadAnim = BG_Q3F_GetWeapon( WP_SHOTGUN )->animNumber[2];
	int idleAnim   = BG_Q3F_GetWeapon( WP_SHOTGUN )->animNumber[0];
	int elapsed	   = 0;

	ResetPlayer( WP_SHOTGUN, Q3F_CLASS_SOLDIER );
	Q3F_SetClipValue( WP_SHOTGUN, 4, &ps );

	Step( 8, 0, WBUTTON_RELOAD, 0, 0 );
	CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) == reloadAnim );

	Step( 300, 0, 0, 0, 0 );
	CHECK( ps.weaponstate == WEAPON_RDROPPING );
	CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) == reloadAnim );

	while ( elapsed < 4000 && ps.weaponstate != WEAPON_READY ) {
		Step( 8, 0, 0, 0, 0 );
		elapsed += 8;
	}
	CHECK( ps.weaponstate == WEAPON_READY );
	CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) == idleAnim );
}

static void TestInteractionAnimRestoresReload( void ) {
	struct {
		int flag;
		int anim;
	} cases[] = {
		{ EXTF_ANI_THROWING, ANI_INTERACT_THROW },
		{ EXTF_ANI_OPERATING, ANI_INTERACT_OPERATING },
	};
	int reloadAnim = BG_Q3F_GetWeapon( WP_SHOTGUN )->animNumber[2];
	int idleAnim   = BG_Q3F_GetWeapon( WP_SHOTGUN )->animNumber[0];
	int i, elapsed;

	for ( i = 0; i < ( int )( sizeof( cases ) / sizeof( cases[0] ) ); i++ ) {
		ResetPlayer( WP_SHOTGUN, Q3F_CLASS_SOLDIER );
		Q3F_SetClipValue( WP_SHOTGUN, 4, &ps );
		pm.autoreload = 1;

		// A throw/operate flag set as auto-reload starts must not replace the
		// reload animation until the reload staging timer has elapsed.
		ps.extFlags |= cases[i].flag;
		Step( 8, 0, 0, 0, 0 );
		CHECK( ps.weaponstate == WEAPON_RDROPPING );
		CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) == reloadAnim );

		Step( 200, 0, 0, 0, 0 );
		CHECK( ps.weaponstate == WEAPON_RDROPPING );
		CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) == cases[i].anim );

		// The server clears the interaction flag when its timer expires; the
		// torso must return to the in-progress reload instead of holding the
		// interaction's last frame.
		ps.extFlags &= ~cases[i].flag;
		Step( 8, 0, 0, 0, 0 );
		CHECK( ps.weaponstate == WEAPON_RDROPPING );
		CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) == reloadAnim );

		elapsed = 0;
		while ( elapsed < 4000 && ps.weaponstate != WEAPON_READY ) {
			Step( 8, 0, 0, 0, 0 );
			elapsed += 8;
		}
		CHECK( ps.weaponstate == WEAPON_READY );
		CHECK( Q3F_GetClipValue( WP_SHOTGUN, &ps ) == 8 );
		CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) == idleAnim );
	}
}

static void TestReloadInterruptedByFire( void ) {
	int clipAfterInterrupt;
	int attackAnim;

	ResetPlayer( WP_SHOTGUN, Q3F_CLASS_SOLDIER );
	Q3F_SetClipValue( WP_SHOTGUN, 4, &ps );

	Step( 8, 0, WBUTTON_RELOAD, 0, 0 );
	Step( 300, 0, 0, 0, 0 ); // let one shell load
	CHECK( ps.weaponstate == WEAPON_RDROPPING );
	CHECK( Q3F_GetClipValue( WP_SHOTGUN, &ps ) == 5 );

	Step( 8, BUTTON_ATTACK, 0, 0, 0 );
	clipAfterInterrupt = Q3F_GetClipValue( WP_SHOTGUN, &ps );
	attackAnim		   = BG_Q3F_GetWeapon( WP_SHOTGUN )->animNumber[1];
	CHECK( ps.weaponstate == WEAPON_FIRING );
	CHECK( ( ps.torsoAnim & ~ANIM_TOGGLEBIT ) == attackAnim );
	CHECK( g_fire_event_count == 1 );
	CHECK( clipAfterInterrupt == 4 );
	CHECK( ps.weaponTime == BG_Q3F_GetWeapon( WP_SHOTGUN )->firetime );

	// The reload must be cancelled, not resumed after the shot.
	Step( 600, BUTTON_ATTACK, 0, 0, 0 );
	CHECK( Q3F_GetClipValue( WP_SHOTGUN, &ps ) <= 4 );
	CHECK( ( ps.stats[STAT_Q3F_FLAGS] & ( 1 << Q3F_WEAPON_RELOAD ) ) == 0 );
}

static void TestReloadInterruptedByWeaponSwap( void ) {
	int clipAtSwap;
	int elapsed = 0;

	ResetPlayer( WP_SHOTGUN, Q3F_CLASS_SOLDIER );
	Q3F_SetClipValue( WP_SHOTGUN, 4, &ps );

	Step( 8, 0, WBUTTON_RELOAD, 0, 0 );
	Step( 300, 0, 0, 0, 0 );
	CHECK( ps.weaponstate == WEAPON_RDROPPING );

	clipAtSwap = Q3F_GetClipValue( WP_SHOTGUN, &ps );
	cmd.weapon = WP_NAILGUN;
	Step( 8, 0, 0, 0, 0 );
	CHECK( ps.weaponstate == WEAPON_DROPPING );

	while ( elapsed < 400 && ps.weaponstate != WEAPON_READY ) {
		Step( 8, 0, 0, 0, 0 );
		elapsed += 8;
	}

	printf( "  swap out of reload took %d ms after drop started\n", elapsed );
	CHECK( elapsed < 300 ); // 90 ms drop + 120 ms raise, plus scheduling
	CHECK( ps.weaponstate == WEAPON_READY );
	CHECK( ps.weapon == WP_NAILGUN );
	CHECK( Q3F_GetClipValue( WP_SHOTGUN, &ps ) == clipAtSwap ); // no shell added after the swap
	CHECK( g_fire_event_count == 0 );
	CHECK( ps.torsoAnim == ( BG_Q3F_GetWeapon( WP_NAILGUN )->animNumber[0] | ( ps.torsoAnim & ANIM_TOGGLEBIT ) ) );
}

static void RunReloadRequestLeakTest( qboolean sameFrame ) {
	int elapsed = 0;

	ResetPlayer( WP_SHOTGUN, Q3F_CLASS_SOLDIER );
	Q3F_SetClipValue( WP_SHOTGUN, 4, &ps );

	// Start swapping away from the shotgun, then request a reload while the
	// old weapon is still being lowered.  The request belongs to the shotgun
	// and must not survive the swap.
	cmd.weapon = WP_NAILGUN;
	if ( sameFrame ) {
		Step( 8, 0, WBUTTON_RELOAD, 0, 0 );
	} else {
		Step( 8, 0, 0, 0, 0 );
		CHECK( ps.weaponstate == WEAPON_DROPPING );
		Step( 8, 0, WBUTTON_RELOAD, 0, 0 );
	}

	while ( elapsed < 500 && ps.weaponstate != WEAPON_READY ) {
		Step( 8, 0, 0, 0, 0 );
		elapsed += 8;
	}
	CHECK( ps.weapon == WP_NAILGUN );
	CHECK( ps.weaponstate == WEAPON_READY );

	// Give a stale request a few frames to fire on the nailgun (no clip, so it
	// should simply be ignored and cleared).
	Step( 32, 0, 0, 0, 0 );

	// Swap back to the shotgun; a leaked request would start a reload here.
	cmd.weapon = WP_SHOTGUN;
	Step( 8, 0, 0, 0, 0 );
	elapsed = 0;
	while ( elapsed < 500 && ps.weaponstate != WEAPON_READY ) {
		Step( 8, 0, 0, 0, 0 );
		elapsed += 8;
	}
	Step( 64, 0, 0, 0, 0 );

	CHECK( ps.weapon == WP_SHOTGUN );
	CHECK( ps.weaponstate == WEAPON_READY );
	CHECK( Q3F_GetClipValue( WP_SHOTGUN, &ps ) == 4 );
	CHECK( ( ps.stats[STAT_Q3F_FLAGS] & ( 1 << Q3F_WEAPON_RELOAD ) ) == 0 );
}

static void TestReloadRequestDoesNotLeakAcrossWeaponSwap( void ) {
	RunReloadRequestLeakTest( qfalse );
	RunReloadRequestLeakTest( qtrue );
}

static void TestReloadDoesNotFireWhileEmpty( void ) {
	ResetPlayer( WP_SHOTGUN, Q3F_CLASS_SOLDIER );
	Q3F_SetClipValue( WP_SHOTGUN, 0, &ps );

	Step( 8, 0, WBUTTON_RELOAD, 0, 0 );
	CHECK( ps.weaponstate == WEAPON_RDROPPING );

	Step( 8, BUTTON_ATTACK, 0, 0, 0 );
	CHECK( g_fire_event_count == 0 );
	CHECK( ps.weaponstate == WEAPON_RDROPPING );

	// As soon as the first shell is in the clip, firing may interrupt.
	Step( 300, BUTTON_ATTACK, 0, 0, 0 );
	CHECK( g_fire_event_count == 1 );
	CHECK( Q3F_GetClipValue( WP_SHOTGUN, &ps ) == 0 );
}

static void TestReloadTimings( void ) {
	int shotgunTime;
	int superShotgunTime;

	ResetPlayer( WP_SHOTGUN, Q3F_CLASS_SOLDIER );
	Q3F_SetClipValue( WP_SHOTGUN, 0, &ps );
	Step( 8, 0, WBUTTON_RELOAD, 0, 0 );
	shotgunTime = RunReloadUntilReady( WP_SHOTGUN, 5000 );

	ResetPlayer( WP_SUPERSHOTGUN, Q3F_CLASS_SOLDIER );
	Q3F_SetClipValue( WP_SUPERSHOTGUN, 0, &ps );
	Step( 8, 0, WBUTTON_RELOAD, 0, 0 );
	superShotgunTime = RunReloadUntilReady( WP_SUPERSHOTGUN, 5000 );

	printf( "  shotgun full reload: %d ms (reloadtime %d, clip %d)\n", shotgunTime,
			BG_Q3F_GetWeapon( WP_SHOTGUN )->reloadtime, BG_Q3F_GetWeapon( WP_SHOTGUN )->clipsize );
	printf( "  supershotgun full reload: %d ms (reloadtime %d, clip %d, numammo %d)\n", superShotgunTime,
			BG_Q3F_GetWeapon( WP_SUPERSHOTGUN )->reloadtime, BG_Q3F_GetWeapon( WP_SUPERSHOTGUN )->clipsize,
			BG_Q3F_GetWeapon( WP_SUPERSHOTGUN )->numammo );

	CHECK( shotgunTime >= BG_Q3F_GetWeapon( WP_SHOTGUN )->reloadtime );
	CHECK( shotgunTime < BG_Q3F_GetWeapon( WP_SHOTGUN )->reloadtime + 200 );
	CHECK( superShotgunTime >= BG_Q3F_GetWeapon( WP_SUPERSHOTGUN )->reloadtime );
	CHECK( superShotgunTime < BG_Q3F_GetWeapon( WP_SUPERSHOTGUN )->reloadtime + 200 );
}

static void TestTalkSuppressesInputPartialFrames( void ) {
	int elapsed;

	// Under pmove_fixed most 1 ms commands are partial frames.  The talk
	// button must still suppress attack there.
	ResetPlayer( WP_NAILGUN, Q3F_CLASS_SOLDIER );
	pm.pmove_fixed = 1;
	pm.pmove_msec  = 8;

	for ( elapsed = 0; elapsed < 300; elapsed++ ) {
		Step( 1, BUTTON_TALK | BUTTON_ATTACK, 0, 0, 0 );
	}
	CHECK( g_fire_event_count == 0 );
	CHECK( ps.ammo[AMMO_NAILS] == 200 );
	CHECK( ps.weaponstate == WEAPON_READY );

	// And it must suppress reload requests too.
	ResetPlayer( WP_SHOTGUN, Q3F_CLASS_SOLDIER );
	Q3F_SetClipValue( WP_SHOTGUN, 4, &ps );
	pm.pmove_fixed = 1;
	pm.pmove_msec  = 8;

	for ( elapsed = 0; elapsed < 64; elapsed++ ) {
		Step( 1, BUTTON_TALK, WBUTTON_RELOAD, 0, 0 );
	}
	CHECK( ps.weaponstate == WEAPON_READY );
	CHECK( Q3F_GetClipValue( WP_SHOTGUN, &ps ) == 4 );
}

static void TestClipUnderflowGuard( void ) {
	// A super shotgun shell counts as numammo 2.  A clip of 1 must not fire
	// (which used to subtract 2 and wrap the clip to 127).
	ResetPlayer( WP_SUPERSHOTGUN, Q3F_CLASS_SOLDIER );
	Q3F_SetClipValue( WP_SUPERSHOTGUN, 1, &ps );
	Step( 8, BUTTON_ATTACK, 0, 0, 0 );
	CHECK( g_fire_event_count == 0 );
	CHECK( Q3F_GetClipValue( WP_SUPERSHOTGUN, &ps ) == 1 );
	CHECK( ps.ammo[AMMO_SHELLS] == 50 );

	// With autoreload on, the same state starts a reload instead.
	ResetPlayer( WP_SUPERSHOTGUN, Q3F_CLASS_SOLDIER );
	Q3F_SetClipValue( WP_SUPERSHOTGUN, 1, &ps );
	pm.autoreload = 1;
	Step( 8, BUTTON_ATTACK, 0, 0, 0 );
	CHECK( g_fire_event_count == 0 );
	CHECK( ps.weaponstate == WEAPON_RDROPPING );
	CHECK( Q3F_GetClipValue( WP_SUPERSHOTGUN, &ps ) == 1 );
}

static void TestRetflagsCleared( void ) {
	ResetPlayer( WP_SHOTGUN, Q3F_CLASS_SOLDIER );

	pm.retflags		  = PMRF_SKIP_TAUNT | PMRF_DONE_TAUNT | PMRF_DONE_GESTURE | PMRF_PMOVE_PARTIAL | PMRF_RELOAD_END;
	pm.cmd			  = cmd;
	pm.cmd.serverTime = 8;
	Pmove( &pm );

	CHECK( ( pm.retflags & PMRF_OUTPUT_BITS ) == 0 );
	CHECK( pm.retflags & PMRF_SKIP_TAUNT );
}

static void TestReloadEndRetflag( void ) {
	qboolean sawReloadEnd = qfalse;
	int		 elapsed	  = 0;

	ResetPlayer( WP_SHOTGUN, Q3F_CLASS_SOLDIER );
	Q3F_SetClipValue( WP_SHOTGUN, 7, &ps );

	Step( 8, 0, WBUTTON_RELOAD, 0, 0 );
	CHECK( ps.weaponstate == WEAPON_RDROPPING );
	CHECK( ( pm.retflags & PMRF_RELOAD_END ) == 0 );

	while ( elapsed < 1000 && !sawReloadEnd ) {
		Step( 8, 0, 0, 0, 0 );
		elapsed += 8;
		if ( pm.retflags & PMRF_RELOAD_END ) {
			sawReloadEnd = qtrue;
		}
	}

	CHECK( sawReloadEnd );
	CHECK( Q3F_GetClipValue( WP_SHOTGUN, &ps ) == 8 );
}

static void TestReloadStepTime( void ) {
	// Per-step time must account for the rounds loaded per step (numammo).
	ResetPlayer( WP_SHOTGUN, Q3F_CLASS_SOLDIER );
	Q3F_SetClipValue( WP_SHOTGUN, 0, &ps );
	Step( 8, 0, WBUTTON_RELOAD, 0, 0 );
	CHECK( ps.weaponstate == WEAPON_RDROPPING );
	CHECK( ps.weaponTime == 250 );

	ResetPlayer( WP_SUPERSHOTGUN, Q3F_CLASS_SOLDIER );
	Q3F_SetClipValue( WP_SUPERSHOTGUN, 0, &ps );
	Step( 8, 0, WBUTTON_RELOAD, 0, 0 );
	CHECK( ps.weaponstate == WEAPON_RDROPPING );
	CHECK( ps.weaponTime == 375 );

	ResetPlayer( WP_GRENADE_LAUNCHER, Q3F_CLASS_GRENADIER );
	Q3F_SetClipValue( WP_GRENADE_LAUNCHER, 0, &ps );
	Step( 8, 0, WBUTTON_RELOAD, 0, 0 );
	CHECK( ps.weaponstate == WEAPON_RDROPPING );
	CHECK( ps.weaponTime == 666 );
}

static void TestReloadClampsClip( void ) {
	ResetPlayer( WP_SUPERSHOTGUN, Q3F_CLASS_SOLDIER );
	Q3F_SetClipValue( WP_SUPERSHOTGUN, 15, &ps );

	Step( 8, 0, WBUTTON_RELOAD, 0, 0 );
	CHECK( ps.weaponstate == WEAPON_RDROPPING );

	RunReloadUntilReady( WP_SUPERSHOTGUN, 2000 );
	CHECK( ps.weaponstate == WEAPON_READY );
	CHECK( Q3F_GetClipValue( WP_SUPERSHOTGUN, &ps ) == 16 );
}

static void TestSniperAirborneDoesNotFire( void ) {
	ResetPlayer( WP_SNIPER_RIFLE, Q3F_CLASS_SOLDIER );
	ps.origin[2]   = 100; // out of ground-trace range
	ps.weaponstate = WEAPON_AIMING;
	ps.eFlags |= EF_Q3F_AIMING;

	Step( 8, 0, 0, 0, 0 );

	CHECK( g_fire_event_count == 0 );
	CHECK( ps.weaponstate == WEAPON_READY );
	CHECK( ( ps.eFlags & EF_Q3F_AIMING ) == 0 );
}

static void TestZeroPmoveMsec( void ) {
	ResetPlayer( WP_NAILGUN, Q3F_CLASS_SOLDIER );
	pm.pmove_fixed = 1;
	pm.pmove_msec  = 0;

	Step( 8, 0, 0, 0, 0 );

	CHECK( pm.pmove_msec == 1 );
	CHECK( ps.commandTime == 8 );
	CHECK( ps.weaponstate == WEAPON_READY );
}

static void TestHoldableBounds( void ) {
	ResetPlayer( WP_SHOTGUN, Q3F_CLASS_SOLDIER );

	// The test stub has a single-entry bg_itemlist; an out-of-range holdable
	// slot must be ignored rather than read.
	ps.stats[STAT_HOLDABLE_ITEM] = 1;
	Step( 8, BUTTON_USE_HOLDABLE, 0, 0, 0 );
	CHECK( ps.stats[STAT_HOLDABLE_ITEM] == 1 );
	CHECK( ( ps.pm_flags & PMF_USE_ITEM_HELD ) == 0 );
	CHECK( ps.weaponstate == WEAPON_READY );

	ResetPlayer( WP_SHOTGUN, Q3F_CLASS_SOLDIER );
	ps.stats[STAT_HOLDABLE_ITEM] = -1;
	Step( 8, BUTTON_USE_HOLDABLE, 0, 0, 0 );
	CHECK( ps.stats[STAT_HOLDABLE_ITEM] == -1 );
	CHECK( ( ps.pm_flags & PMF_USE_ITEM_HELD ) == 0 );
}

static void TestReloadAnimScale( void ) {
	animation_t		 anim;
	float			 scale;
	bg_q3f_weapon_t *grenade	  = BG_Q3F_GetWeapon( WP_GRENADE_LAUNCHER );
	bg_q3f_weapon_t *rocket		  = BG_Q3F_GetWeapon( WP_ROCKET_LAUNCHER );
	bg_q3f_weapon_t *shotgun	  = BG_Q3F_GetWeapon( WP_SHOTGUN );
	bg_q3f_weapon_t *superShotgun = BG_Q3F_GetWeapon( WP_SUPERSHOTGUN );

	CHECK( BG_Q3F_GetReloadStepTime( shotgun ) == 250 );
	CHECK( BG_Q3F_GetReloadStepTime( superShotgun ) == 375 );
	CHECK( BG_Q3F_GetReloadStepTime( grenade ) == 666 );

	// Grenade/pipe: 16 frames at 24 fps (41 ms) is a 656 ms per-shell loop.
	// A 4 s reload fits six loops, preserving the authored per-shell tempo.
	memset( &anim, 0, sizeof( anim ) );
	anim.animNumber = grenade->animNumber[2];
	anim.numFrames	= 16;
	anim.loopFrames = 16;
	anim.frameLerp	= 41;
	CHECK( BG_Q3F_GetReloadAnimScale( grenade, grenade, &anim, &scale ) );
	CHECK( fabs( scale - ( 6.0f * 656.0f / 4000.0f ) ) < 0.001f );

	// Disguised agent: the grenade launcher loop is timed by the real super
	// shotgun's 3 s reload.  It fits five loops instead of speeding up to the
	// super shotgun's 375 ms steps.
	CHECK( BG_Q3F_GetReloadAnimScale( grenade, superShotgun, &anim, &scale ) );
	CHECK( fabs( scale - ( 5.0f * 656.0f / 3000.0f ) ) < 0.001f );

	// Rocket: 16 frames at 15 fps (66 ms) is a 1056 ms per-shell loop.
	memset( &anim, 0, sizeof( anim ) );
	anim.animNumber = rocket->animNumber[2];
	anim.numFrames	= 16;
	anim.loopFrames = 16;
	anim.frameLerp	= 66;
	CHECK( BG_Q3F_GetReloadAnimScale( rocket, rocket, &anim, &scale ) );
	CHECK( fabs( scale - 1056.0f / 1000.0f ) < 0.001f );

	// Shotgun: 30 frames at 13 fps (76 ms) is a full-clip one-shot.
	memset( &anim, 0, sizeof( anim ) );
	anim.animNumber = shotgun->animNumber[2];
	anim.numFrames	= 30;
	anim.frameLerp	= 76;
	CHECK( BG_Q3F_GetReloadAnimScale( shotgun, shotgun, &anim, &scale ) );
	CHECK( fabs( scale - 2280.0f / 2000.0f ) < 0.001f );

	// Super shotgun: 30 frames at 9 fps (111 ms) is a full-clip one-shot.
	memset( &anim, 0, sizeof( anim ) );
	anim.animNumber = superShotgun->animNumber[2];
	anim.numFrames	= 30;
	anim.frameLerp	= 111;
	CHECK( BG_Q3F_GetReloadAnimScale( superShotgun, superShotgun, &anim, &scale ) );
	CHECK( fabs( scale - 3330.0f / 3000.0f ) < 0.001f );

	// Recon shotgun: 30 frames at 12 fps (83 ms) loops the whole clip, so it
	// scales to the full reload rather than to a single step.
	memset( &anim, 0, sizeof( anim ) );
	anim.animNumber = shotgun->animNumber[2];
	anim.numFrames	= 30;
	anim.loopFrames = 30;
	anim.frameLerp	= 83;
	CHECK( BG_Q3F_GetReloadAnimScale( shotgun, shotgun, &anim, &scale ) );
	CHECK( fabs( scale - 2490.0f / 2000.0f ) < 0.001f );

	// Non-reload animations are not scaled.
	anim.animNumber = ANI_WEAPON_GLAUNCHER_IDLE;
	CHECK( !BG_Q3F_GetReloadAnimScale( grenade, grenade, &anim, &scale ) );
}

static void TestWeaponAnimHelpers( void ) {
	CHECK( PM_GetIdleAnim( WP_AXE, Q3F_CLASS_AGENT ) == ANI_WEAPON_KNIFE_IDLE );
	CHECK( PM_GetAttackAnim( WP_AXE, Q3F_CLASS_AGENT ) == ANI_WEAPON_KNIFE_ATTACK );
	CHECK( PM_GetReloadAnim( WP_AXE, Q3F_CLASS_AGENT ) == ANI_WEAPON_KNIFE_IDLE );

	CHECK( PM_GetIdleAnim( WP_AXE, Q3F_CLASS_PARAMEDIC ) == ANI_WEAPON_SYRINGE_IDLE );
	CHECK( PM_GetAttackAnim( WP_AXE, Q3F_CLASS_PARAMEDIC ) == ANI_WEAPON_SYRINGE_ATTACK );
	CHECK( PM_GetReloadAnim( WP_AXE, Q3F_CLASS_PARAMEDIC ) == ANI_WEAPON_SYRINGE_IDLE );

	CHECK( PM_GetIdleAnim( WP_AXE, Q3F_CLASS_ENGINEER ) == ANI_WEAPON_WRENCH_IDLE );
	CHECK( PM_GetAttackAnim( WP_AXE, Q3F_CLASS_ENGINEER ) == ANI_WEAPON_WRENCH_ATTACK );
	CHECK( PM_GetReloadAnim( WP_AXE, Q3F_CLASS_ENGINEER ) == ANI_WEAPON_WRENCH_IDLE );

	CHECK( PM_GetIdleAnim( WP_AXE, Q3F_CLASS_SOLDIER ) == ANI_WEAPON_AXE_IDLE );
	CHECK( PM_GetAttackAnim( WP_AXE, Q3F_CLASS_SOLDIER ) == ANI_WEAPON_AXE_ATTACK );
	CHECK( PM_GetReloadAnim( WP_AXE, Q3F_CLASS_SOLDIER ) == ANI_WEAPON_AXE_IDLE );

	CHECK( PM_GetIdleAnim( WP_SHOTGUN, Q3F_CLASS_SOLDIER ) == BG_Q3F_GetWeapon( WP_SHOTGUN )->animNumber[0] );
	CHECK( PM_GetAttackAnim( WP_SHOTGUN, Q3F_CLASS_SOLDIER ) == BG_Q3F_GetWeapon( WP_SHOTGUN )->animNumber[1] );
	CHECK( PM_GetReloadAnim( WP_SHOTGUN, Q3F_CLASS_SOLDIER ) == BG_Q3F_GetWeapon( WP_SHOTGUN )->animNumber[2] );

	// Invalid weapon numbers must not index the weapon table out of bounds.
	CHECK( PM_GetIdleAnim( WP_NUM_WEAPONS, Q3F_CLASS_SOLDIER ) == BG_Q3F_GetWeapon( WP_NONE )->animNumber[0] );
	CHECK( PM_GetIdleAnim( -1, Q3F_CLASS_SOLDIER ) == BG_Q3F_GetWeapon( WP_NONE )->animNumber[0] );
}

static void TestAgentStatePacking( void ) {
	playerState_t		packed;
	entityState_t		es;
	bg_q3f_agentstate_t in, out, both;
	const int			now = 100000;

	memset( &packed, 0, sizeof( packed ) );
	memset( &es, 0, sizeof( es ) );
	memset( &in, 0, sizeof( in ) );

	in.mode			 = Q3F_AGENT_DISGUISE;
	in.classNum		 = Q3F_CLASS_SOLDIER;
	in.teamNum		 = Q3F_TEAM_BLUE;
	in.startTime	 = now;
	in.morphEndTime	 = now + Q3F_AGENT_MORPH_TIME_BOTH;
	in.previousClass = Q3F_CLASS_RECON;
	in.previousTeam	 = Q3F_TEAM_RED;
	in.disguising	 = DISGUISING_BOTH;

	BG_Q3F_PackAgentStatePlayer( &packed, &in, now );
	CHECK( ( packed.eFlags & EF_Q3F_AGENTMASKS ) == EF_Q3F_AGENT_DISGUISE );
	CHECK( packed.teamNum == ( Q3F_TEAM_BLUE | ( Q3F_TEAM_RED << 3 ) | ( DISGUISING_BOTH << 6 ) ) );
	CHECK( packed.nextWeapon == ( Q3F_CLASS_SOLDIER | ( Q3F_CLASS_RECON << 4 ) ) );
	CHECK( packed.classWeaponTime == Q3F_AGENT_MORPH_TIME_BOTH );

	CHECK( BG_Q3F_UnpackAgentStatePlayer( &packed, now, &out ) );
	CHECK( out.mode == in.mode );
	CHECK( out.classNum == in.classNum );
	CHECK( out.teamNum == in.teamNum );
	CHECK( out.previousClass == in.previousClass );
	CHECK( out.previousTeam == in.previousTeam );
	CHECK( out.disguising == in.disguising );
	CHECK( out.startTime == in.startTime );
	CHECK( out.morphEndTime == in.morphEndTime );

	// classWeaponTime carries exact millisecond countdowns, not quantised steps.
	packed.classWeaponTime = Q3F_AGENT_MORPH_TIME_BOTH / 2;
	CHECK( BG_Q3F_UnpackAgentStatePlayer( &packed, now, &out ) );
	CHECK( out.morphEndTime == now + ( Q3F_AGENT_MORPH_TIME_BOTH / 2 ) );

	// Both timers can be active at once.
	memset( &both, 0, sizeof( both ) );
	both.mode			= Q3F_AGENT_DISGUISE | Q3F_AGENT_INVIS;
	both.startTime		= now;
	both.morphEndTime	= now + Q3F_AGENT_MORPH_TIME;
	both.invisStartTime = now;
	memset( &packed, 0, sizeof( packed ) );
	BG_Q3F_PackAgentStatePlayer( &packed, &both, now );
	CHECK( ( unsigned )packed.classWeaponTime ==
		   ( ( unsigned )Q3F_AGENT_MORPH_TIME | ( ( unsigned )Q3F_AGENT_INVISIBLE_TIME << 16 ) ) );
	CHECK( BG_Q3F_UnpackAgentStatePlayer( &packed, now, &out ) );
	CHECK( out.morphEndTime == both.morphEndTime );
	CHECK( out.invisStartTime == both.invisStartTime );

	// The entity representation is exact, so remote players stay in sync.
	BG_Q3F_WriteAgentStateEntity( &es, &in );
	CHECK( ( es.eFlags & EF_Q3F_AGENTMASKS ) == EF_Q3F_AGENT_DISGUISE );
	CHECK( es.nextWeapon == in.classNum );
	CHECK( es.teamNum == in.teamNum );
	CHECK( es.effect1Time == in.startTime );
	CHECK( es.effect2Time == in.morphEndTime );
	CHECK( es.dmgFlags != 0 );

	memset( &out, 0, sizeof( out ) );
	BG_Q3F_ReadAgentStateEntity( &es, &out );
	CHECK( out.mode == in.mode );
	CHECK( out.classNum == in.classNum );
	CHECK( out.teamNum == in.teamNum );
	CHECK( out.previousClass == in.previousClass );
	CHECK( out.previousTeam == in.previousTeam );
	CHECK( out.disguising == in.disguising );

	// Invis end uses the short visible fade and the high timer half.
	memset( &in, 0, sizeof( in ) );
	in.mode			  = Q3F_AGENT_INVIS | Q3F_AGENT_INVISEND;
	in.invisStartTime = now;
	memset( &packed, 0, sizeof( packed ) );
	BG_Q3F_PackAgentStatePlayer( &packed, &in, now );
	CHECK( ( unsigned )packed.classWeaponTime == ( ( unsigned )Q3F_AGENT_VISIBLE_TIME << 16 ) );
	CHECK( BG_Q3F_UnpackAgentStatePlayer( &packed, now, &out ) );
	CHECK( out.invisStartTime == now );

	// A zero countdown means the phase has already elapsed.  The reconstructed
	// timestamp must be strictly in the past: cg.time can equal the snapshot
	// server time, and a morph end reconstructed as "now" would flash the
	// "Disguising" HUD state back on after the morph completed.
	memset( &in, 0, sizeof( in ) );
	in.mode			= Q3F_AGENT_DISGUISE;
	in.classNum		= Q3F_CLASS_SOLDIER;
	in.teamNum		= Q3F_TEAM_BLUE;
	in.startTime	= now - Q3F_AGENT_MORPH_TIME_BOTH;
	in.morphEndTime = now;
	in.disguising	= DISGUISING_BOTH;
	memset( &packed, 0, sizeof( packed ) );
	BG_Q3F_PackAgentStatePlayer( &packed, &in, now );
	CHECK( ( packed.classWeaponTime & 0xFFFF ) == 0 );
	CHECK( BG_Q3F_UnpackAgentStatePlayer( &packed, now, &out ) );
	CHECK( out.morphEndTime == now - 1 );
	CHECK( out.morphEndTime < now );
	CHECK( out.startTime == now - 1 - Q3F_AGENT_MORPH_TIME_BOTH );

	memset( &in, 0, sizeof( in ) );
	in.mode			  = Q3F_AGENT_INVIS;
	in.invisStartTime = now - Q3F_AGENT_INVISIBLE_TIME;
	memset( &packed, 0, sizeof( packed ) );
	BG_Q3F_PackAgentStatePlayer( &packed, &in, now );
	CHECK( ( ( unsigned )packed.classWeaponTime >> 16 ) == 0 );
	CHECK( BG_Q3F_UnpackAgentStatePlayer( &packed, now, &out ) );
	CHECK( out.invisStartTime + Q3F_AGENT_INVISIBLE_TIME < now );

	BG_Q3F_ClearAgentState( &packed, &es );
	CHECK( ( packed.eFlags & ( EF_Q3F_AGENTMASKS | EF_Q3F_DISGUISE | EF_Q3F_INVISIBLE ) ) == 0 );
	CHECK( packed.nextWeapon == 0 );
	CHECK( packed.teamNum == 0 );
	CHECK( packed.classWeaponTime == 0 );
	CHECK( ( es.eFlags & EF_Q3F_AGENTMASKS ) == 0 );
	CHECK( es.nextWeapon == 0 && es.teamNum == 0 && es.effect1Time == 0 && es.dmgFlags == 0 );
}

int main( void ) {
	printf( "ETF pmove weapon/reload tests\n" );

	printf( "agent state packing\n" );
	TestAgentStatePacking();

	printf( "weapon animation helpers\n" );
	TestWeaponAnimHelpers();
	printf( "reload animation scale\n" );
	TestReloadAnimScale();

	printf( "taunt done flag\n" );
	TestTauntDoneFlag();
	printf( "taunt cooldown\n" );
	TestTauntCooldown();
	printf( "taunt cooldown (long animation)\n" );
	TestTauntCooldownLongAnimation();
	printf( "taunt prediction skip\n" );
	TestTauntPredictionSkip();
	printf( "gesture duration\n" );
	TestGestureDuration();
	printf( "dead does not taunt\n" );
	TestDeadDoesNotTaunt();
	printf( "gesture suppressed by fire\n" );
	TestGestureSuppressedByFire();
	printf( "gesture cancelled by fire\n" );
	TestGestureCancelledByFire();
	printf( "gesture cancelled by weapon swap\n" );
	TestGestureCancelledByWeaponSwap();
	printf( "gesture suppressed by reload\n" );
	TestGestureSuppressedByReload();
	printf( "gesture cancelled by building\n" );
	TestGestureCancelledByBuilding();
	printf( "signal holds pose\n" );
	TestSignalHoldPose();
	printf( "signal tap finishes\n" );
	TestSignalTapFinishes();
	printf( "signal hold repeats wave\n" );
	TestSignalHoldRepeatWave();
	printf( "signal switch while held\n" );
	TestSignalSwitchWhileHeld();

	printf( "freefall does not restart jump anim\n" );
	TestFreefallDoesNotRestartJumpAnim();
	printf( "fire rate (no taunt)\n" );
	TestFireRateNoTaunt();
	printf( "fire rate (taunt held)\n" );
	TestFireRateTauntHeld();
	printf( "fire rate (taunt spammed)\n" );
	TestFireRateTauntSpammed();
	printf( "fire rate (pmove_fixed)\n" );
	TestFireRateFixedPmove();
	printf( "fire rate (pmove_fixed high fps)\n" );
	TestFireRateHighFpsFixed();
	printf( "fire rate (taunt + pmove_fixed high fps)\n" );
	TestFireRateTauntHighFpsFixed();
	printf( "noclip does not fire\n" );
	TestNoclipDoesNotFire();
	printf( "flamethrower water blocks fire\n" );
	TestFlamethrowerWaterBlocksFire();
	printf( "talk suppresses partial-frame input\n" );
	TestTalkSuppressesInputPartialFrames();
	printf( "zero pmove_msec\n" );
	TestZeroPmoveMsec();
	printf( "holdable bounds\n" );
	TestHoldableBounds();
	printf( "clip underflow guard\n" );
	TestClipUnderflowGuard();
	printf( "reload clamps clip\n" );
	TestReloadClampsClip();
	printf( "retflags clear\n" );
	TestRetflagsCleared();
	printf( "reload end retflag\n" );
	TestReloadEndRetflag();
	printf( "reload step time\n" );
	TestReloadStepTime();
	printf( "sniper airborne does not fire\n" );
	TestSniperAirborneDoesNotFire();
	printf( "reload completes\n" );
	TestReloadCompletes();
	printf( "reload animations\n" );
	TestReloadAnimations();
	printf( "interaction animations restore reload\n" );
	TestInteractionAnimRestoresReload();
	printf( "reload interrupted by fire\n" );
	TestReloadInterruptedByFire();
	printf( "reload interrupted by weapon swap\n" );
	TestReloadInterruptedByWeaponSwap();
	printf( "reload request does not leak across weapon swap\n" );
	TestReloadRequestDoesNotLeakAcrossWeaponSwap();
	printf( "reload from empty does not fire\n" );
	TestReloadDoesNotFireWhileEmpty();
	printf( "reload timings\n" );
	TestReloadTimings();

	if ( failures ) {
		printf( "%d test(s) failed\n", failures );
		return 1;
	}

	printf( "all tests passed\n" );
	return 0;
}
