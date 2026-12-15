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
#include "g_q3f_flag.h"

qboolean G_Q3F_QuadEnabled( void ) {
	return ( g_quadMode.integer && g_matchState.integer && !level.quadDisabled ) ? qtrue : qfalse;
}

static qboolean G_Q3F_QuadIsPrematchState( int state ) {
	switch ( state ) {
		case MATCH_STATE_WAITING:
		case MATCH_STATE_READYUP:
		case MATCH_STATE_WARMUP:
		case MATCH_STATE_PREPARE:
			return qtrue;
		default:
			return qfalse;
	}
}

static int G_Q3F_QuadEffectiveType( const gentity_t *ent ) {
	if ( ent->s.eType == ET_INVISIBLE && ent->mapdata && ent->mapdata->origetype != -1 ) {
		return ent->mapdata->origetype;
	}
	return ent->s.eType;
}

/*
================
G_Q3F_MatchInPrematch

Ready-up / warmup / prepare states. Players are spawned but the map must not
be changed by objectives, buttons or player damage.
================
*/
qboolean G_Q3F_MatchInPrematch( void ) {
	return ( g_quadMode.integer && ( G_Q3F_QuadIsPrematchState( g_matchState.integer ) || level.quadStarting ) )
			   ? qtrue
			   : qfalse;
}

qboolean G_Q3F_MatchInBreak( void ) {
	return ( G_Q3F_MatchInPrematch() || ( g_quadMode.integer && level.quadHalftime ) ) ? qtrue : qfalse;
}

typedef struct prematchSnapshot_s {
	gentity_t	 *ent;
	int			  spawnIndex;
	entityState_t s;
	vec3_t		  currentOrigin, currentAngles;
	vec3_t		  mins, maxs;
	int			  contents, svFlags, ownerNum, singleClient;
	int			  moverState, nextThink;
	void ( *think )( gentity_t * );
	gentity_t *activator, *parent;
	intptr_t   health;
	qboolean   takeDamage;
	intptr_t   count;
	int		   soundLoop;
	int		   hudTimerEnd;
	qboolean   hudTimerActive;

	qboolean   hadMapData;
	int		   mapState, mapWait, mapOrigType, mapTeam, mapOwnerTeam;
	int		   mapStateChangeTime, mapStateChangeCount;
	gentity_t *mapLastTriggerer;

	q3f_keypairarray_t		  *spawnVars; // only filled if the entity is freed
	qboolean				   freed;
	qboolean				   freedQuadHidden;
	int						   freedQuadOwnerTeam;
	struct prematchSnapshot_s *next;
} prematchSnapshot_t;

static qboolean G_Q3F_PrematchJournalActive( void ) {
	return ( G_Q3F_MatchInBreak() && !level.prematchRestoring && !level.spawning ) ? qtrue : qfalse;
}

static qboolean G_Q3F_PrematchJournalable( gentity_t *ent ) {
	if ( !ent || !ent->inuse || ent->client || ent->spawnIndex <= 0 ) {
		return qfalse;
	}

	switch ( G_Q3F_QuadEffectiveType( ent ) ) {
		case ET_MISSILE:
		case ET_Q3F_GRENADE:
		case ET_Q3F_SENTRY:
		case ET_Q3F_SUPPLYSTATION:
		case ET_Q3F_CORPSE:
		case ET_Q3F_AGENTDATA:
		case ET_Q3F_SCANNERDATA:
		case ET_Q3F_TELEPORTTRANSITION:
			return qfalse;
		default:
			return qtrue;
	}
}

/*
================
G_Q3F_PrematchJournalRecord

Capture a map entity's baseline before prematch/halftime play changes it.
================
*/
void G_Q3F_PrematchJournalRecord( gentity_t *ent ) {
	prematchSnapshot_t *snap;

	if ( !G_Q3F_PrematchJournalActive() || !G_Q3F_PrematchJournalable( ent ) ) {
		return;
	}

	for ( snap = ( prematchSnapshot_t * )level.prematchJournal; snap; snap = snap->next ) {
		if ( snap->ent == ent ) {
			return;
		}
	}

	snap = G_Alloc( sizeof( *snap ) );
	memset( snap, 0, sizeof( *snap ) );

	snap->ent		 = ent;
	snap->spawnIndex = ent->spawnIndex;
	snap->s			 = ent->s;

	VectorCopy( ent->r.currentOrigin, snap->currentOrigin );
	VectorCopy( ent->r.currentAngles, snap->currentAngles );
	VectorCopy( ent->r.mins, snap->mins );
	VectorCopy( ent->r.maxs, snap->maxs );
	snap->contents	   = ent->r.contents;
	snap->svFlags	   = ent->r.svFlags;
	snap->ownerNum	   = ent->r.ownerNum;
	snap->singleClient = ent->r.singleClient;

	snap->activator		 = ent->activator;
	snap->parent		 = ent->parent;
	snap->health		 = ent->health;
	snap->takeDamage	 = ent->takedamage;
	snap->moverState	 = ent->moverState;
	snap->nextThink		 = ent->nextthink;
	snap->think			 = ent->think;
	snap->soundLoop		 = ent->soundLoop;
	snap->count			 = ent->count;
	snap->hudTimerEnd	 = ent->hudTimerEnd;
	snap->hudTimerActive = ent->hudTimerActive;

	if ( ent->mapdata ) {
		snap->hadMapData		  = qtrue;
		snap->mapState			  = ent->mapdata->state;
		snap->mapWait			  = ent->mapdata->waittime;
		snap->mapOrigType		  = ent->mapdata->origetype;
		snap->mapTeam			  = ent->mapdata->team;
		snap->mapOwnerTeam		  = ent->mapdata->ownerteam;
		snap->mapStateChangeTime  = ent->mapdata->statechangetime;
		snap->mapStateChangeCount = ent->mapdata->statechangecount;
		snap->mapLastTriggerer	  = ent->mapdata->lastTriggerer;
	}

	snap->next			  = ( prematchSnapshot_t * )level.prematchJournal;
	level.prematchJournal = snap;
}

/*
================
G_Q3F_PrematchJournalFree

Remember spawn vars when a map entity is destroyed so it can be recreated.
================
*/
void G_Q3F_PrematchJournalFree( gentity_t *ent ) {
	prematchSnapshot_t *snap;

	if ( !G_Q3F_PrematchJournalActive() || !G_Q3F_PrematchJournalable( ent ) ) {
		return;
	}

	G_Q3F_PrematchJournalRecord( ent );

	for ( snap = ( prematchSnapshot_t * )level.prematchJournal; snap; snap = snap->next ) {
		if ( snap->ent != ent ) {
			continue;
		}
		if ( snap->freed ) {
			return;
		}
		snap->freed = qtrue;
		if ( ent->mapdata ) {
			snap->freedQuadHidden	 = ent->mapdata->quadHidden;
			snap->freedQuadOwnerTeam = ent->mapdata->quadOwnerTeam;
			if ( ent->mapdata->spawVars ) {
				snap->spawnVars = G_Q3F_KeyPairArrayCopy( ent->mapdata->spawVars );
			}
		}
		return;
	}
}

static void G_Q3F_PrematchApplySnapshot( const prematchSnapshot_t *snap ) {
	gentity_t *ent = snap->ent;

	ent->s = snap->s;
	VectorCopy( snap->currentOrigin, ent->r.currentOrigin );
	VectorCopy( snap->currentAngles, ent->r.currentAngles );
	VectorCopy( snap->mins, ent->r.mins );
	VectorCopy( snap->maxs, ent->r.maxs );
	ent->r.contents		= snap->contents;
	ent->r.svFlags		= snap->svFlags;
	ent->r.ownerNum		= snap->ownerNum;
	ent->r.singleClient = snap->singleClient;

	ent->activator		= snap->activator;
	ent->parent			= snap->parent;
	ent->health			= snap->health;
	ent->takedamage		= snap->takeDamage;
	ent->moverState		= snap->moverState;
	ent->nextthink		= snap->nextThink;
	ent->think			= snap->think;
	ent->soundLoop		= snap->soundLoop;
	ent->count			= snap->count;
	ent->hudTimerEnd	= snap->hudTimerEnd;
	ent->hudTimerActive = snap->hudTimerActive;

	if ( ent->mapdata && snap->hadMapData ) {
		ent->mapdata->state			   = snap->mapState;
		ent->mapdata->waittime		   = snap->mapWait;
		ent->mapdata->origetype		   = snap->mapOrigType;
		ent->mapdata->team			   = snap->mapTeam;
		ent->mapdata->ownerteam		   = snap->mapOwnerTeam;
		ent->mapdata->statechangetime  = snap->mapStateChangeTime;
		ent->mapdata->statechangecount = snap->mapStateChangeCount;
		ent->mapdata->lastTriggerer	   = snap->mapLastTriggerer;
	}

	if ( G_Q3F_QuadEffectiveType( ent ) == ET_Q3F_HUD ) {
		G_Q3F_UpdateHUD( ent );
	}
	trap_LinkEntity( ent );
}

/*
================
G_Q3F_PrematchJournalRestore

Restore every changed map entity to its captured baseline. Runtime entities
are intentionally not part of this list; they are swept separately.
================
*/
qboolean G_Q3F_PrematchJournalRestore( void ) {
	prematchSnapshot_t *snap, *next;
	qboolean			clean = qtrue;

	for ( snap = ( prematchSnapshot_t * )level.prematchJournal; snap; snap = next ) {
		gentity_t *ent = snap->ent;

		next = snap->next;

		if ( ent->inuse && ent->spawnIndex == snap->spawnIndex ) {
			G_Q3F_PrematchApplySnapshot( snap );
		} else if ( snap->freed ) {
			if ( !snap->spawnVars || !G_Q3F_PrematchRecreateFromSpawnVars( ent, snap->spawnVars, snap->spawnIndex ) ) {
				clean = qfalse;
			} else {
				if ( ent->mapdata ) {
					ent->mapdata->quadHidden	= snap->freedQuadHidden;
					ent->mapdata->quadOwnerTeam = snap->freedQuadOwnerTeam;
				}
				G_Q3F_PrematchApplySnapshot( snap );
			}
		} else {
			clean = qfalse;
		}

		if ( snap->spawnVars ) {
			G_Q3F_KeyPairArrayDestroy( snap->spawnVars );
		}
		G_Free( snap );
	}

	level.prematchJournal = NULL;
	G_Q3F_HUDTimersLinkAll( qfalse );
	return clean;
}

/*
================
G_Q3F_PrematchTriggerAllowed

Allow all map interactions during prematch/halftime except carryable flags and
target_command (map/nextmap/intermission/ceasefire). Scoring is blocked by the
match-state guards; changed map entities are restored by the prematch journal.
================
*/
qboolean G_Q3F_PrematchTriggerAllowed( gentity_t *ent ) {
	if ( !ent ) {
		return qfalse;
	}

	if ( ent->mapdata && ( ent->mapdata->flags & Q3F_FLAG_CARRYABLE ) ) {
		return qfalse;
	}

	// The only entity that can bypass the round system with global commands.
	if ( ent->classname && !Q_stricmp( ent->classname, "target_command" ) ) {
		return qfalse;
	}

	return qtrue;
}

/*
================
G_Q3F_QuadIsMoverResetable

Doors/rotating doors/buttons can be snapped back to their initial mover state
with MatchTeam(), which is much safer than recreating their trigger entities.
================
*/
qboolean G_Q3F_QuadIsMoverResetable( gentity_t *ent ) {
	if ( !ent || !ent->inuse || ent->s.eType != ET_MOVER || !ent->classname ) {
		return qfalse;
	}

	return ( !Q_stricmp( ent->classname, "func_door" ) || !Q_stricmp( ent->classname, "func_door_rotating" ) ||
			 !Q_stricmp( ent->classname, "func_button" ) )
			   ? qtrue
			   : qfalse;
}

/*
================
G_Q3F_QuadIsResetableMapEnt

Breakable map entities that are snapshotted so they can be recreated at round
start. Requires the entity's spawn vars to have been captured in
G_SpawnGEntityFromSpawnVars().
================
*/
qboolean G_Q3F_QuadIsResetableMapEnt( gentity_t *ent ) {
	if ( !ent || !ent->inuse || !ent->mapdata || ent->client ) {
		return qfalse;
	}

	if ( ent->takedamage || ent->health > 0 || ( ent->mapdata->flags & Q3F_FLAG_SHOOTABLE ) ) {
		return qtrue;
	}

	return qfalse;
}

static void G_Q3F_QuadSetRound( int round );

static int G_Q3F_QuadEntityTeam( gentity_t *ent );
static int G_Q3F_QuadFlagOwnerTeam( gentity_t *ent );
static int G_Q3F_QuadHudOwnerTeam( gentity_t *ent );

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
	int		   t, count = 0, allowedMask = 0, spawnMask = 0;
	int		   teams[2]	 = { Q3F_TEAM_FREE, Q3F_TEAM_FREE };
	int		   flagCount = 0, hudCount = 0, flagIndex = 0, hudIndex = 0;
	int		   goalCount = 0, goalIndex = 0;
	int		   resetCount = 0, resetIndex = 0;
	int		   unresolvedOwners = 0;
	char	   names[128]		= "";

	if ( level.quadValidated ) {
		return level.quadDisabled ? qfalse : qtrue;
	}

	// Teams the map/gameindex allows players to join.
	for ( t = Q3F_TEAM_RED; t < Q3F_TEAM_SPECTATOR; t++ ) {
		if ( g_q3f_allowedteams & ( 1 << t ) ) {
			allowedMask |= ( 1 << t );
		}
	}

	// Single scan: usable spawn teams plus the objective entity counts.
	for ( ent = g_entities; ent < &g_entities[level.num_entities]; ent++ ) {
		if ( !ent->inuse ) {
			continue;
		}

		if ( ent->classname ) {
			if ( !Q_stricmp( ent->classname, "info_player_deathmatch" ) ||
				 !Q_stricmp( ent->classname, "info_player_targetspawn" ) ) {
				if ( ( ent->flags & FL_WARMUP_ONLY ) || !ent->mapdata || ent->mapdata->state != Q3F_STATE_INACTIVE ) {
					continue;
				}
				t = G_Q3F_QuadEntityTeam( ent );
				if ( t != Q3F_TEAM_FREE ) {
					spawnMask |= ( 1 << t );
				}
			} else if ( !Q_stricmp( ent->classname, "team_CTF_redspawn" ) ) {
				spawnMask |= ( 1 << Q3F_TEAM_RED );
			} else if ( !Q_stricmp( ent->classname, "team_CTF_bluespawn" ) ) {
				spawnMask |= ( 1 << Q3F_TEAM_BLUE );
			}
		}

		if ( ent->mapdata && G_Q3F_QuadEffectiveType( ent ) == ET_Q3F_GOAL &&
			 ( ent->mapdata->flags & Q3F_FLAG_CARRYABLE ) ) {
			flagCount++;
		} else if ( ent->mapdata && G_Q3F_QuadEffectiveType( ent ) == ET_Q3F_GOAL ) {
			goalCount++;
		} else if ( ent->mapdata && G_Q3F_QuadEffectiveType( ent ) == ET_Q3F_HUD ) {
			hudCount++;
		}

		if ( G_Q3F_QuadIsMoverResetable( ent ) ||
			 ( ent->mapdata && ent->mapdata->spawVars && G_Q3F_QuadIsResetableMapEnt( ent ) ) ) {
			resetCount++;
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
		level.quadValidated = qtrue;
		level.quadDisabled	= qtrue;
		level.quadRound		= 0;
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

	level.quadFlags		= flagCount ? G_Alloc( sizeof( gentity_t * ) * flagCount ) : NULL;
	level.quadHuds		= hudCount ? G_Alloc( sizeof( gentity_t * ) * hudCount ) : NULL;
	level.quadGoals		= goalCount ? G_Alloc( sizeof( gentity_t * ) * goalCount ) : NULL;
	level.quadResetEnts = resetCount ? G_Alloc( sizeof( gentity_t * ) * resetCount ) : NULL;

	// Second scan fills the cached objective lists and their owners once.
	for ( ent = g_entities; ent < &g_entities[level.num_entities]; ent++ ) {
		if ( !ent->inuse ) {
			continue;
		}

		if ( ent->mapdata && G_Q3F_QuadEffectiveType( ent ) == ET_Q3F_GOAL &&
			 ( ent->mapdata->flags & Q3F_FLAG_CARRYABLE ) ) {
			ent->mapdata->quadOwnerTeam = G_Q3F_QuadFlagOwnerTeam( ent );
			if ( ent->mapdata->quadOwnerTeam == Q3F_TEAM_FREE ) {
				unresolvedOwners++;
			}
			if ( flagIndex < flagCount ) {
				level.quadFlags[flagIndex++] = ent;
			}
		} else if ( ent->mapdata && G_Q3F_QuadEffectiveType( ent ) == ET_Q3F_GOAL ) {
			if ( goalIndex < goalCount ) {
				level.quadGoals[goalIndex++] = ent;
			}
		} else if ( ent->mapdata && G_Q3F_QuadEffectiveType( ent ) == ET_Q3F_HUD ) {
			ent->mapdata->quadOwnerTeam = G_Q3F_QuadHudOwnerTeam( ent );
			if ( ent->mapdata->quadOwnerTeam == Q3F_TEAM_FREE ) {
				unresolvedOwners++;
			}
			if ( hudIndex < hudCount ) {
				level.quadHuds[hudIndex++] = ent;
			}
		}

		if ( G_Q3F_QuadIsMoverResetable( ent ) ||
			 ( ent->mapdata && ent->mapdata->spawVars && G_Q3F_QuadIsResetableMapEnt( ent ) ) ) {
			if ( resetIndex < resetCount ) {
				level.quadResetEnts[resetIndex++] = ent;
			}
		}
	}

	level.quadFlagCount	 = flagIndex;
	level.quadHudCount	 = hudIndex;
	level.quadGoalCount	 = goalIndex;
	level.quadResetCount = resetIndex;
	level.quadValidated	 = qtrue;
	level.quadDisabled	 = qfalse;

	G_Printf( "Quad mode: teams %s vs %s, %i flags, %i goals, %i HUD icons, %i map resets.\n",
			  g_q3f_teamlist[teams[0]].name, g_q3f_teamlist[teams[1]].name, level.quadFlagCount, level.quadGoalCount,
			  level.quadHudCount, level.quadResetCount );
	if ( unresolvedOwners ) {
		G_Printf( "Quad mode: warning: %i flag/HUD icon(s) have no detectable owner team and stay hidden.\n",
				  unresolvedOwners );
	}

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

	if ( !mapdata ) {
		return;
	}
	if ( visible && !mapdata->quadHidden && ent->s.eType != ET_INVISIBLE ) {
		return;
	}
	if ( !visible && mapdata->quadHidden && ent->s.eType == ET_INVISIBLE ) {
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

	if ( G_Q3F_QuadEffectiveType( ent ) == ET_Q3F_HUD ) {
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
	int i;

	for ( i = 0; i < level.quadFlagCount; i++ ) {
		gentity_t *ent = level.quadFlags[i];

		if ( !ent || !ent->inuse || !ent->mapdata || !( ent->mapdata->flags & Q3F_FLAG_CARRYABLE ) ) {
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

	// Goalinfos (backpacks, objective triggers) are reset by state only; no
	// entity recreation is needed for them.
	for ( i = 0; i < level.quadGoalCount; i++ ) {
		gentity_t *ent = level.quadGoals[i];

		if ( !ent || !ent->inuse || !ent->mapdata ) {
			continue;
		}
		if ( ent->mapdata->state == Q3F_STATE_INACTIVE ) {
			continue;
		}
		G_Q3F_QuadForceState( ent, Q3F_STATE_INACTIVE );
	}
}

static void G_Q3F_QuadApplyObjectives( int attacker, int defender ) {
	int		   i;
	gentity_t *ent;

	G_Q3F_QuadResetObjectives();

	// Flags: mapdata->team is the allowed picker; visibility follows the
	// cached owner team from validation.
	for ( i = 0; i < level.quadFlagCount; i++ ) {
		ent = level.quadFlags[i];
		if ( !ent || !ent->inuse || !ent->mapdata || !( ent->mapdata->flags & Q3F_FLAG_CARRYABLE ) ) {
			continue;
		}
		G_Q3F_QuadSetVisible( ent, ( ent->mapdata->quadOwnerTeam == defender ) ? qtrue : qfalse );
	}

	for ( i = 0; i < level.quadHudCount; i++ ) {
		ent = level.quadHuds[i];
		if ( !ent || !ent->inuse || !ent->mapdata ) {
			continue;
		}
		if ( ent->mapdata->quadOwnerTeam == attacker ) {
			G_Q3F_QuadSetVisible( ent, qfalse );
		} else if ( ent->mapdata->quadOwnerTeam == defender ) {
			G_Q3F_QuadSetVisible( ent, qtrue );
		}
	}

	// A flag's HUD icon is not guaranteed to carry the team mask itself, so
	// drive the linked hud_ent from the flag's cached owner.
	for ( i = 0; i < level.quadFlagCount; i++ ) {
		ent = level.quadFlags[i];
		if ( !ent || !ent->inuse || !ent->mapdata || !( ent->mapdata->flags & Q3F_FLAG_CARRYABLE ) || !ent->hud_ent ||
			 !ent->hud_ent->inuse ) {
			continue;
		}
		G_Q3F_QuadSetVisible( ent->hud_ent, ( ent->mapdata->quadOwnerTeam == defender ) ? qtrue : qfalse );
	}

	G_Q3F_UpdateHUDIcons();
}

static void G_Q3F_QuadResetClientPenalties( void ) {
	int i;

	for ( i = 0; i < level.maxclients; i++ ) {
		gentity_t *ent = &g_entities[i];
		int		   team;

		if ( !ent->inuse || !ent->client || ent->client->pers.connected != CON_CONNECTED ) {
			continue;
		}

		ent->client->sess.teamKillHeat	   = 0;
		ent->client->sess.lastTeamKillTime = 0;
		ent->client->sess.allyKill		   = 0;
		ent->client->sess.enemyKill		   = 0;
		ent->client->sess.teamKillWarn	   = qfalse;

		team = ent->client->sess.sessionTeam;
		if ( team > Q3F_TEAM_FREE && team < Q3F_TEAM_SPECTATOR ) {
			ent->client->sess.lives = ( g_q3f_teamlist[team].maxlives >= 0 ) ? g_q3f_teamlist[team].maxlives : -1;
		}
	}
}

static void G_Q3F_QuadResetClientStats( void ) {
	int i;

	for ( i = 0; i < level.maxclients; i++ ) {
		gentity_t *ent = &g_entities[i];

		if ( !ent->inuse || !ent->client || ent->client->pers.connected != CON_CONNECTED ) {
			continue;
		}
		memset( &ent->client->pers.stats, 0, sizeof( ent->client->pers.stats ) );
		ent->client->ps.persistant[PERS_SCORE] = 0;
		ent->client->pers.goal_time			   = 0;
	}

	G_Q3F_QuadResetClientPenalties();
}

/*
================
G_Q3F_QuadCleanupClients

Use the existing per-class cleanup paths so buildables, charges and
projectiles do not leak from prematch into round 1.
================
*/
static void G_Q3F_QuadCleanupClients( void ) {
	int i;

	for ( i = 0; i < level.maxclients; i++ ) {
		gentity_t			*ent = &g_entities[i];
		g_q3f_playerclass_t *cls;

		if ( !ent->inuse || !ent->client || ent->client->pers.connected != CON_CONNECTED ) {
			continue;
		}

		G_Q3F_DropAllFlags( ent, qtrue, qtrue );
		G_Q3F_Global_Death_Cleanup( ent );

		cls = G_Q3F_GetClass( &ent->client->ps );
		if ( cls ) {
			if ( cls->DeathCleanup ) {
				cls->DeathCleanup( ent );
			}
			if ( ent->client->ps.persistant[PERS_CURRCLASS] == Q3F_CLASS_ENGINEER ) {
				// Round setup removes leftover buildables quietly in
				// G_Q3F_QuadCleanupRuntime instead of reporting them destroyed.
				ent->client->sentry		   = NULL;
				ent->client->supplystation = NULL;
			} else if ( cls->EndClass ) {
				cls->EndClass( ent );
			}
		}
		G_Q3F_GenericEndCleanup( ent );
		G_Q3F_FreeClientAmmoBoxes( ent->client );
	}
}

/*
================
G_Q3F_QuadResetMapEntities

Recreate doors/buttons/breakables from their captured spawn vars. This is the
same path target_reset uses. Best effort: only entities snapshotted at spawn
and only while g_quadMapReset is enabled.
================
*/
static void G_Q3F_QuadResetMapEntities( void ) {
	int i;

	if ( !g_quadMapReset.integer ) {
		return;
	}

	for ( i = 0; i < level.quadResetCount; i++ ) {
		gentity_t	  *ent = level.quadResetEnts[i];
		q3f_keypair_t *kp;
		intptr_t	   index		= -1;
		qboolean	   hasResetable = qfalse;

		if ( !ent || !ent->inuse ) {
			continue;
		}

		// Doors/buttons: snap the whole mover team back to its initial state.
		if ( G_Q3F_QuadIsMoverResetable( ent ) ) {
			gentity_t *slave;

			MatchTeam( ent, MOVER_POS1, level.time );
			for ( slave = ent; slave; slave = slave->teamchain ) {
				slave->nextthink   = 0; // drop any pending open/close think
				slave->s.loopSound = 0;
			}
			continue;
		}

		if ( !ent->mapdata || !ent->mapdata->spawVars || !G_Q3F_QuadIsResetableMapEnt( ent ) ) {
			continue;
		}

		while ( ( kp = G_Q3F_KeyPairArrayTraverse( ent->mapdata->spawVars, &index ) ) != NULL ) {
			if ( kp->key && !Q_stricmp( kp->key, "resetable" ) ) {
				hasResetable = qtrue;
				break;
			}
		}

		// Recreated entities must keep the resetable marker so their spawn
		// vars are captured again for the next round.
		if ( !hasResetable ) {
			G_Q3F_KeyPairArrayAdd( ent->mapdata->spawVars, "resetable", Q3F_TYPE_STRING, 0, ( intptr_t )"1" );
		}

		{
			qboolean quadHidden	   = ent->mapdata->quadHidden;
			int		 quadOwnerTeam = ent->mapdata->quadOwnerTeam;

			G_Q3F_KillAndRecreateEntity( ent );
			if ( ent->inuse && ent->mapdata ) {
				ent->mapdata->quadHidden	= quadHidden;
				ent->mapdata->quadOwnerTeam = quadOwnerTeam;
			}
		}
	}
}

static void G_Q3F_QuadFreeRuntimeEntity( gentity_t *ent ) {
	void ( *freefn )( gentity_t * );

	if ( !ent || !ent->inuse ) {
		return;
	}

	if ( ent->s.eType == ET_Q3F_SENTRY && ent->parent && ent->parent->client && ent->parent->client->sentry == ent ) {
		ent->parent->client->sentry = NULL;
	} else if ( ent->s.eType == ET_Q3F_SUPPLYSTATION && ent->parent && ent->parent->client &&
				ent->parent->client->supplystation == ent ) {
		ent->parent->client->supplystation = NULL;
	}
	if ( ent->s.eType == ET_Q3F_SENTRY && ent->target_ent && ent->target_ent->inuse ) {
		G_FreeEntity( ent->target_ent );
		ent->target_ent = NULL;
	}

	// Clear the callback first: some cleanup callbacks free the entity
	// themselves, and others (e.g. G_Q3F_FreeAmmoBox) expect ownership state
	// to still be intact when they run.
	freefn	  = ent->free;
	ent->free = NULL;
	if ( freefn ) {
		freefn( ent );
	}
	if ( ent->inuse ) {
		G_FreeEntity( ent );
	}
}

/*
================
G_Q3F_QuadCleanupRuntime

Runtime entities are never journaled. Remove leftover prematch projectiles,
grenades, buildables and dropped items so the round starts clean. Map-placed
entities have spawnIndex > 0 and are skipped.
================
*/
static void G_Q3F_QuadCleanupRuntime( void ) {
	int i;

	for ( i = 0; i < level.num_entities; i++ ) {
		gentity_t *ent = &g_entities[i];

		if ( !ent->inuse || ent->spawnIndex > 0 ) {
			continue;
		}

		if ( ent->s.eType == ET_ITEM && ( ent->flags & FL_DROPPED_ITEM ) ) {
			G_Q3F_QuadFreeRuntimeEntity( ent );
		} else if ( ent->s.eType == ET_MISSILE || ent->s.eType == ET_Q3F_GRENADE ) {
			G_Q3F_QuadFreeRuntimeEntity( ent );
		} else if ( ent->s.eType == ET_Q3F_SENTRY || ent->s.eType == ET_Q3F_SUPPLYSTATION ) {
			G_Q3F_QuadFreeRuntimeEntity( ent );
		}
	}
}

static void G_Q3F_QuadFreeWarmupSpawns( void ) {
	int i;

	for ( i = 0; i < level.num_entities; i++ ) {
		gentity_t *ent = &g_entities[i];

		if ( !ent->inuse || !( ent->flags & FL_WARMUP_ONLY ) || !ent->classname ) {
			continue;
		}
		if ( !Q_stricmp( ent->classname, "info_player_deathmatch" ) ||
			 !Q_stricmp( ent->classname, "info_player_targetspawn" ) ) {
			G_FreeEntity( ent );
		}
	}
}

static void G_Q3F_QuadSetRound( int round ) {
	int i;
	int previousAttacker;
	int requested;

	level.quadStarting		= qtrue;
	level.prematchRestoring = qtrue;

	if ( !G_Q3F_PrematchJournalRestore() ) {
		G_Printf( "Quad mode: prematch journal could not fully restore the map; continuing best-effort.\n" );
	}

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
		level.quadFirstHalfScore			 = 0;
		level.quadSecondHalfStartScore		 = 0;
		level.quadMatchOver					 = qfalse;
		level.teamScores[level.quadTeams[0]] = 0;
		level.teamScores[level.quadTeams[1]] = 0;
		level.teamFrags[level.quadTeams[0]]	 = 0;
		level.teamFrags[level.quadTeams[1]]	 = 0;

		if ( g_timelimit.integer <= 0 ) {
			trap_Cvar_Set( "timelimit", "10" );
			trap_Cvar_Update( &g_timelimit );
			trap_SendServerCommand( -1, "print \"Quad mode: timelimit was 0, using 10 minutes per round.\n\"" );
		}
	} else {
		previousAttacker			   = level.quadAttacker;
		level.quadAttacker			   = level.quadDefender;
		level.quadDefender			   = previousAttacker;
		level.quadSecondHalfStartScore = level.teamScores[level.quadAttacker];
	}

	// Prematch cleanup happens before switching the state to PLAYING so the
	// prematch damage guard covers any cleanup explosions.
	G_Q3F_QuadCleanupClients();

	if ( round == 1 ) {
		G_Q3F_QuadResetClientStats();
		G_Q3F_QuadFreeWarmupSpawns();
	} else {
		G_Q3F_QuadResetClientPenalties();
	}
	G_Q3F_QuadCleanupRuntime();
	G_Q3F_QuadResetMapEntities();
	G_Q3F_HUDTimersLinkAll( qtrue );

	level.quadRound		  = round;
	level.quadHalftime	  = qfalse;
	level.quadHalftimeEnd = 0;
	level.warmupTime	  = 0;
	trap_SetConfigstring( CS_WARMUP, "" );

	level.intermissiontime	 = 0;
	level.intermissionQueued = 0;
	level.readyToExit		 = qfalse;
	level.exitTime			 = 0;
	trap_SetConfigstring( CS_INTERMISSION, "0" );

	level.quadStarting = qfalse;
	G_SetMatchState( MATCH_STATE_PLAYING );

	level.startTime = level.time;
	trap_SetConfigstring( CS_LEVEL_START_TIME, va( "%i", level.startTime ) );

	// Fresh spawns for the round: prematch positions are not carried over.
	for ( i = 0; i < level.maxclients; i++ ) {
		gentity_t *ent = &g_entities[i];

		if ( !ent->inuse || !ent->client ) {
			continue;
		}
		if ( ent->client->pers.connected != CON_CONNECTED ) {
			continue;
		}
		ClientSpawn( ent );
	}

	CalculateRanks();

	G_Q3F_QuadApplyObjectives( level.quadAttacker, level.quadDefender );

	level.quadStarting		= qfalse;
	level.prematchRestoring = qfalse;

	trap_SendServerCommand( -1,
							va( "cp \"Quad round %i\n%s^7 attacks %s^7\n\"", round,
								g_q3f_teamlist[level.quadAttacker].name, g_q3f_teamlist[level.quadDefender].name ) );
	G_LogPrintf( "Quad: round %i started, %s attacks %s.\n", round, g_q3f_teamlist[level.quadAttacker].name,
				 g_q3f_teamlist[level.quadDefender].name );
}

void G_Q3F_QuadStartMatch( void ) {
	if ( !g_quadMode.integer || level.quadRound ) {
		return;
	}

	// Validate first; if this map has no usable two-team setup, fall through
	// to a normal match instead of trying to run rounds.
	if ( !G_Q3F_QuadValidate() ) {
		level.prematchRestoring = qtrue;
		if ( !G_Q3F_PrematchJournalRestore() ) {
			G_Printf( "Quad mode: prematch journal could not fully restore the map; continuing best-effort.\n" );
		}
		level.prematchRestoring = qfalse;
		G_SetMatchState( MATCH_STATE_PLAYING );
		G_Q3F_RestartMap();
		return;
	}

	G_Q3F_QuadSetRound( 1 );
}

void G_Q3F_QuadHalftime( void ) {
	if ( !G_Q3F_QuadEnabled() || level.quadRound != 1 || level.quadHalftime ) {
		return;
	}

	level.quadFirstHalfScore = level.teamScores[level.quadAttacker];
	level.quadHalftime		 = qtrue;
	level.quadHalftimeEnd	 = level.time + ( g_quadHalftime.integer > 0 ? g_quadHalftime.integer : 1 ) * 1000;

	G_SetMatchState( MATCH_STATE_HALFTIME );

	// No intermission state: players stay spawned and can move/class-change
	// during the break. Clean up round-1 buildables/flag carries, then let
	// the journal handle any map state they touch.
	level.intermissiontime	 = 0;
	level.intermissionQueued = 0;
	level.readyToExit		 = qfalse;
	trap_SetConfigstring( CS_INTERMISSION, "0" );
	trap_SetConfigstring( CS_WARMUP, va( "%i", level.quadHalftimeEnd ) );

	// End-of-round cleanup is part of the transition, not break play: do not
	// journal its map side effects as if players had caused them during the break.
	level.prematchRestoring = qtrue;
	G_Q3F_QuadCleanupClients();
	G_Q3F_QuadCleanupRuntime();
	level.prematchRestoring = qfalse;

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
		// Wait out a map_restart; the normal warmup path starts rounds in
		// G_Q3F_QuadStartMatch() instead.
		if ( g_restarted.integer ) {
			return;
		}
		// Refuse to start rounds on maps that do not enable exactly two teams.
		// Validation also caches the objective lists, so only do it once.
		if ( !level.quadValidated && !G_Q3F_QuadValidate() ) {
			return;
		}
		G_Q3F_QuadSetRound( 1 );
		return;
	}

	if ( level.quadRound == 2 &&
		 ( level.teamScores[level.quadAttacker] - level.quadSecondHalfStartScore ) > level.quadFirstHalfScore ) {
		G_Q3F_QuadEndMatch( "Second half score beaten." );
	}
}
