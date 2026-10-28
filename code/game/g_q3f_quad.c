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

/*
**	g_q3f_quad.c
**
**	Quad mode: two-round attack/defend match support.
**
**	Round 1: the configured team attacks, the other team defends. Only the
**	defending team's flag and HUD icons are active.
**	At halftime the attack and defence roles swap (no player team changes),
**	the flag being attacked switches to the other team and scores carry over.
**	Round 2 can end early once the new attackers have beaten the first half
**	attacker's score. Otherwise the combined team scores decide the match.
*/

#include "g_local.h"
#include "g_q3f_mapents.h"
#include "g_q3f_playerclass.h"
#include "g_q3f_quad.h"
#include "g_q3f_team.h"

qboolean G_Q3F_QuadEnabled( void ) {
	return ( g_quadMode.integer && g_matchState.integer ) ? qtrue : qfalse;
}

static int G_Q3F_QuadOtherTeam( int team ) {
	if ( team == Q3F_TEAM_RED ) {
		return Q3F_TEAM_BLUE;
	}
	if ( team == Q3F_TEAM_BLUE ) {
		return Q3F_TEAM_RED;
	}
	return Q3F_TEAM_FREE;
}

static int G_Q3F_QuadEntityTeam( gentity_t *ent ) {
	int mask;

	if ( !ent->mapdata ) {
		return Q3F_TEAM_FREE;
	}

	mask = ent->mapdata->team;
	if ( mask == ( 1 << Q3F_TEAM_RED ) ) {
		return Q3F_TEAM_RED;
	}
	if ( mask == ( 1 << Q3F_TEAM_BLUE ) ) {
		return Q3F_TEAM_BLUE;
	}
	return Q3F_TEAM_FREE;
}

static qboolean G_Q3F_QuadIsFlag( gentity_t *ent ) {
	int eType;

	if ( !ent->inuse || !ent->mapdata ) {
		return qfalse;
	}
	eType = ent->s.eType;
	if ( ent->mapdata->quadHidden && ent->mapdata->origetype != -1 ) {
		eType = ent->mapdata->origetype;
	}
	return ( eType == ET_Q3F_GOAL && ( ent->mapdata->flags & Q3F_FLAG_CARRYABLE ) ) ? qtrue : qfalse;
}

static qboolean G_Q3F_QuadIsObjective( gentity_t *ent ) {
	int eType;

	if ( !ent->inuse || !ent->mapdata ) {
		return qfalse;
	}

	eType = ent->s.eType;
	if ( ent->mapdata->quadHidden && ent->mapdata->origetype != -1 ) {
		eType = ent->mapdata->origetype;
	}

	// Only the carryable flags and their HUD icons belong to a round's
	// objective set. Goalinfos/capture points stay untouched so the active
	// flag can still be scored.
	if ( eType == ET_Q3F_HUD ) {
		return qtrue;
	}
	if ( eType == ET_Q3F_GOAL && ( ent->mapdata->flags & Q3F_FLAG_CARRYABLE ) ) {
		return qtrue;
	}
	return qfalse;
}
/*
================
G_Q3F_QuadForceState

Map entities refuse to change state during a ceasefire. Quad round setup has
to happen regardless, so briefly lift the ceasefire flag for the trigger.
================
*/
static void G_Q3F_QuadForceState( gentity_t *ent, int state ) {
	qboolean ceasefire = level.ceaseFire;

	level.ceaseFire = qfalse;
	G_Q3F_TriggerEntity( ent, NULL, state, NULL, qtrue );
	level.ceaseFire = ceasefire;
}

static void G_Q3F_QuadSetVisible( gentity_t *ent, qboolean visible ) {
	q3f_mapent_t *mapdata = ent->mapdata;

	if ( !mapdata || mapdata->quadHidden == ( visible ? qfalse : qtrue ) ) {
		return;
	}

	if ( visible ) {
		G_Q3F_QuadForceState( ent, Q3F_STATE_INACTIVE );
		if ( !ent->inuse ) {
			return;
		}
		ent->mapdata->quadHidden = qfalse;
	} else {
		if ( mapdata->state == Q3F_STATE_CARRIED ) {
			G_Q3F_QuadForceState( ent, Q3F_STATE_ACTIVE );
			if ( !ent->inuse ) {
				return;
			}
		}
		G_Q3F_QuadForceState( ent, Q3F_STATE_INVISIBLE );
		if ( !ent->inuse ) {
			return;
		}
		ent->mapdata->quadHidden = qtrue;
	}

	if ( ent->s.eType == ET_Q3F_HUD || ( ent->mapdata->quadHidden && ent->mapdata->origetype == ET_Q3F_HUD ) ) {
		G_Q3F_UpdateHUD( ent );
	}
}

/*
================
G_Q3F_QuadResetObjectives

Return every flag/goalinfo to its base and clear any carried/dropped state
before the next round's objective set is made visible.
================
*/
static void G_Q3F_QuadResetObjectives( void ) {
	gentity_t *ent;

	for ( ent = g_entities; ent < &g_entities[level.num_entities]; ent++ ) {
		if ( !G_Q3F_QuadIsFlag( ent ) ) {
			continue;
		}
		if ( ent->mapdata->state == Q3F_STATE_INACTIVE && !ent->mapdata->quadHidden ) {
			continue;
		}
		G_Q3F_QuadForceState( ent, Q3F_STATE_INACTIVE );
		if ( !ent->inuse ) {
			continue;
		}
		ent->mapdata->quadHidden = qfalse;
	}
}

static void G_Q3F_QuadApplyObjectives( int attacker, int defender ) {
	gentity_t *ent;

	G_Q3F_QuadResetObjectives();

	for ( ent = g_entities; ent < &g_entities[level.num_entities]; ent++ ) {
		int		 team;
		qboolean isFlag;

		if ( !G_Q3F_QuadIsObjective( ent ) ) {
			continue;
		}

		isFlag = G_Q3F_QuadIsFlag( ent );
		team   = G_Q3F_QuadEntityTeam( ent );

		if ( isFlag ) {
			// Only the defending team's flag is part of this round.
			G_Q3F_QuadSetVisible( ent, ( team == defender ) ? qtrue : qfalse );
		} else if ( team == attacker ) {
			G_Q3F_QuadSetVisible( ent, qfalse );
		} else if ( team == defender ) {
			G_Q3F_QuadSetVisible( ent, qtrue );
		}
	}

	// A flag's HUD icon is not guaranteed to carry the team mask itself, so
	// follow the linked hud_ent as well.
	for ( ent = g_entities; ent < &g_entities[level.num_entities]; ent++ ) {
		int team;

		if ( !ent->inuse || !ent->mapdata || !ent->hud_ent || !ent->hud_ent->inuse ) {
			continue;
		}
		if ( !( ent->mapdata->flags & Q3F_FLAG_CARRYABLE ) ) {
			continue;
		}
		team = G_Q3F_QuadEntityTeam( ent );
		G_Q3F_QuadSetVisible( ent->hud_ent, ( team == defender ) ? qtrue : qfalse );
	}

	G_Q3F_UpdateHUDIcons();
}

static void G_Q3F_QuadSetRound( int round ) {
	int i;
	int previousAttacker;

	if ( round == 1 ) {
		level.quadAttacker		  = g_quadAttackFirst.integer;
		if ( level.quadAttacker != Q3F_TEAM_RED && level.quadAttacker != Q3F_TEAM_BLUE ) {
			level.quadAttacker = Q3F_TEAM_BLUE;
		}
		level.quadDefender		  = G_Q3F_QuadOtherTeam( level.quadAttacker );
		level.quadFirstHalfScore  = 0;
		level.quadMatchOver		  = qfalse;
		level.teamScores[Q3F_TEAM_RED]  = 0;
		level.teamScores[Q3F_TEAM_BLUE] = 0;

		if ( g_q3f_allowedteams & ( ( 1 << Q3F_TEAM_YELLOW ) | ( 1 << Q3F_TEAM_GREEN ) ) ) {
			G_Printf( "Quad mode: only red and blue teams are supported.\n" );
		}

		if ( g_timelimit.integer <= 0 ) {
			trap_Cvar_Set( "timelimit", "10" );
			trap_Cvar_Update( &g_timelimit );
			trap_SendServerCommand( -1, "print \"Quad mode: timelimit was 0, using 10 minutes per round.\n\"" );
		}
	} else {
		previousAttacker		  = level.quadAttacker;
		level.quadAttacker		  = level.quadDefender;
		level.quadDefender		  = previousAttacker;
	}

	level.quadRound		 = round;
	level.quadHalftime	 = qfalse;
	level.quadHalftimeEnd = 0;
	level.warmupTime	 = 0;
	trap_SetConfigstring( CS_WARMUP, "" );

	level.intermissiontime = 0;
	level.intermissionQueued = 0;
	level.readyToExit	   = qfalse;
	level.exitTime		   = 0;
	trap_SetConfigstring( CS_INTERMISSION, "0" );

	G_SetMatchState( MATCH_STATE_PLAYING );

	level.startTime = level.time;
	trap_SetConfigstring( CS_LEVEL_START_TIME, va( "%i", level.startTime ) );

	if ( round == 1 ) {
		CalculateRanks();
	}

	if ( round == 2 ) {
		for ( i = 0; i < level.maxclients; i++ ) {
			gentity_t *ent = &g_entities[i];

			if ( !ent->inuse || !ent->client ) {
				continue;
			}
			if ( ent->client->pers.connected != CON_CONNECTED ) {
				continue;
			}
			// Halftime put everyone into the intermission state, so respawn
			// both teams and spectators fresh for the second half.
			ClientSpawn( ent );
		}
	}

	G_Q3F_QuadApplyObjectives( level.quadAttacker, level.quadDefender );

	trap_SendServerCommand( -1, va( "cp \"Quad round %i\n%s^7 attacks %s^7\n\"", round,
									g_q3f_teamlist[level.quadAttacker].name,
									g_q3f_teamlist[level.quadDefender].name ) );
	G_LogPrintf( "Quad: round %i started, %s attacks %s.\n", round, g_q3f_teamlist[level.quadAttacker].name,
				 g_q3f_teamlist[level.quadDefender].name );
}

void G_Q3F_QuadHalftime( void ) {
	if ( !G_Q3F_QuadEnabled() || level.quadRound != 1 || level.quadHalftime ) {
		return;
	}

	level.quadFirstHalfScore = level.teamScores[level.quadAttacker];
	level.quadHalftime		 = qtrue;
	level.quadHalftimeEnd	 = level.time + ( g_quadHalftime.integer > 0 ? g_quadHalftime.integer : 1 ) * 1000;

	G_SetMatchState( MATCH_STATE_HALFTIME );
	BeginIntermission();
	trap_SetConfigstring( CS_INTERMISSION, va( "%i", level.time ) );
	trap_SetConfigstring( CS_WARMUP, va( "%i", level.quadHalftimeEnd ) );

	trap_SendServerCommand( -1, va( "cp \"HALFTIME\n%s^7 %i - %i %s^7\nRound 2 in %i seconds\n\"",
									g_q3f_teamlist[Q3F_TEAM_RED].name, level.teamScores[Q3F_TEAM_RED],
									level.teamScores[Q3F_TEAM_BLUE], g_q3f_teamlist[Q3F_TEAM_BLUE].name,
									( g_quadHalftime.integer > 0 ? g_quadHalftime.integer : 1 ) ) );
	G_LogPrintf( "Quad: halftime. %s %i - %i %s. Round 2 attackers: %s.\n", g_q3f_teamlist[Q3F_TEAM_RED].name,
				 level.teamScores[Q3F_TEAM_RED], level.teamScores[Q3F_TEAM_BLUE], g_q3f_teamlist[Q3F_TEAM_BLUE].name,
				 g_q3f_teamlist[level.quadDefender].name );
}

void G_Q3F_QuadEndMatch( const char *reason ) {
	char result[256];
	int	 red  = level.teamScores[Q3F_TEAM_RED];
	int	 blue = level.teamScores[Q3F_TEAM_BLUE];

	if ( !G_Q3F_QuadEnabled() || level.quadMatchOver ) {
		return;
	}

	level.quadMatchOver = qtrue;

	if ( red > blue ) {
		Com_sprintf( result, sizeof( result ), "%s^7 win the quad match %i - %i", g_q3f_teamlist[Q3F_TEAM_RED].name, red,
					 blue );
	} else if ( blue > red ) {
		Com_sprintf( result, sizeof( result ), "%s^7 win the quad match %i - %i", g_q3f_teamlist[Q3F_TEAM_BLUE].name, blue,
					 red );
	} else {
		Com_sprintf( result, sizeof( result ), "The quad match is a draw at %i - %i", red, blue );
	}

	trap_SendServerCommand( -1, va( "cp \"%s\n\"", result ) );
	G_LogPrintf( "Quad: match over. %s (%s)\n", result, reason );

	trap_SetConfigstring( CS_WARMUP, "" );
	LogExit( reason );
}

void G_Q3F_QuadRoundTimeUp( void ) {
	if ( !G_Q3F_QuadEnabled() ) {
		return;
	}

	if ( level.quadRound == 1 && !level.quadHalftime ) {
		G_Q3F_QuadHalftime();
	} else if ( level.quadRound == 2 ) {
		G_Q3F_QuadEndMatch( "Timelimit hit." );
	}
}

void G_Q3F_QuadThink( void ) {
	if ( !G_Q3F_QuadEnabled() || level.quadMatchOver ) {
		return;
	}

	if ( level.quadHalftime ) {
		if ( level.time >= level.quadHalftimeEnd ) {
			G_Q3F_QuadSetRound( 2 );
		}
		return;
	}

	if ( g_matchState.integer != MATCH_STATE_PLAYING ) {
		return;
	}

	if ( level.quadRound == 0 ) {
		// Wait for the map_restart that follows the warmup countdown.
		if ( g_restarted.integer ) {
			return;
		}
		G_Q3F_QuadSetRound( 1 );
		return;
	}

	if ( level.quadRound == 2 && level.teamScores[level.quadAttacker] > level.quadFirstHalfScore ) {
		G_Q3F_QuadEndMatch( "Second half score beaten." );
	}
}
