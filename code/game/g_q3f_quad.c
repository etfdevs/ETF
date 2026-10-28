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
**	The team pair is detected from usable spawn points for the current
**	map/gameindex; quad mode disables itself unless exactly two teams exist.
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
	return ( g_quadMode.integer && g_matchState.integer && !level.quadDisabled ) ? qtrue : qfalse;
}

static int G_Q3F_QuadEntityTeam( gentity_t *ent );

static int G_Q3F_QuadCountTeams( int mask ) {
	int t, count = 0;

	for ( t = Q3F_TEAM_RED; t < Q3F_TEAM_SPECTATOR; t++ ) {
		if ( mask & ( 1 << t ) ) {
			count++;
		}
	}
	return count;
}

/*
================
G_Q3F_QuadValidate

Quad mode needs exactly two teams with usable spawn points in the current
map/gameindex. Teams are derived from the spawn entities themselves so maps
that use yellow/green (or non-red/blue) sides work, and so gameindex-specific
spawn state is respected.
================
*/
static qboolean G_Q3F_QuadValidate( void ) {
	gentity_t *ent;
	int		  t, count = 0, allowedMask = 0, spawnMask = 0;
	int		  teams[2] = { Q3F_TEAM_FREE, Q3F_TEAM_FREE };
	char	  names[128] = "";

	// Teams the map/gameindex allows players to join.
	for ( t = Q3F_TEAM_RED; t < Q3F_TEAM_SPECTATOR; t++ ) {
		if ( g_q3f_allowedteams & ( 1 << t ) ) {
			allowedMask |= ( 1 << t );
		}
	}

	// Teams that actually have a usable spawn point for this gameindex.
	for ( ent = g_entities; ent < &g_entities[level.num_entities]; ent++ ) {
		if ( !ent->inuse || !ent->classname ) {
			continue;
		}
		if ( !Q_stricmp( ent->classname, "info_player_deathmatch" ) ||
			 !Q_stricmp( ent->classname, "info_player_targetspawn" ) ) {
			if ( !ent->mapdata || ent->mapdata->state != Q3F_STATE_INACTIVE ) {
				continue;
			}
			t = G_Q3F_QuadEntityTeam( ent );
		} else if ( !Q_stricmp( ent->classname, "team_CTF_redspawn" ) ) {
			t = Q3F_TEAM_RED;
		} else if ( !Q_stricmp( ent->classname, "team_CTF_bluespawn" ) ) {
			t = Q3F_TEAM_BLUE;
		} else {
			continue;
		}

		if ( t != Q3F_TEAM_FREE ) {
			spawnMask |= ( 1 << t );
		}
	}

	for ( t = Q3F_TEAM_RED; t < Q3F_TEAM_SPECTATOR; t++ ) {
		if ( !( allowedMask & ( 1 << t ) ) ) {
			continue;
		}
		if ( count < 2 ) {
			teams[count] = t;
		}
		if ( names[0] ) {
			Q_strcat( names, sizeof( names ), ", " );
		}
		Q_strcat( names, sizeof( names ), g_q3f_teamlist[t].name );
		count++;
	}

	// Quad mode is only meaningful for exactly two teams, and both teams
	// must actually have spawn points in the current gameindex.
	if ( count != 2 || allowedMask != spawnMask ) {
		level.quadDisabled = qtrue;
		level.quadRound	  = 0;
		G_Printf( "Quad mode disabled: map/gameindex allows %i team(s) (%s) and %i have usable spawns; "
				  "exactly 2 matching teams are required.\n",
				  count, names[0] ? names : "none", G_Q3F_QuadCountTeams( spawnMask ) );
		trap_SendServerCommand(
			-1, va( "print \"Quad mode disabled: this map/gameindex does not have exactly 2 active teams.\n\"" ) );
		G_LogPrintf( "Quad: disabled, %i allowed team(s) (%s), spawn mask %i.\n", count, names[0] ? names : "none",
					 spawnMask );
		return qfalse;
	}

	level.quadTeams[0] = teams[0];
	level.quadTeams[1] = teams[1];
	level.quadDisabled = qfalse;
	return qtrue;
}

/*
================
G_Q3F_QuadRequestedAttacker

Returns the team requested by g_quadAttackFirst, or Q3F_TEAM_FREE for auto.
Accepts team names, 1-4, or 0/auto.
================
*/
static int G_Q3F_QuadRequestedAttacker( void ) {
	const char *s = g_quadAttackFirst.string;
	int			t;

	if ( !s || !*s || !Q_stricmp( s, "auto" ) ) {
		return Q3F_TEAM_FREE;
	}

	for ( t = Q3F_TEAM_RED; t < Q3F_TEAM_SPECTATOR; t++ ) {
		if ( !Q_stricmp( s, g_q3f_teamlist[t].name ) ) {
			return t;
		}
	}

	t = Q_atoi( s );
	if ( t > Q3F_TEAM_FREE && t < Q3F_TEAM_SPECTATOR ) {
		return t;
	}

	return Q3F_TEAM_FREE;
}

static int G_Q3F_QuadEntityTeam( gentity_t *ent ) {
	int mask, team;

	if ( !ent->mapdata ) {
		return Q3F_TEAM_FREE;
	}

	mask = ent->mapdata->team;
	for ( team = Q3F_TEAM_RED; team < Q3F_TEAM_SPECTATOR; team++ ) {
		if ( mask == ( 1 << team ) ) {
			return team;
		}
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
G_Q3F_QuadTeamFromName

Matches a leading team name, e.g. groupname "redflag" or "blue_flag".
================
*/
static int G_Q3F_QuadTeamFromName( const char *name ) {
	int t;

	if ( !name || !*name ) {
		return Q3F_TEAM_FREE;
	}

	for ( t = Q3F_TEAM_RED; t < Q3F_TEAM_SPECTATOR; t++ ) {
		const char *teamname = g_q3f_teamlist[t].name;
		int			len		 = strlen( teamname );

		if ( len && !Q_stricmpn( name, teamname, len ) ) {
			return t;
		}
	}
	return Q3F_TEAM_FREE;
}

static int G_Q3F_QuadTeamFromGroupName( const q3f_array_t *groupname ) {
	intptr_t	index = -1;
	q3f_data_t *data;

	if ( !groupname ) {
		return Q3F_TEAM_FREE;
	}

	while ( ( data = G_Q3F_ArrayTraverse( groupname, &index ) ) != NULL ) {
		int team;

		if ( data->type != Q3F_TYPE_STRING || !data->d.strdata ) {
			continue;
		}
		team = G_Q3F_QuadTeamFromName( data->d.strdata );
		if ( team != Q3F_TEAM_FREE ) {
			return team;
		}
	}
	return Q3F_TEAM_FREE;
}

static int G_Q3F_QuadTeamFromModel( const char *model ) {
	if ( !model || !*model ) {
		return Q3F_TEAM_FREE;
	}

	if ( strstr( model, "r_flag" ) || strstr( model, "flag_red" ) || strstr( model, "red_flag" ) ) {
		return Q3F_TEAM_RED;
	}
	if ( strstr( model, "b_flag" ) || strstr( model, "flag_blue" ) || strstr( model, "blue_flag" ) ) {
		return Q3F_TEAM_BLUE;
	}
	if ( strstr( model, "y_flag" ) || strstr( model, "flag_yellow" ) || strstr( model, "yellow_flag" ) ) {
		return Q3F_TEAM_YELLOW;
	}
	if ( strstr( model, "g_flag" ) || strstr( model, "flag_green" ) || strstr( model, "green_flag" ) ) {
		return Q3F_TEAM_GREEN;
	}
	return Q3F_TEAM_FREE;
}

/*
================
G_Q3F_QuadFlagOwnerTeam

In ETF, a flag's mapdata->team is the team allowed to pick it up (the
attacker), not the flag's owner. Derive the owner from the groupname/model,
or by inverting the picker team within the detected quad pair.
================
*/
static int G_Q3F_QuadFlagOwnerTeam( gentity_t *ent ) {
	int owner, picker;

	if ( !ent->mapdata ) {
		return Q3F_TEAM_FREE;
	}

	owner = G_Q3F_QuadTeamFromGroupName( ent->mapdata->groupname );
	if ( owner == Q3F_TEAM_FREE ) {
		owner = G_Q3F_QuadTeamFromModel( ent->model );
	}
	if ( owner == Q3F_TEAM_FREE ) {
		picker = G_Q3F_QuadEntityTeam( ent );
		if ( picker == level.quadTeams[0] ) {
			owner = level.quadTeams[1];
		} else if ( picker == level.quadTeams[1] ) {
			owner = level.quadTeams[0];
		}
	}
	return owner;
}

static int G_Q3F_QuadHudOwnerTeam( gentity_t *ent ) {
	int owner;

	if ( !ent->mapdata ) {
		return Q3F_TEAM_FREE;
	}

	owner = G_Q3F_QuadTeamFromGroupName( ent->mapdata->groupname );
	if ( owner == Q3F_TEAM_FREE ) {
		owner = G_Q3F_QuadEntityTeam( ent );
	}
	return owner;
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
		qboolean isFlag;

		if ( !G_Q3F_QuadIsObjective( ent ) ) {
			continue;
		}

		isFlag = G_Q3F_QuadIsFlag( ent );

		if ( isFlag ) {
			// mapdata->team on a flag is the allowed picker, not its owner.
			int owner = G_Q3F_QuadFlagOwnerTeam( ent );
			G_Q3F_QuadSetVisible( ent, ( owner == defender ) ? qtrue : qfalse );
		} else {
			int owner = G_Q3F_QuadHudOwnerTeam( ent );
			if ( owner == attacker ) {
				G_Q3F_QuadSetVisible( ent, qfalse );
			} else if ( owner == defender ) {
				G_Q3F_QuadSetVisible( ent, qtrue );
			}
		}
	}

	// A flag's HUD icon is not guaranteed to carry the team mask itself, so
	// follow the linked hud_ent as well and drive it from the flag's owner.
	for ( ent = g_entities; ent < &g_entities[level.num_entities]; ent++ ) {
		int owner;

		if ( !ent->inuse || !ent->mapdata || !ent->hud_ent || !ent->hud_ent->inuse ) {
			continue;
		}
		if ( !( ent->mapdata->flags & Q3F_FLAG_CARRYABLE ) ) {
			continue;
		}
		owner = G_Q3F_QuadFlagOwnerTeam( ent );
		G_Q3F_QuadSetVisible( ent->hud_ent, ( owner == defender ) ? qtrue : qfalse );
	}

	G_Q3F_UpdateHUDIcons();
}

static void G_Q3F_QuadSetRound( int round ) {
	int i;
	int previousAttacker;
	int requested;

	if ( round == 1 ) {
		requested = G_Q3F_QuadRequestedAttacker();
		if ( requested == level.quadTeams[0] || requested == level.quadTeams[1] ) {
			level.quadAttacker = requested;
		} else {
			if ( requested != Q3F_TEAM_FREE ) {
				G_Printf( "Quad mode: g_quadAttackFirst '%s' is not enabled on this map; using auto.\n",
						  g_quadAttackFirst.string );
			}
			// Auto: the higher-numbered enabled team attacks the lower one.
			// On red/blue maps this keeps the historical blue-attacks-red default.
			level.quadAttacker = level.quadTeams[1];
		}
		level.quadDefender = ( level.quadAttacker == level.quadTeams[0] ) ? level.quadTeams[1] : level.quadTeams[0];
		level.quadFirstHalfScore = 0;
		level.quadMatchOver		 = qfalse;
		level.teamScores[level.quadTeams[0]] = 0;
		level.teamScores[level.quadTeams[1]] = 0;

		if ( g_timelimit.integer <= 0 ) {
			trap_Cvar_Set( "timelimit", "10" );
			trap_Cvar_Update( &g_timelimit );
			trap_SendServerCommand( -1, "print \"Quad mode: timelimit was 0, using 10 minutes per round.\n\"" );
		}
	} else {
		previousAttacker = level.quadAttacker;
		level.quadAttacker = level.quadDefender;
		level.quadDefender = previousAttacker;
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
									g_q3f_teamlist[level.quadAttacker].name, level.teamScores[level.quadAttacker],
									level.teamScores[level.quadDefender], g_q3f_teamlist[level.quadDefender].name,
									( g_quadHalftime.integer > 0 ? g_quadHalftime.integer : 1 ) ) );
	G_LogPrintf( "Quad: halftime. %s %i - %i %s. Round 2 attackers: %s.\n", g_q3f_teamlist[level.quadAttacker].name,
				 level.teamScores[level.quadAttacker], level.teamScores[level.quadDefender],
				 g_q3f_teamlist[level.quadDefender].name, g_q3f_teamlist[level.quadDefender].name );
}

void G_Q3F_QuadEndMatch( const char *reason ) {
	char result[256];
	int	 attackScore = level.teamScores[level.quadAttacker];
	int	 defendScore = level.teamScores[level.quadDefender];

	if ( !G_Q3F_QuadEnabled() || level.quadMatchOver ) {
		return;
	}

	level.quadMatchOver = qtrue;

	if ( attackScore > defendScore ) {
		Com_sprintf( result, sizeof( result ), "%s^7 win the quad match %i - %i",
					 g_q3f_teamlist[level.quadAttacker].name, attackScore, defendScore );
	} else if ( defendScore > attackScore ) {
		Com_sprintf( result, sizeof( result ), "%s^7 win the quad match %i - %i",
					 g_q3f_teamlist[level.quadDefender].name, defendScore, attackScore );
	} else {
		Com_sprintf( result, sizeof( result ), "The quad match is a draw at %i - %i", attackScore, defendScore );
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
		// Refuse to start rounds on maps that do not enable exactly two teams.
		if ( !G_Q3F_QuadValidate() ) {
			return;
		}
		G_Q3F_QuadSetRound( 1 );
		return;
	}

	if ( level.quadRound == 2 && level.teamScores[level.quadAttacker] > level.quadFirstHalfScore ) {
		G_Q3F_QuadEndMatch( "Second half score beaten." );
	}
}
