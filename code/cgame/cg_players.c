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

// cg_players.c -- handle the media and animation for player entities
#include "cg_local.h"
#include "../game/bg_q3f_playerclass.h"
#include "../game/bg_q3f_weapon.h"

const char *cg_customSoundNames[MAX_CUSTOM_SOUNDS] = {
	"*death1.wav",	 "*death2.wav",	   "*death3.wav",	"*jump1.wav",  "*pain25_1.wav", "*pain50_1.wav",
	"*pain75_1.wav", "*pain100_1.wav", "*falling1.wav", "*gasp.wav",   "*drown.wav",	"*fall1.wav",
	"*taunt.wav",	 "*drown1.wav",	   "*drown2.wav",	"*drown3.wav", "*drown4.wav",	"*burn1.wav",
	"*burn2.wav",	 "*burn3.wav",	   "*burn4.wav",	"*burn.wav",
};

/*
================
CG_CustomSound
================
*/
sfxHandle_t CG_CustomSound( int clientNum, const char *soundName ) {
	clientInfo_t	   *ci;
	bg_q3f_agentstate_t agentState;
	int					i;

	if ( !soundName || !*soundName ) {
		return ( 0 );
	}

	if ( soundName[0] != '*' ) {
		return trap_S_RegisterSound( soundName, qfalse );
	}

	if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		clientNum = 0;
	}
	ci = &cgs.clientinfo[clientNum];

	for ( i = 0; i < MAX_CUSTOM_SOUNDS && cg_customSoundNames[i]; i++ ) {
		if ( !strcmp( soundName, cg_customSoundNames[i] ) ) {
			// RR2DO2: disguised sounds
			if ( CG_Q3F_GetAgentStateForClientNum( clientNum, &agentState ) &&
				 CG_Q3F_IsValidPlayerClass( agentState.classNum ) ) {
				return cgs.media.soundcache[agentState.classNum][i];
			} else {
				return cgs.media.soundcache[ci->cls][i];
			}
			// RR2DO2
		}
	}

	CG_Error( "Unknown custom sound: %s", soundName );
	return 0;
}

/*
=============================================================================

CLIENT INFO

=============================================================================
*/

/*
==================
CG_Q3F_IsValidPlayerClass

Returns qtrue for a real playable class index.  Q3F_CLASS_NULL and values
outside the class tables are rejected.
==================
*/
qboolean CG_Q3F_IsValidPlayerClass( int classNum ) { return classNum > Q3F_CLASS_NULL && classNum < Q3F_CLASS_MAX; }

/*
==================
CG_Q3F_IsValidTeam

Returns qtrue for the playable team range used by the class colour tables.
==================
*/
static qboolean CG_Q3F_IsValidTeam( int teamNum ) { return teamNum >= Q3F_TEAM_RED && teamNum <= Q3F_TEAM_GREEN; }

/*
==================
CG_Q3F_GetGasOverride

Returns qtrue when the local player's gas hallucination should replace this
entity's appearance.  When requested, classNum/teamNum receive the validated
hallucinated class/team (0 if unavailable).
==================
*/
qboolean CG_Q3F_GetGasOverride( const centity_t *cent, int *classNum, int *teamNum ) {
	int clientNum;

	if ( classNum ) {
		*classNum = 0;
	}
	if ( teamNum ) {
		*teamNum = 0;
	}

	if ( !cg.snap || !cg.gasEndTime || cent->currentState.eType == ET_Q3F_CORPSE ) {
		return qfalse;
	}

	clientNum = cent->currentState.number;
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS || clientNum == cg.snap->ps.clientNum ) {
		return qfalse;
	}

	if ( !CG_Q3F_IsValidPlayerClass( cg.gasPlayerClass[clientNum] ) ) {
		return qfalse;
	}

	if ( classNum ) {
		*classNum = cg.gasPlayerClass[clientNum];
	}
	if ( teamNum && CG_Q3F_IsValidTeam( cg.gasPlayerTeam[clientNum] ) ) {
		*teamNum = cg.gasPlayerTeam[clientNum];
	}

	return qtrue;
}

/*
==================
CG_IsFirstPersonView

Returns qtrue when the main view is first person (not third person, fly-by,
or a second refdef).
==================
*/
qboolean CG_IsFirstPersonView( void ) {
	return !cg.renderingThirdPerson && !cg.renderingFlyBy && !cg.rendering2ndRefDef;
}

/*
==================
CG_IsFirstPersonSelf

Returns qtrue when this entity is the local player being rendered in first
person.  Mirrors/third-person/fly-by views return qfalse.
==================
*/
qboolean CG_IsFirstPersonSelf( const centity_t *cent ) {
	return cg.snap && cent->currentState.number == cg.snap->ps.clientNum && CG_IsFirstPersonView();
}

qhandle_t *CG_Q3F_LegsModel( int classNum ) { return ( &cgs.media.modelcache[classNum][0] ); }

qhandle_t *CG_Q3F_TorsoModel( int classNum ) { return ( &cgs.media.modelcache[classNum][1] ); }

qhandle_t *CG_Q3F_HeadModel( int classNum ) { return ( &cgs.media.modelcache[classNum][2] ); }

qhandle_t *CG_Q3F_LegsSkin( int classNum ) { return ( &cgs.media.skincache[classNum][0] ); }

qhandle_t *CG_Q3F_TorsoSkin( int classNum ) { return ( &cgs.media.skincache[classNum][1] ); }

qhandle_t *CG_Q3F_ModelIcon( int classNum ) { return ( &cgs.media.modeliconcache[classNum] ); }

F2RDef_t *CG_Q3F_LegsF2RScript( int classNum ) { return ( cgs.media.f2rcache[classNum][0] ); }

F2RDef_t *CG_Q3F_TorsoF2RScript( int classNum ) { return ( cgs.media.f2rcache[classNum][1] ); }

byte *CG_Q3F_LegsColour( int classNum, int teamNum ) {
	return ( &cgs.media.skincolours[classNum][teamNum - Q3F_TEAM_RED][0][0] );
}

byte *CG_Q3F_TorsoColour( int classNum, int teamNum ) {
	return ( &cgs.media.skincolours[classNum][teamNum - Q3F_TEAM_RED][1][0] );
}

byte *CG_Q3F_HeadColour( int classNum, int teamNum ) {
	return ( &cgs.media.skincolours[classNum][teamNum - Q3F_TEAM_RED][2][0] );
}

/*
==========================
CG_Q3F_RegisterPlayerClass
==========================
*/
qboolean CG_Q3F_RegisterClassModels( int classNum ) {
	qboolean			  noErrors = qtrue;
	bg_q3f_playerclass_t *cls;
	char				  filename[MAX_QPATH], f2rname[MAX_QPATH];
	int					  skinColourHandle;

	cls = bg_q3f_classlist[classNum];

	//
	// Load models - F2R automatically loads the animation data
	//

	// Load legs
	Com_sprintf( filename, sizeof( filename ), "models/classes/%s/lower.md3", cls->commandstring );
	cgs.media.modelcache[classNum][0] = trap_R_RegisterModel( filename );
	if ( !cgs.media.modelcache[classNum][0] ) {
		Com_Printf( "^3Leg model load failure: %s\n", filename );
		noErrors = qfalse;
	} else {
		// Find F2RDef_t belonging to this model
		cgs.media.f2rcache[classNum][0] = F2R_GetForModel( cgs.media.modelcache[classNum][0] );
		if ( !cgs.media.f2rcache[classNum][0] ) {
			COM_StripExtension( filename, f2rname, sizeof( f2rname ) );
			Q_strcat( f2rname, sizeof( f2rname ), ".f2r" );
			Com_Printf( "^3Leg model F2R load failure: %s\n", f2rname );
			noErrors = qfalse;
		}
	}

	// Load torso
	Com_sprintf( filename, sizeof( filename ), "models/classes/%s/upper.md3", cls->commandstring );
	cgs.media.modelcache[classNum][1] = trap_R_RegisterModel( filename );
	if ( !cgs.media.modelcache[classNum][1] ) {
		Com_Printf( "^3Torso model load failure: %s\n", filename );
		noErrors = qfalse;
	} else {
		// Find F2RDef_t belonging to this model
		cgs.media.f2rcache[classNum][1] = F2R_GetForModel( cgs.media.modelcache[classNum][1] );
		if ( !cgs.media.f2rcache[classNum][1] ) {
			COM_StripExtension( filename, f2rname, sizeof( f2rname ) );
			Q_strcat( f2rname, sizeof( f2rname ), ".f2r" );
			Com_Printf( "^3Torso model F2R load failure: %s\n", f2rname );
			noErrors = qfalse;
		}
	}

	// Load head
	Com_sprintf( filename, sizeof( filename ), "models/classes/%s/head.md3", cls->commandstring );
	cgs.media.modelcache[classNum][2] = trap_R_RegisterModel( filename );
	if ( !cgs.media.modelcache[classNum][2] ) {
		Com_Printf( "^3Head model load failure: %s\n", filename );
		noErrors = qfalse;
	}

	//
	// Load skins
	//

	// Load legs skin
	// Com_sprintf( filename, sizeof( filename ), "models/classes/%s/lower%s.skin", cls->commandstring, (
	// r_vertexLight.integer ? "_vertex" : "" ) );
	Com_sprintf( filename, sizeof( filename ),
				 r_loresskins.integer ? "models/classes/%s/lower_lores.skin" : "models/classes/%s/lower.skin",
				 cls->commandstring );
	cgs.media.skincache[classNum][0] = trap_R_RegisterSkin( filename );
	if ( !cgs.media.skincache[classNum][0] ) {
		Com_Printf( "^3Leg skin load failure: %s\n", filename );
		noErrors = qfalse;
	}

	// Load torso skin
	// Com_sprintf( filename, sizeof( filename ), "models/classes/%s/upper%s.skin", cls->commandstring, (
	// r_vertexLight.integer ? "_vertex" : "" ) );
	Com_sprintf( filename, sizeof( filename ),
				 r_loresskins.integer ? "models/classes/%s/upper_lores.skin" : "models/classes/%s/upper.skin",
				 cls->commandstring );
	cgs.media.skincache[classNum][1] = trap_R_RegisterSkin( filename );
	if ( !cgs.media.skincache[classNum][1] ) {
		Com_Printf( "^3Torso skin load failure: %s\n", filename );
		noErrors = qfalse;
	}

	// Load head skin
	/*Com_sprintf( filename, sizeof( filename ), "models/classes/%s/head%s.skin", cls->commandstring, (
	r_vertexLight.integer ? "_vertex" : "" ) ); cgs.media.skincache[classNum][2] = trap_R_RegisterSkin( filename ); if(
	!cgs.media.skincache[classNum][2] ) { Com_Printf( "^3Head skin load failure: %s\n", filename ); noErrors = qfalse;
	}*/

	//
	// Load icon
	//

	Com_sprintf( filename, sizeof( filename ), "models/classes/%s/icon.tga", cls->commandstring );
	cgs.media.modeliconcache[classNum] = trap_R_RegisterShaderNoMip( filename );
	if ( !cgs.media.modeliconcache[classNum] ) {
		Com_Printf( "^3Model icon load failure: %s\n", filename );
		noErrors = qfalse;
	}

	//
	// Load team colours
	//
	Com_sprintf( filename, sizeof( filename ), "models/classes/%s/skin.colours", cls->commandstring );
	if ( ( skinColourHandle = trap_PC_LoadSource( filename ) ) != NULL_FILE ) {
		pc_token_t token;
		int		   i, j, teamNum;

		for ( teamNum = 0; teamNum < 4 && noErrors; teamNum++ ) {
			for ( i = 0; i < 3 && noErrors; i++ ) {
				for ( j = 0; j < 3 && noErrors; j++ ) {
					if ( !trap_PC_ReadToken( skinColourHandle, &token ) ) {
						Com_Printf( "^3Skin colour load failure: %s\n", filename );
						noErrors = qfalse;
					} else {
						if ( token.intvalue > 255 ) {
							token.intvalue = 255;
						} else if ( token.intvalue < 0 ) {
							token.intvalue = 0;
						}
						cgs.media.skincolours[classNum][teamNum][i][j] = ( byte )token.intvalue;
					}
				}
			}
		}

		trap_PC_FreeSource( skinColourHandle );
	} else {
		Com_Printf( "^3Skin colour load failure: %s\n", filename );
		noErrors = qfalse;
	}

	return ( noErrors );
}

qboolean CG_Q3F_RegisterClassSounds( int classNum ) {
	qboolean			  noErrors = qtrue;
	bg_q3f_playerclass_t *cls;
	char				  filename[MAX_QPATH];
	int					  i;

	cls = bg_q3f_classlist[classNum];

	//
	// Load sounds
	//

	// Load player sounds
	for ( i = 0; i < MAX_CUSTOM_SOUNDS; i++ ) {
		const char *s;

		s = cg_customSoundNames[i];
		if ( !s ) {
			break;
		}

		Com_sprintf( filename, sizeof( filename ), "sound/classes/%s/%s", cls->commandstring, s + 1 );
		cgs.media.soundcache[classNum][i] = trap_S_RegisterSound( filename, qfalse );
		if ( !cgs.media.soundcache[classNum][i] ) {
			// Com_Printf( "^3Sound load failure: %s\n", filename );
			noErrors = qfalse;
		}
	}

	// Load the player's name sound
	if ( cls->sound[0] && *cls->sound[0] ) {
		cgs.media.classnamesounds[classNum][0] = trap_S_RegisterSound( cls->sound[0], qtrue );
		if ( !cgs.media.classnamesounds[classNum][0] ) {
			noErrors = qfalse;
		}
	}
	if ( cls->sound[1] && *cls->sound[1] ) {
		cgs.media.classnamesounds[classNum][1] = trap_S_RegisterSound( cls->sound[1], qtrue );
		if ( !cgs.media.classnamesounds[classNum][1] ) {
			noErrors = qfalse;
		}
	}

	return ( noErrors );
}

/*
====================
CG_ColorFromString
====================
*/
/*static void CG_ColorFromString( const char *v, vec3_t color ) {
	int val;

	VectorClear( color );

	val = Q_atoi( v );

	if ( val < 1 || val > 7 ) {
		VectorSet( color, 1, 1, 1 );
		return;
	}

	if ( val & 1 ) {
		color[2] = 1.0f;
	}
	if ( val & 2 ) {
		color[1] = 1.0f;
	}
	if ( val & 4 ) {
		color[0] = 1.0f;
	}
}*/

/*
===================
CG_LoadClientInfo

Load it now, taking the disk hits.
This will usually be deferred to a safe time
===================
*/
/*static void CG_LoadClientInfo(int clientNum) {
	int i;

	// reset any existing players and bodies, because they might be in bad
	// frames for this new model
	for ( i = 0 ; i < MAX_GENTITIES ; i++ ) {
		if ( cg_entities[i].currentState.clientNum == clientNum && cg_entities[i].currentState.eType == ET_PLAYER ) {
			CG_ResetPlayerEntity( &cg_entities[i] );
		}
	}
}*/

/*
======================
CG_NewClientInfo
======================
*/
qboolean CG_Q3F_IsSpectator( const playerState_t *ps );
void	 CG_NewClientInfo( int clientNum ) {
	clientInfo_t *ci;
	clientInfo_t  newInfo;
	const char	 *configstring;
	const char	 *v;

	ci = &cgs.clientinfo[clientNum];

	configstring = CG_ConfigString( clientNum + CS_PLAYERS );
	if ( !configstring[0] ) {
		memset( ci, 0, sizeof( *ci ) );
		return; // player just left
	}

	// build into a temp buffer so the defer checks can use
	// the old value
	memset( &newInfo, 0, sizeof( newInfo ) );

	// isolate the player's name
	v = Info_ValueForKey( configstring, "n" );
	Q_strncpyz( newInfo.name, v, sizeof( newInfo.name ) );
	BG_cleanName( v, newInfo.cleanname, sizeof( newInfo.name ), qfalse );

	// team
	v			 = Info_ValueForKey( configstring, "t" );
	newInfo.team = Q_atoi( v );

	// Golliwog: class
	v			= Info_ValueForKey( configstring, "cls" );
	newInfo.cls = Q_atoi( v );

	// djbob: gender
	v			   = Info_ValueForKey( configstring, "g" );
	newInfo.gender = Q_atoi( v );

	// Ensiform: shoutcaster
	v					= Info_ValueForKey( configstring, "sc" );
	newInfo.shoutcaster = Q_atoi( v ) != 0;

	// CG_LoadClientInfo( clientNum );

	// replace whatever was there with the new one
	newInfo.infoValid = qtrue;
	*ci				  = newInfo;

	// Update on immediate info change
	if ( cg.snap && cg.snap->ps.clientNum == clientNum /*&& cgDC.playerClass != newInfo.cls */ ) {
		char pclass[25];

		pclass[0]		 = '\0';
		cgDC.playerClass = 0;
		// Use the actual playerstate values rather than clientinfo/userinfo.
		// During a forced respawn the clientinfo can still be the old spectator
		// entry, and EF_Q3F_NOSPAWN only means "waiting for a spawn point" (#6).
		if ( cg.snap->ps.persistant[PERS_TEAM] == Q3F_TEAM_SPECTATOR ||
			 cg.snap->ps.persistant[PERS_CURRCLASS] == Q3F_CLASS_NULL ) {
			cgDC.playerClass = CLASS_SPECTATOR;
			strcpy( pclass, "spectator" );
		} else {
			switch ( cg.snap->ps.persistant[PERS_CURRCLASS] ) {
				case Q3F_CLASS_RECON:
					cgDC.playerClass = CLASS_RECON;
					strcpy( pclass, "recon" );
					break;
				case Q3F_CLASS_SNIPER:
					cgDC.playerClass = CLASS_SNIPER;
					strcpy( pclass, "sniper" );
					break;
				case Q3F_CLASS_SOLDIER:
					cgDC.playerClass = CLASS_SOLDIER;
					strcpy( pclass, "soldier" );
					break;
				case Q3F_CLASS_GRENADIER:
					cgDC.playerClass = CLASS_GRENADIER;
					strcpy( pclass, "grenadier" );
					break;
				case Q3F_CLASS_PARAMEDIC:
					cgDC.playerClass = CLASS_PARAMEDIC;
					strcpy( pclass, "paramedic" );
					break;
				case Q3F_CLASS_MINIGUNNER:
					cgDC.playerClass = CLASS_MINIGUNNER;
					strcpy( pclass, "minigunner" );
					break;
				case Q3F_CLASS_FLAMETROOPER:
					cgDC.playerClass = CLASS_FLAMETROOPER;
					strcpy( pclass, "flametrooper" );
					break;
				case Q3F_CLASS_AGENT:
					cgDC.playerClass = CLASS_AGENT;
					strcpy( pclass, "agent" );
					break;
				case Q3F_CLASS_ENGINEER:
					cgDC.playerClass = CLASS_ENGINEER;
					strcpy( pclass, "engineer" );
					break;
				case Q3F_CLASS_CIVILIAN:
					cgDC.playerClass = CLASS_CIVILIAN;
					strcpy( pclass, "civilian" );
					break;
				case Q3F_CLASS_NULL:
					cgDC.playerClass = CLASS_SPECTATOR;
					strcpy( pclass, "spectator" );
					break;
			}
		}
		trap_Cvar_Set( "ui_currentclass", pclass );
#ifdef _DEBUG
		CG_Printf( BOX_PRINT_MODE_CHAT, "ui_currentclass = %s (File: %s, Line: %i)\n", pclass, RELATIVE_FILENAME,
				   __LINE__ );
#endif
	}

	// RR2DO2
	// InitFlames( ci );
}

/*
=============================================================================

PLAYER ANIMATION

=============================================================================
*/

/*
==================
CG_Q3F_FindLegacyAgentData

Compatibility lookup for demos and servers recorded before agent state moved
onto the player entity.  This is the only remaining ET_Q3F_AGENTDATA scan in
cgame; callers should use CG_Q3F_GetAgentState* instead.
==================
*/
static qboolean CG_Q3F_FindLegacyAgentData( int clientNum, bg_q3f_agentstate_t *agentState ) {
	int i;

	for ( i = 0; i < MAX_GENTITIES; i++ ) {
		const entityState_t *es = &cg_entities[i].currentState;

		if ( es->eType == ET_Q3F_AGENTDATA && cg_entities[i].currentValid && es->otherEntityNum == clientNum ) {
			memset( agentState, 0, sizeof( *agentState ) );
			agentState->mode		   = es->modelindex2 & ( Q3F_AGENT_DISGUISEMASK | Q3F_AGENT_INVISMASK );
			agentState->classNum	   = es->torsoAnim;
			agentState->teamNum		   = es->weapon;
			agentState->startTime	   = es->time;
			agentState->morphEndTime   = es->time2;
			agentState->invisStartTime = es->origin2[0];
			agentState->previousClass  = es->legsAnim;
			agentState->previousTeam   = es->frame;
			agentState->disguising	   = es->otherEntityNum2;
			return qtrue;
		}
	}

	return qfalse;
}

/*
==================
CG_Q3F_GetAgentStateForEntity

Fetch the agent disguise/invisibility state for a player entity.  The owning
client receives a compact form through playerState_t; remote players carry the
full state on their entity.  Old servers/demos still emit a separate
ET_Q3F_AGENTDATA entity, so fall back to that when the new state is absent.
==================
*/
qboolean CG_Q3F_GetAgentStateForEntity( const centity_t *cent, bg_q3f_agentstate_t *agentState ) {
	if ( !cent || !agentState ) {
		return qfalse;
	}

	if ( cg.snap && cent->currentState.number == cg.snap->ps.clientNum &&
		 !( cg.snap->ps.pm_flags & ( PMF_FOLLOW | PMF_CHASE ) ) ) {
		if ( BG_Q3F_UnpackAgentStatePlayer( &cg.snap->ps, cg.snap->serverTime, agentState ) ) {
			return qtrue;
		}
	} else {
		BG_Q3F_ReadAgentStateEntity( &cent->currentState, agentState );
		if ( agentState->mode ) {
			return qtrue;
		}
	}

	// Only players carrying agent effect flags can have a legacy entity.
	if ( ( cent->currentState.eFlags & ( EF_Q3F_AGENTMASKS | EF_Q3F_DISGUISE | EF_Q3F_INVISIBLE ) ) &&
		 CG_Q3F_FindLegacyAgentData( cent->currentState.number, agentState ) ) {
		return qtrue;
	}

	return qfalse;
}

/*
==================
CG_Q3F_GetAgentStateForClientNum

Convenience wrapper for HUD, sound, and prediction code that only has a client
number.
==================
*/
qboolean CG_Q3F_GetAgentStateForClientNum( int clientNum, bg_q3f_agentstate_t *agentState ) {
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		return qfalse;
	}

	return CG_Q3F_GetAgentStateForEntity( &cg_entities[clientNum], agentState );
}

/*
==================
CG_Q3F_GetAgentClassFromModelState

Returns the apparent class that the agent morph model uses for this state, or
0 when the real player class should be used.  This mirrors the class choice in
CG_Q3F_AddRefEntityWithAgentEffect.
==================
*/
int CG_Q3F_GetAgentClassFromModelState( const bg_q3f_agentstate_t *agentstate, qboolean newmodel ) {
	if ( !agentstate ) {
		return 0;
	}

	// Disguise-end always fades back to the real class; never keep the old
	// disguise class around for the reverse morph.
	if ( agentstate->mode & Q3F_AGENT_DISGUISEEND ) {
		return CG_Q3F_IsValidPlayerClass( agentstate->classNum ) ? agentstate->classNum : 0;
	}

	if ( newmodel ) {
		return CG_Q3F_IsValidPlayerClass( agentstate->classNum ) ? agentstate->classNum : 0;
	}

	// Before the new model takes over, a disguise->disguise transition keeps
	// rendering (and animating) the old disguise class.
	if ( ( agentstate->mode & Q3F_AGENT_DISGUISE ) && ( agentstate->previousClass || agentstate->previousTeam ) ) {
		return CG_Q3F_IsValidPlayerClass( agentstate->previousClass ) ? agentstate->previousClass : 0;
	}

	return 0;
}

/*
==================
CG_Q3F_GetAgentClass

Returns the apparent class for a model section (0 = legs, 1 = torso, 2 = head),
or 0 when the real player class should be used.  The section-based morph timing
matches the model switch in CG_Q3F_CalcAgentVisibility, so animation and
first-person hands stay in sync with the rendered body.
==================
*/
static int CG_Q3F_GetAgentClass( const bg_q3f_agentstate_t *agentState, int section ) {
	qboolean drawmodel, newmodel;
	float	 shaderalpha;

	if ( !agentState ) {
		return 0;
	}

	CG_Q3F_CalcAgentVisibility( &drawmodel, &shaderalpha, &newmodel, section / 6.0f, ( section + 4.0f ) / 6.0f,
								agentState );
	return CG_Q3F_GetAgentClassFromModelState( agentState, newmodel );
}

/*
===============
CG_Q3F_FindFallbackAnimation

Returns a usable animation from the same F2R script when the requested one is
missing.  Prefer the current pose, then the standing idle, then any weapon
idle, then any available animation.
===============
*/
static animation_t *CG_Q3F_FindFallbackAnimation( F2RDef_t *F2RScript, lerpFrame_t *lf ) {
	int i;

	// Keep the previous pose when it belongs to the same script.
	if ( lf->animation && lf->animblock == F2RScript->animations[0] ) {
		return lf->animation;
	}

	if ( F2RScript->animations[ANI_MOVE_IDLESTAND - 1] ) {
		return F2RScript->animations[ANI_MOVE_IDLESTAND - 1];
	}

	for ( i = ANI_WEAPON_AXE_IDLE - 1; i < ANI_NUM; i++ ) {
		if ( F2RScript->animations[i] ) {
			return F2RScript->animations[i];
		}
	}

	for ( i = 0; i < ANI_NUM; i++ ) {
		if ( F2RScript->animations[i] ) {
			return F2RScript->animations[i];
		}
	}

	return NULL;
}

/*
===============
CG_SetLerpFrameAnimation

may include ANIM_TOGGLEBIT
===============
*/
static qboolean CG_SetLerpFrameAnimation( centity_t *cent, clientInfo_t *ci, F2RDef_t *F2RScript, lerpFrame_t *lf,
										  int newAnimation, qboolean isweapon ) {
	int		 num	= cent && cent->currentValid ? cent->currentState.clientNum : -1;
	qboolean corpse = cent && cent->currentValid &&
							  ( cent->currentState.eType == ET_Q3F_CORPSE || ( cent->currentState.eFlags & EF_DEAD ) )
						  ? qtrue
						  : qfalse;
	animation_t *anim;
	int			 animID;

	lf->animationNumber = newAnimation;
	animID				= newAnimation & ~ANIM_TOGGLEBIT;

	if ( animID < 1 || animID > ANI_NUM ) {
		lf->animation = NULL;
		return qfalse;
	}

	anim = F2RScript->animations[animID - 1];

	if ( !anim ) {
		Com_DPrintf( "CG_SetLerpFrameAnimation: Missing animation number %i in '%s'%s [client id %d %s%s]\n", animID,
					 F2RScript->F2RFile, isweapon ? " (VIEWWEAPON)" : "", num, ci->name, corpse ? " corpse" : "" );

		anim = CG_Q3F_FindFallbackAnimation( F2RScript, lf );
		if ( !anim ) {
			lf->animation = NULL;
			return qfalse;
		}
	}

	lf->animation	  = anim;
	lf->animationTime = lf->frameTime + anim->initialLerp;

	if ( cg_debugAnim.integer ) {
		CG_Printf( BOX_PRINT_MODE_CHAT, "Anim: %i\n", animID );
	}

	return qtrue;
}

/*
===============
CG_RunLerpFrame

RR2DO2: the following lines make no sense at all
Sets cg.snap, cg.oldFrame, and cg.backlerp
cg.time should be between oldFrameTime and frameTime after exit
===============
*/
void CG_RunLerpFrame( centity_t *cent, clientInfo_t *ci, F2RDef_t *F2RScript, lerpFrame_t *lf, int newAnimation,
					  float speedScale, qboolean isweapon ) {
	int			 numFrames;
	float		 f;
	animation_t *anim;

	// debugging tool to get no animations
	if ( cg_animSpeed.integer == 0 || !F2RScript ) {
		lf->oldFrame = lf->frame = lf->backlerp = 0;
		return;
	}

	// The server/prediction can hand us an uninitialized animation number on
	// spawn or round transitions.  Reset the lerp state instead of indexing
	// outside the F2R animation table.
	if ( ( newAnimation & ~ANIM_TOGGLEBIT ) < 1 || ( newAnimation & ~ANIM_TOGGLEBIT ) > ANI_NUM ) {
		lf->frameTime = lf->oldFrameTime = cg.time;
		lf->oldFrame = lf->frame = 0;
		lf->backlerp			 = 0;
		lf->animation			 = NULL;
		lf->animationNumber		 = newAnimation;
		return;
	}

	// see if the animation sequence is switching
	if ( newAnimation != lf->animationNumber || !lf->animation || F2RScript->animations[0] != lf->animblock ) {
		// If we've switched
		if ( !CG_SetLerpFrameAnimation( cent, ci, F2RScript, lf, newAnimation, isweapon ) ) {
			lf->frameTime = lf->oldFrameTime = cg.time;
			lf->oldFrame = lf->frame = 0;
			lf->backlerp			 = 0;
			lf->animation			 = NULL;
			return;
		}

		if ( F2RScript->animations[0] != lf->animblock ) {
			// We've done a agent switch, so do a 'fast switch' instead of lerping
			lf->animblock	  = F2RScript->animations[0];
			lf->frameTime	  = cg.time;
			lf->oldFrameTime  = cg.time;
			lf->animationTime = cg.time;
			// lf->oldFrameTime = cg.time;
			lf->backlerp = 0;
			if ( lf->animation ) {
				lf->frame = lf->animation->firstFrame; // shouldn't ever have null lf->animation in this case but we
													   // could probably try to resolve this
			} else {
				lf->frame = lf->animblock->firstFrame;
			}
			// The previous model's frame numbering does not apply to the new
			// script; keep both frames on the same valid pose.
			lf->oldFrame = lf->frame;
			return;
		}
	}

	// if we have passed the current frame, move it to
	// oldFrame and calculate a new frame
	if ( cg.time >= lf->frameTime ) {
		lf->oldFrame	 = lf->frame;
		lf->oldFrameTime = lf->frameTime;

		// get the next frame based on the animation
		anim = lf->animation;
		if ( !anim || !anim->frameLerp ) {
			return; // shouldn't happen
		}
		if ( cg.time < lf->animationTime ) {
			lf->frameTime = lf->animationTime; // initial lerp
		} else {
			lf->frameTime = lf->oldFrameTime + anim->frameLerp;
		}
		f = ( float )( lf->frameTime - lf->animationTime ) / anim->frameLerp;
		f *= speedScale; // adjust for haste, etc

		numFrames = anim->numFrames;
		if ( anim->flipflop ) {
			numFrames *= 2;
		}
		if ( f >= numFrames ) {
			f -= numFrames;
			if ( anim->loopFrames ) {
				f = fmodf( f, anim->loopFrames );
				f += anim->numFrames - anim->loopFrames;
			} else {
				f = numFrames - 1;
				// the animation is stuck at the end, so it
				// can immediately transition to another sequence
				lf->frameTime = cg.time;
			}
		}
		if ( anim->reversed ) {
			lf->frame = anim->firstFrame + anim->numFrames - 1 - ( int )f;
		} else if ( anim->flipflop && f >= anim->numFrames ) {
			lf->frame = anim->firstFrame + anim->numFrames - 1 - ( int )fmodf( f, anim->numFrames );
		} else {
			lf->frame = anim->firstFrame + ( int )f;
		}
		if ( cg.time > lf->frameTime ) {
			lf->frameTime = cg.time;
			if ( cg_debugAnim.integer ) {
				CG_Printf( BOX_PRINT_MODE_CHAT, "Clamp lf->frameTime\n" );
			}
		}
	}

	if ( lf->frameTime > cg.time + 200 ) {
		lf->frameTime = cg.time;
	}

	if ( lf->oldFrameTime > cg.time ) {
		lf->oldFrameTime = cg.time;
	}
	// calculate current lerp value
	if ( lf->frameTime == lf->oldFrameTime ) {
		lf->backlerp = 0;
	} else {
		lf->backlerp = 1.0 - ( float )( cg.time - lf->oldFrameTime ) / ( lf->frameTime - lf->oldFrameTime );
	}
}

/*
==================
CG_Q3F_GetTorsoAnimScale

Returns the playback scale for a torso animation.  Reload animations are paced
by the ammo ticks rather than by haste; other animations use defaultScale.
==================
*/
static float CG_Q3F_GetTorsoAnimScale( int timingWeaponNum, int animWeaponNum, int animNumber, F2RDef_t *F2RScript,
									   float defaultScale ) {
	float		 reloadScale;
	int			 anim = animNumber & ~ANIM_TOGGLEBIT;
	animation_t *animDef;

	if ( !F2RScript || anim < 1 || anim > ANI_NUM ) {
		return defaultScale;
	}

	animDef = F2RScript->animations[anim - 1];
	if ( BG_Q3F_GetReloadAnimScale( BG_Q3F_GetWeapon( animWeaponNum ), BG_Q3F_GetWeapon( timingWeaponNum ), animDef,
									&reloadScale ) ) {
		return reloadScale;
	}

	return defaultScale;
}

/*
==================
CG_Q3F_IsTorsoOnlyAnim

Returns qtrue for animations that belong to the upper body/player model and
must not be played by the first-person hands model.
==================
*/
static qboolean CG_Q3F_IsTorsoOnlyAnim( int animNumber ) {
	switch ( animNumber & ~ANIM_TOGGLEBIT ) {
		case ANI_DEATH_1:
		case ANI_DEAD_1:
		case ANI_DEATH_2:
		case ANI_DEAD_2:
		case ANI_SIGNAL_POINT:
		case ANI_SIGNAL_STOP:
		case ANI_SIGNAL_BECON:
		case ANI_SIGNAL_LOOK:
		case ANI_SIGNAL_WAVEYES:
		case ANI_SIGNAL_WAVENO:
		case ANI_SIGNAL_TAUNT:
		case ANI_INTERACT_OPERATING:
		case ANI_INTERACT_THROW:
		case ANI_SPECIAL:
			return qtrue;
		default:
			return qfalse;
	}
}

/*
==================
CG_Q3F_GetRemappedAnimNumber

Maps an animation number from the real class/weapon numbering into the
apparent (fake/gas) class/weapon numbering while preserving ANIM_TOGGLEBIT.
mapTorsoOnly also maps animations that the view hands must not play (death,
signals, interactions, ANI_SPECIAL) to the weapon idle animation.
==================
*/
int CG_Q3F_GetRemappedAnimNumber( int animNumber, int realWeaponNum, int realClassNum, int fakeWeaponNum,
								  int fakeClassNum, qboolean mapTorsoOnly ) {
	int toggle = animNumber & ANIM_TOGGLEBIT;
	int anim   = animNumber & ~ANIM_TOGGLEBIT;

	if ( mapTorsoOnly ? CG_Q3F_IsTorsoOnlyAnim( anim ) : ( anim == ANI_SPECIAL ) ) {
		anim = PM_GetIdleAnim( realWeaponNum, realClassNum );
	}

	if ( fakeClassNum ) {
		anim = BG_Q3F_GetRemappedAnimFromWeaponNumAndAnim( realWeaponNum, realClassNum, fakeWeaponNum, fakeClassNum,
														   anim );
	}

	return anim | toggle;
}

/*
===============
CG_PlayerAnimation
===============
*/
static void CG_PlayerAnimation( centity_t *cent, int cls, refEntity_t *legs, refEntity_t *torso,
								const bg_q3f_agentstate_t *agentState ) {
	clientInfo_t *ci;
	int			  clientNum;
	float		  speedScale;
	float		  torsoSpeedScale;
	F2RDef_t	 *F2RScript;
	int			  fakeplayerclass;
	int			  realClass;
	int			  gasClass	= 0;
	qboolean	  gasEffect = qfalse;
	int			  oldTorsoAnimNumber;

	clientNum = cent->currentState.clientNum;

	if ( cg_noPlayerAnims.integer ) {
		legs->oldframe = legs->frame = torso->oldframe = torso->frame = legs->animNumber = torso->animNumber = 0;
		legs->backlerp = torso->backlerp = 0;
		return;
	}

	oldTorsoAnimNumber = cent->pe.torso.animationNumber;

	if ( cent->currentState.powerups & ( 1 << PW_HASTE ) ) {
		speedScale = 1.5;
	} else {
		speedScale = 1;
	}

	ci = &cgs.clientinfo[clientNum];

	gasEffect = CG_Q3F_GetGasOverride( cent, &gasClass, NULL );

	// `cls` is the class whose model is being drawn (a gas class while
	// hallucinating), but the animation tables are keyed by the player's real
	// class before any gas/disguise remap.
	realClass = ( gasEffect && CG_Q3F_IsValidPlayerClass( ci->cls ) ) ? ci->cls : cls;

	fakeplayerclass = 0;
	if ( cent->currentState.eType == ET_Q3F_CORPSE ) {
		F2RScript = CG_Q3F_LegsF2RScript( cent->currentState.modelindex2 );
	} else if ( gasEffect ) {
		fakeplayerclass = gasClass;
		F2RScript		= CG_Q3F_LegsF2RScript( fakeplayerclass );
	} else {
		// get our disguised information
		// if we are doing disguise->disguise, grab the old disguise class/team

		if ( agentState ) {
			fakeplayerclass = CG_Q3F_GetAgentClass( agentState, 0 );
		}

		F2RScript = fakeplayerclass ? CG_Q3F_LegsF2RScript( fakeplayerclass ) : CG_Q3F_LegsF2RScript( realClass );
	}

	// do the shuffle turn frames locally
	if ( cent->pe.legs.yawing && ( cent->currentState.legsAnim & ~ANIM_TOGGLEBIT ) == ANI_MOVE_IDLESTAND ) {
		CG_RunLerpFrame( cent, ci, F2RScript, &cent->pe.legs, ANI_MOVE_TURN, speedScale, qfalse );
		legs->animNumber = ANI_MOVE_TURN;
	} else {
		// remap leg anims if needed
		if ( fakeplayerclass ) {
			int toggle	   = cent->currentState.legsAnim & ANIM_TOGGLEBIT;
			int animNumber = cent->currentState.legsAnim & ~ANIM_TOGGLEBIT;

			// if ANI_SPECIAL, default to the idle animation of the current selected weapon
			if ( animNumber == ANI_SPECIAL ) {
				animNumber = ANI_MOVE_IDLESTAND;
			}

			CG_RunLerpFrame( cent, ci, F2RScript, &cent->pe.legs, animNumber | toggle, speedScale, qfalse );
			legs->animNumber = animNumber;
		} else {
			CG_RunLerpFrame( cent, ci, F2RScript, &cent->pe.legs, cent->currentState.legsAnim, speedScale, qfalse );
			legs->animNumber = cent->currentState.legsAnim & ~ANIM_TOGGLEBIT;
		}
	}

	legs->oldframe = cent->pe.legs.oldFrame;
	legs->frame	   = cent->pe.legs.frame;
	legs->backlerp = cent->pe.legs.backlerp;

	// if we are doing disguise->disguise, grab the old disguise class/team
	fakeplayerclass = 0;
	if ( gasEffect ) {
		fakeplayerclass = gasClass;
	} else if ( cent->currentState.eType != ET_Q3F_CORPSE && agentState ) {
		fakeplayerclass = CG_Q3F_GetAgentClass( agentState, 1 );
	}

	// remap torso anims if needed
	if ( fakeplayerclass ) {
		int weapNumber = BG_Q3F_GetRemappedWeaponFromWeaponNum( realClass, fakeplayerclass, cent->currentState.weapon );
		int animNumber = CG_Q3F_GetRemappedAnimNumber( cent->currentState.torsoAnim, cent->currentState.weapon,
													   realClass, weapNumber, fakeplayerclass, qfalse );

		F2RScript = CG_Q3F_TorsoF2RScript( fakeplayerclass );

		torsoSpeedScale =
			CG_Q3F_GetTorsoAnimScale( cent->currentState.weapon, weapNumber, animNumber, F2RScript, speedScale );
		CG_RunLerpFrame( cent, ci, F2RScript, &cent->pe.torso, animNumber, torsoSpeedScale, qfalse );
		torso->animNumber = animNumber & ~ANIM_TOGGLEBIT;
	} else {
		if ( cent->currentState.eType == ET_Q3F_CORPSE ) {
			F2RScript = CG_Q3F_TorsoF2RScript( cent->currentState.modelindex2 );
		} else {
			F2RScript = CG_Q3F_TorsoF2RScript( realClass );
		}

		torsoSpeedScale = speedScale;
		if ( cent->currentState.eType != ET_Q3F_CORPSE ) {
			torsoSpeedScale = CG_Q3F_GetTorsoAnimScale( cent->currentState.weapon, cent->currentState.weapon,
														cent->currentState.torsoAnim, F2RScript, speedScale );
		}
		CG_RunLerpFrame( cent, ci, F2RScript, &cent->pe.torso, cent->currentState.torsoAnim, torsoSpeedScale, qfalse );
		torso->animNumber = cent->currentState.torsoAnim & ~ANIM_TOGGLEBIT;
	}

	torso->oldframe = cent->pe.torso.oldFrame;
	torso->frame	= cent->pe.torso.frame;
	torso->backlerp = cent->pe.torso.backlerp;

	// The taunt voice follows the replicated torso animation instead of the
	// droppable EV_TAUNT event, so the animation and sound always start together.
	// There is no way to stop a one-shot sound, so the voice is allowed to run
	// past the end of the animation.
	if ( cent->currentState.eType != ET_Q3F_CORPSE &&
		 ( cent->currentState.torsoAnim & ~ANIM_TOGGLEBIT ) == ANI_SIGNAL_TAUNT &&
		 cent->currentState.torsoAnim != oldTorsoAnimNumber ) {
		trap_S_StartSound( NULL, clientNum, CHAN_AUTO, CG_CustomSound( clientNum, "*taunt.wav" ) );
	}
}

/*
=============================================================================

PLAYER ANGLES

=============================================================================
*/

/*
==================
CG_SwingAngles
==================
*/
static void CG_SwingAngles( float destination, float swingTolerance, float clampTolerance, float speed, float *angle,
							qboolean *swinging ) {
	float swing;
	float move;
	float scale;

	if ( !*swinging ) {
		// see if a swing should be started
		swing = AngleSubtract( *angle, destination );
		if ( swing > swingTolerance || swing < -swingTolerance ) {
			*swinging = qtrue;
		}
	}

	if ( !*swinging ) {
		return;
	}

	// modify the speed depending on the delta
	// so it doesn't seem so linear
	swing = AngleSubtract( destination, *angle );
	scale = fabs( swing );
	if ( scale < swingTolerance * 0.5 ) {
		scale = 0.5;
	} else if ( scale < swingTolerance ) {
		scale = 1.0;
	} else {
		scale = 2.0;
	}

	// swing towards the destination angle
	if ( swing >= 0 ) {
		move = cg.frametime * scale * speed;
		if ( move >= swing ) {
			move	  = swing;
			*swinging = qfalse;
		}
		*angle = AngleMod( *angle + move );
	} else if ( swing < 0 ) {
		move = cg.frametime * scale * -speed;
		if ( move <= swing ) {
			move	  = swing;
			*swinging = qfalse;
		}
		*angle = AngleMod( *angle + move );
	}

	// clamp to no more than tolerance
	swing = AngleSubtract( destination, *angle );
	if ( swing > clampTolerance ) {
		*angle = AngleMod( destination - ( clampTolerance - 1 ) );
	} else if ( swing < -clampTolerance ) {
		*angle = AngleMod( destination + ( clampTolerance - 1 ) );
	}
}

/*
=================
CG_AddPainTwitch
=================
*/
static void CG_AddPainTwitch( centity_t *cent, vec3_t torsoAngles ) {
	int	  t;
	float f;

	t = cg.time - cent->pe.painTime;
	if ( t >= PAIN_TWITCH_TIME ) {
		return;
	}

	f = 1.0 - ( float )t / PAIN_TWITCH_TIME;

	if ( cent->pe.painDirection ) {
		torsoAngles[ROLL] += 20 * f;
	} else {
		torsoAngles[ROLL] -= 20 * f;
	}
}

/*
===============
CG_PlayerAngles

Handles seperate torso motion

  legs pivot based on direction of movement

  head always looks exactly at cent->lerpAngles

  if motion < 20 degrees, show in head only
  if < 45 degrees, also show in torso
===============
*/
static void CG_PlayerAngles( centity_t *cent, int cls, vec3_t legs[3], vec3_t torso[3], vec3_t head[3] ) {
	vec3_t	   legsAngles, torsoAngles, headAngles;
	float	   dest;
	static int movementOffsets[8] = { 0, 22, 45, -22, 0, 22, -45, -22 };
	vec3_t	   velocity;
	float	   speed;
	int		   dir;

	VectorCopy( cent->lerpAngles, headAngles );
	headAngles[YAW] = AngleMod( headAngles[YAW] );
	VectorClear( legsAngles );
	VectorClear( torsoAngles );

	// --------- yaw -------------

	// allow yaw to drift a bit
	if ( ( cent->currentState.legsAnim & ~ANIM_TOGGLEBIT ) != ANI_MOVE_IDLESTAND ||
		 ( cent->currentState.torsoAnim & ~ANIM_TOGGLEBIT ) != PM_GetIdleAnim( cent->currentState.weapon, cls ) ) {
		// if not standing still, always point all in the same direction
		cent->pe.torso.yawing	= qtrue; // always center
		cent->pe.torso.pitching = qtrue; // always center
		cent->pe.legs.yawing	= qtrue; // always center
	}

	// adjust legs for movement dir
	if ( cent->currentState.eFlags & EF_DEAD ) {
		// don't let dead bodies twitch
		dir = 0;
	} else {
		dir = cent->currentState.angles2[YAW];
		if ( dir < 0 || dir > 7 ) {
			CG_Error( "Bad player movement angle" );
		}
	}
	legsAngles[YAW]	 = headAngles[YAW] + movementOffsets[dir];
	torsoAngles[YAW] = headAngles[YAW] + 0.25 * movementOffsets[dir];

	// torso
	CG_SwingAngles( torsoAngles[YAW], 25, 90, cg_swingSpeed.value, &cent->pe.torso.yawAngle, &cent->pe.torso.yawing );
	CG_SwingAngles( legsAngles[YAW], 40, 90, cg_swingSpeed.value, &cent->pe.legs.yawAngle, &cent->pe.legs.yawing );

	torsoAngles[YAW] = cent->pe.torso.yawAngle;
	legsAngles[YAW]	 = cent->pe.legs.yawAngle;

	// --------- pitch -------------

	// only show a fraction of the pitch angle in the torso
	if ( headAngles[PITCH] > 180 ) {
		dest = ( -360 + headAngles[PITCH] ) * 0.75f;
	} else {
		dest = headAngles[PITCH] * 0.75f;
	}
	CG_SwingAngles( dest, 15, 30, 0.1f, &cent->pe.torso.pitchAngle, &cent->pe.torso.pitching );
	torsoAngles[PITCH] = cent->pe.torso.pitchAngle;

	// --------- roll -------------

	// lean towards the direction of travel
	VectorCopy( cent->currentState.pos.trDelta, velocity );
	speed = VectorNormalize( velocity );
	if ( speed ) {
		vec3_t axis[3];
		float  side;

		speed *= 0.05f;

		AnglesToAxis( legsAngles, axis );
		side = speed * DotProduct( velocity, axis[1] );
		legsAngles[ROLL] -= side;

		side = speed * DotProduct( velocity, axis[0] );
		legsAngles[PITCH] += side;
	}

	// pain twitch
	CG_AddPainTwitch( cent, torsoAngles );

	// pull the angles back out of the hierarchial chain
	AnglesSubtract( headAngles, torsoAngles, headAngles );
	AnglesSubtract( torsoAngles, legsAngles, torsoAngles );
	AnglesToAxis( legsAngles, legs );
	AnglesToAxis( torsoAngles, torso );
	AnglesToAxis( headAngles, head );
}

//==========================================================================

/*
===============
CG_HasteTrail
===============
*/
static void CG_HasteTrail( centity_t *cent ) {
	vec3_t origin;
	int	   anim;

	if ( cent->trailTime > cg.time ) {
		return;
	}
	anim = cent->pe.legs.animationNumber & ~ANIM_TOGGLEBIT;
	if ( anim != ANI_MOVE_RUN && anim != ANI_MOVE_WALKBACK ) {
		return;
	}

	cent->trailTime += 100;
	if ( cent->trailTime < cg.time ) {
		cent->trailTime = cg.time;
	}

	VectorCopy( cent->lerpOrigin, origin );
	origin[2] -= 16;
	CG_SpawnSmokeSprite( origin, 500, colorWhite, 8, 6 );
}

/*
===============
CG_TrailItem
===============
*/
void CG_TrailItem( centity_t *cent, qhandle_t hModel ) {
	refEntity_t ent;
	//	clientInfo_t	*ci;

	//	ci = &cgs.clientinfo[ cent->currentState.number ];
	if ( cent->currentState.number == cg.predictedPlayerEntity.currentState.clientNum ) {
		cent = &cg.predictedPlayerEntity;
	}

	/*if( VectorCompare( vec3_origin, ci->tag_pack.origin ) ) */ {
		vec3_t angles;
		vec3_t axis[3];

		VectorCopy( cent->lerpAngles, angles );
		angles[PITCH] = 0;
		angles[ROLL]  = 0;
		AnglesToAxis( angles, axis );

		memset( &ent, 0, sizeof( ent ) );
		VectorMA( cent->lerpOrigin, -16, axis[0], ent.origin );
		ent.origin[2] += 16;
		angles[YAW] += 90;
		AnglesToAxis( angles, ent.axis );

		// RR2DO2: for lerping functions drawing these models
		VectorCopy( ent.origin, ent.oldorigin );

		ent.hModel = hModel;
		trap_R_AddRefEntityToScene( &ent, cent );
	}
}

/*
===============
CG_PlayerPowerups
===============
*/
static void CG_PlayerPowerups( centity_t *cent, refEntity_t *torso ) {
	int powerups;

	powerups = cent->currentState.powerups;
	if ( !powerups ) {
		return;
	}

	// quad gives a dlight
	if ( powerups & ( 1 << PW_QUAD ) ) {
		// trap_R_AddLightToScene( cent->lerpOrigin, 200, 1.25f + (rand()&31), 0.2f, 0.2f, 1.f, 0, 0 );  // team colour
		// quad
		if ( cgs.clientinfo[cent->currentState.clientNum].team == Q3F_TEAM_RED ) {
			trap_R_AddLightToScene( cent->lerpOrigin, 200, 1.25f + ( rand() & 31 ), 1, 0.2f, 0.2f, 0, 0 ); // RED RGB
		} else if ( cgs.clientinfo[cent->currentState.clientNum].team == Q3F_TEAM_GREEN ) {
			trap_R_AddLightToScene( cent->lerpOrigin, 200, 1.25f + ( rand() & 31 ), 0.2f, 1, 0.2f, 0, 0 ); // GREEN RGB
		} else if ( cgs.clientinfo[cent->currentState.clientNum].team == Q3F_TEAM_YELLOW ) {
			trap_R_AddLightToScene( cent->lerpOrigin, 200, 1.25f + ( rand() & 31 ), 1, 1, 0.2f, 0, 0 );	   // YELLOW RGB
		} else {																						   // Blue
			trap_R_AddLightToScene( cent->lerpOrigin, 200, 1.25f + ( rand() & 31 ), 0.2f, 0.2f, 1, 0, 0 ); // BLUE RGB
		}
	}

	if ( powerups & ( 1 << PW_BATTLESUIT ) ) {
		trap_R_AddLightToScene( cent->lerpOrigin, 150, 1.25f + ( rand() & 31 ), 1, 0.84f, 0.1f, 0, 0 ); // GOLD RGB
	}

	// flight plays a looped sound
	if ( powerups & ( 1 << PW_FLIGHT ) ) {
		trap_S_AddLoopingSound( cent->currentState.number, cent->lerpOrigin, vec3_origin, cgs.media.flightSound, 255,
								0 );
	}

	// haste leaves smoke trails
	if ( powerups & ( 1 << PW_HASTE ) ) {
		CG_HasteTrail( cent );
	}
}

/*
===============
CG_PlayerFloatSprite

Float a sprite over the player's head
===============
*/
static void CG_PlayerFloatSprite( centity_t *cent, qhandle_t shader ) {
	int			rf;
	refEntity_t ent;

	if ( CG_IsFirstPersonSelf( cent ) ) {
		rf = RF_THIRD_PERSON; // only show in mirrors
	} else {
		rf = 0;
	}

	memset( &ent, 0, sizeof( ent ) );
	VectorCopy( cent->lerpOrigin, ent.origin );
	ent.origin[2] += 48;
	ent.reType		 = RT_SPRITE;
	ent.customShader = shader;
	if ( shader == cgs.media.balloonShader ) {
		ent.radius = 6.66f;
	} else {
		ent.radius = 10;
	}
	ent.renderfx	  = rf;
	ent.shaderRGBA[0] = 255;
	ent.shaderRGBA[1] = 255;
	ent.shaderRGBA[2] = 255;
	ent.shaderRGBA[3] = 255;
	trap_R_AddRefEntityToScene( &ent, cent );
}

byte cg_q3f_iconteamcolours[Q3F_TEAM_NUM_TEAMS][3] = {
	{ 0xFF, 0xFF, 0xFF }, // FREE
	{ 0xFF, 0x20, 0x20 }, // RED
	{ 0x20, 0x20, 0xFF }, // BLUE
	{ 0xFF, 0xFF, 0x20 }, // YELLOW
	{ 0x20, 0xFF, 0x20 }, // GREEN
	{ 0xFF, 0xFF, 0xFF }, // SPECTATOR
};

static void CG_PlayerFloatSprite_TeamColoured( centity_t *cent, qhandle_t shader, int team ) {
	int			rf;
	refEntity_t ent;

	if ( CG_IsFirstPersonSelf( cent ) ) {
		rf = RF_THIRD_PERSON; // only show in mirrors
	} else {
		rf = 0;
	}

	memset( &ent, 0, sizeof( ent ) );
	VectorCopy( cent->lerpOrigin, ent.origin );
	ent.radius = cg_drawFriendSize.integer;
	ent.origin[2] += 56 + ( ent.radius - 6 );
	ent.reType		 = RT_SPRITE;
	ent.customShader = shader;
	ent.renderfx	 = rf;

	ent.shaderRGBA[3] = 200;

	if ( cg.drawFriendTeam ) {
		ent.shaderRGBA[0] = cg_q3f_iconteamcolours[team][0];
		ent.shaderRGBA[1] = cg_q3f_iconteamcolours[team][1];
		ent.shaderRGBA[2] = cg_q3f_iconteamcolours[team][2];
	} else {
		ent.shaderRGBA[0] = cg.drawFriendColor[0] * 0xFF;
		ent.shaderRGBA[1] = cg.drawFriendColor[1] * 0xFF;
		ent.shaderRGBA[2] = cg.drawFriendColor[2] * 0xFF;
	}

	trap_R_AddRefEntityToScene( &ent, cent );
}

/*
===============
CG_PlayerSprites

Float sprites over the player's head
===============
*/
static void CG_PlayerSprites( centity_t *cent, const bg_q3f_agentstate_t *agentState ) {
	int clientNum = cent->currentState.clientNum;
	int team;

	// Lagged icon should always show up :/
	if ( cent->currentState.eFlags & EF_CONNECTION ) {
		CG_PlayerFloatSprite( cent, cgs.media.connectionShader );
		return;
	}

	// If you're gassed, sprites's are out.
	if ( cg.gasEndTime ) {
		return;
	}

	team = cgs.clientinfo[clientNum].team;

	if ( !CG_AlliedTeam( cg.snap->ps.persistant[PERS_TEAM], team ) ) {
		if ( agentState && agentState->teamNum ) {
			if ( !CG_AlliedTeam( cg.snap->ps.persistant[PERS_TEAM], agentState->teamNum ) ) {
				return;
			}
			team = agentState->teamNum;
		} else {
			return;
		}
	}

	if ( ( cent->currentState.eFlags & EF_Q3F_INVISIBLE ) &&
		 !CG_AlliedTeam( cg.snap->ps.persistant[PERS_TEAM], cgs.clientinfo[clientNum].team ) ) {
		return;
	}

	if ( ( cent->currentState.eFlags & EF_TALK ) ) {
		// Golliwog: Only show to teammates
		if ( cgs.clientinfo[cent->currentState.number].infoValid ) {
			CG_PlayerFloatSprite( cent, cgs.media.balloonShader );
		}
		return;
	}

	if ( cent->currentState.eFlags & EF_AWARD_EXCELLENT ) {
		CG_PlayerFloatSprite( cent, cgs.media.medalExcellent );
		return;
	}

	/* All icons below don't show for dead players */
	if ( cent->currentState.eFlags & EF_DEAD ) {
		return;
	}

	// Medic red cross sprite
	if ( cent->currentState.eFlags & EF_Q3F_SAVEME && cg.snap->ps.persistant[PERS_CURRCLASS] == Q3F_CLASS_PARAMEDIC ) {
		CG_PlayerFloatSprite( cent, cgs.media.savemeShader );
		return;
	}

	// Engineer armour sprite
	if ( cent->currentState.eFlags & EF_Q3F_ARMORME && cg.snap->ps.persistant[PERS_CURRCLASS] == Q3F_CLASS_ENGINEER ) {
		CG_PlayerFloatSprite( cent, cgs.media.armormeShader );
		return;
	}

	/* Always do the drawfriend state flag last if all others don't show */
	if ( Q_stricmp( cg_drawFriend.string, "0" ) ) {
		CG_PlayerFloatSprite_TeamColoured( cent, cgs.media.friendShader, team );
	}
}

/*
===============
CG_PlayerShadow

Returns the Z component of the surface being shadowed

  should it return a full plane instead of a Z?
===============
*/
/*
Canabis
Replaced with a global shadow handler
static qboolean CG_PlayerShadow( centity_t *cent, float *shadowPlane ) {
	vec3_t		end, mins = {-15, -15, 0}, maxs = {15, 15, 2};
	trace_t		trace;
	float		alpha;

	*shadowPlane = 0;

	if ( cg_shadows.integer == 0 ) {
		return qfalse;
	}

	// no shadows when invisible (Golliwog: That includes agent invisible)
	if ( (cent->currentState.powerups & ( 1 << PW_INVIS )) || (cent->currentState.eFlags & EF_Q3F_INVISIBLE) ) {
		return qfalse;
	}

	// send a trace down from the player to the ground
	VectorCopy( cent->lerpOrigin, end );
	end[2] -= SHADOW_DISTANCE;

	trap_CM_BoxTrace( &trace, cent->lerpOrigin, end, mins, maxs, 0, MASK_PLAYERSOLID );

	// no shadow if too high
	if ( trace.fraction == 1.0 || trace.startsolid || trace.allsolid ) {
		return qfalse;
	}

	*shadowPlane = trace.endpos[2] + 1;

	if ( cg_shadows.integer != 1 ) {	// no mark for stencil or projection shadows
		return qtrue;
	}

	// fade the shadow out with height
	alpha = 1.0 - trace.fraction;

	// add the mark as a temporary, so it goes directly to the renderer
	// without taking a spot in the cg_marks array
	CG_ImpactMark( cgs.media.shadowMarkShader, trace.endpos, trace.plane.normal,
		cent->pe.legs.yawAngle, alpha,alpha,alpha,1, qfalse, 24, qtrue );

	return qtrue;
}
*/

/*
===============
CG_PlayerSplash

Draw a mark at the water surface
===============
*/
static void CG_PlayerSplash( centity_t *cent ) {
	vec3_t	   start, end;
	trace_t	   trace;
	int		   contents;
	polyVert_t verts[4];

	if ( !cg_shadows.integer ) {
		return;
	}

	VectorCopy( cent->lerpOrigin, end );
	end[2] -= 24;

	// if the feet aren't in liquid, don't make a mark
	// this won't handle moving water brushes, but they wouldn't draw right anyway...
	contents = CG_PointContents( end, 0 );
	if ( !( contents & ( CONTENTS_WATER | CONTENTS_SLIME | CONTENTS_LAVA ) ) ) {
		return;
	}

	VectorCopy( cent->lerpOrigin, start );
	start[2] += 32;

	// if the head isn't out of liquid, don't make a mark
	contents = CG_PointContents( start, 0 );
	if ( contents & ( CONTENTS_SOLID | CONTENTS_WATER | CONTENTS_SLIME | CONTENTS_LAVA ) ) {
		return;
	}

	// trace down to find the surface
	trap_CM_BoxTrace( &trace, start, end, NULL, NULL, 0, ( CONTENTS_WATER | CONTENTS_SLIME | CONTENTS_LAVA ) );

	if ( trace.fraction == 1.0 ) {
		return;
	}

	// create a mark polygon
	VectorCopy( trace.endpos, verts[0].xyz );
	verts[0].xyz[0] -= 32;
	verts[0].xyz[1] -= 32;
	verts[0].st[0]		 = 0;
	verts[0].st[1]		 = 0;
	verts[0].modulate[0] = 255;
	verts[0].modulate[1] = 255;
	verts[0].modulate[2] = 255;
	verts[0].modulate[3] = 255;

	VectorCopy( trace.endpos, verts[1].xyz );
	verts[1].xyz[0] -= 32;
	verts[1].xyz[1] += 32;
	verts[1].st[0]		 = 0;
	verts[1].st[1]		 = 1;
	verts[1].modulate[0] = 255;
	verts[1].modulate[1] = 255;
	verts[1].modulate[2] = 255;
	verts[1].modulate[3] = 255;

	VectorCopy( trace.endpos, verts[2].xyz );
	verts[2].xyz[0] += 32;
	verts[2].xyz[1] += 32;
	verts[2].st[0]		 = 1;
	verts[2].st[1]		 = 1;
	verts[2].modulate[0] = 255;
	verts[2].modulate[1] = 255;
	verts[2].modulate[2] = 255;
	verts[2].modulate[3] = 255;

	VectorCopy( trace.endpos, verts[3].xyz );
	verts[3].xyz[0] += 32;
	verts[3].xyz[1] -= 32;
	verts[3].st[0]		 = 1;
	verts[3].st[1]		 = 0;
	verts[3].modulate[0] = 255;
	verts[3].modulate[1] = 255;
	verts[3].modulate[2] = 255;
	verts[3].modulate[3] = 255;

	trap_R_AddPolyToScene( cgs.media.wakeMarkShader, 4, verts );
}

qhandle_t CG_Q3F_ShaderForQuad( int team ) {
	if ( team == Q3F_TEAM_RED ) {
		return ( cgs.media.redQuadShader );
	} else if ( team == Q3F_TEAM_YELLOW ) {
		return ( cgs.media.yellowQuadShader );
	} else if ( team == Q3F_TEAM_GREEN ) {
		return ( cgs.media.greenQuadShader );
	} else {
		return ( cgs.media.quadShader );
	}
}

float *CG_Q3F_LightForQuad( int team ) {
	static vec3_t red	 = { 0.7f, 0.2f, 0.2f };
	static vec3_t blue	 = { 0.2f, 0.2f, 0.7f };
	static vec3_t yellow = { 0.7f, 0.7f, 0.2f };
	static vec3_t green	 = { 0.2f, 0.7f, 0.2f };
	/*	static vec3_t   red = { 1.0f, 0.2f, 0.2f };
		static vec3_t   blue = { 0.2f, 0.2f, 1.0f };
		static vec3_t   yellow = { 1.0, 1.0, 0.2f };
		static vec3_t   green = { 0.2f, 1.0, 0.2f };*/

	switch ( team ) {
		case Q3F_TEAM_RED:
			return red;
		case Q3F_TEAM_YELLOW:
			return yellow;
		case Q3F_TEAM_GREEN:
			return green;
		case Q3F_TEAM_BLUE:
		default:
			return blue;
	}
}

/*
===============
CG_AddRefEntityWithPowerups

Adds a piece with modifications or duplications for powerups
Also called by CG_Missile for quad rockets, but nobody can tell...
===============
*/
void CG_AddRefEntityWithPowerups( refEntity_t *ent, entityState_t *state, int team ) {

	if ( state->powerups & ( 1 << PW_INVIS ) ) {
		ent->customShader = cgs.media.invisShader;
		trap_R_AddRefEntityToScene( ent, NULL );
	} else {
		trap_R_AddRefEntityToScene( ent, NULL );
		if ( state->powerups & ( 1 << PW_QUAD ) ) {
			ent->customShader = CG_Q3F_ShaderForQuad( team );
			trap_R_AddRefEntityToScene( ent, NULL );
		}
		if ( state->powerups & ( 1 << PW_REGEN ) ) {
			ent->customShader = cgs.media.regenShader;
			trap_R_AddRefEntityToScene( ent, NULL );
		}
		if ( state->powerups & ( 1 << PW_BATTLESUIT ) ) {
			ent->customShader = cgs.media.battleSuitShader;
			trap_R_AddRefEntityToScene( ent, NULL );
		}
		if ( state->extFlags & EXTF_BURNING ) {
			ent->customShader = cgs.media.onFireShader0;
			trap_R_AddRefEntityToScene( ent, NULL );

			ent->customShader = cgs.media.onFireShader1;
			trap_R_AddRefEntityToScene( ent, NULL );
		}
	}
}

/*
=================
CG_LightVerts
=================
*/
void CG_LightVerts( vec3_t normal, int numVerts, polyVert_t *verts, qboolean keepSrcColor ) {
#ifdef API_Q3
	int	   i, j;
	float  incoming;
	vec3_t ambientLight;
	vec3_t lightDir;
	vec3_t directedLight;
	vec3_t lightForVert;

	trap_R_LightForPoint( verts[0].xyz, ambientLight, directedLight, lightDir );

	for ( i = 0; i < numVerts; i++ ) {
		incoming = DotProduct( normal, lightDir );
		if ( incoming <= 0 ) {
			if ( keepSrcColor ) {
				// FIXME this isn't a correct algorithm, just one that looked right in one testmap
				verts[i].modulate[0] = verts[i].modulate[0] * ( ambientLight[0] / 255.f );
				verts[i].modulate[1] = verts[i].modulate[1] * ( ambientLight[1] / 255.f );
				verts[i].modulate[2] = verts[i].modulate[2] * ( ambientLight[2] / 255.f );
			} else {
				verts[i].modulate[0] = ambientLight[0];
				verts[i].modulate[1] = ambientLight[1];
				verts[i].modulate[2] = ambientLight[2];
				verts[i].modulate[3] = 255;
			}

			continue;
		}
		j = ( ambientLight[0] + incoming * directedLight[0] );
		if ( j > 255 ) {
			j = 255;
		}
		// verts[i].modulate[0] = j;
		lightForVert[0] = j;

		j = ( ambientLight[1] + incoming * directedLight[1] );
		if ( j > 255 ) {
			j = 255;
		}
		// verts[i].modulate[1] = j;
		lightForVert[1] = j;

		j = ( ambientLight[2] + incoming * directedLight[2] );
		if ( j > 255 ) {
			j = 255;
		}
		// verts[i].modulate[2] = j;
		lightForVert[2] = j;

		if ( keepSrcColor ) {
			// verts[i].modulate[0] = verts[i].modulate[0] * ( lightForVert[0] / 255.f );
			// verts[i].modulate[1] = verts[i].modulate[1] * ( lightForVert[1] / 255.f );
			// verts[i].modulate[2] = verts[i].modulate[2] * ( lightForVert[2] / 255.f );
			//  FIXME this isn't a correct algorithm, just one that looked right in one testmap
			verts[i].modulate[0] = verts[i].modulate[0] * ( lightForVert[0] / 2.f / 255.f );
			verts[i].modulate[1] = verts[i].modulate[1] * ( lightForVert[1] / 2.f / 255.f );
			verts[i].modulate[2] = verts[i].modulate[2] * ( lightForVert[2] / 2.f / 255.f );
		} else {
			verts[i].modulate[0] = lightForVert[0];
			verts[i].modulate[1] = lightForVert[1];
			verts[i].modulate[2] = lightForVert[2];
			verts[i].modulate[3] = 255;
		}

		// verts[i].modulate[3] = 255;
	}
#endif
}

const byte cg_q3f_agentcolours[5][3] = {
	{ 0xFF, 0x80, 0x80 }, // RED
	{ 0x80, 0x80, 0xFF }, // BLUE
	{ 0xFF, 0xFF, 0x80 }, // YELLOW
	{ 0x80, 0xFF, 0x80 }, // GREEN
	{ 0xFF, 0xFF, 0xFF }, // FREE
};

void CG_Q3F_CalcAgentVisibility( qboolean *drawmodel, float *shaderalpha, qboolean *newmodel, float fracstart,
								 float fracend, const bg_q3f_agentstate_t *agentstate ) {
	// Golliwog: Calculate the visibility of the entity. The morph covers:
	// normal -> fadeout -> fadein -> new, where fracstart and fracend are the fade
	// start and end points.

	float	 morphalpha, invisalpha, currfrac;
	qboolean drawmorph, drawinvis;
	qboolean fullyInvisible = qfalse;
	int		 starttime = 0, endtime = 0;

	// Default outputs, used by the "fully invisible" early return below.
	*drawmodel	 = qtrue;
	*shaderalpha = 0.0f;
	*newmodel	 = qfalse;

	drawinvis  = qtrue;
	invisalpha = 0;

	if ( agentstate->mode & Q3F_AGENT_INVIS ) {
		// We want the agent invisible effect

		starttime = agentstate->invisStartTime;
		if ( agentstate->mode & Q3F_AGENT_INVISEND ) {
			// Going to visible.

			if ( cg.time > ( starttime + ( Q3F_AGENT_VISIBLE_TIME / 2 ) ) ) {
				invisalpha =
					( ( float )( ( starttime + Q3F_AGENT_VISIBLE_TIME ) - cg.time ) ) / ( Q3F_AGENT_VISIBLE_TIME / 2 );
			} else {
				invisalpha = 1.0 - ( ( float )( ( starttime + ( Q3F_AGENT_VISIBLE_TIME / 2 ) ) - cg.time ) ) /
									   ( Q3F_AGENT_VISIBLE_TIME / 2 );
				drawinvis  = qfalse;
			}
		} else {
			// Going invisible

			if ( cg.time > ( starttime + ( Q3F_AGENT_INVISIBLE_TIME / 2 ) ) ) {
				invisalpha = ( ( float )( ( starttime + Q3F_AGENT_INVISIBLE_TIME ) - cg.time ) ) /
							 ( Q3F_AGENT_INVISIBLE_TIME / 2 );
				drawinvis  = qfalse;
			} else {
				invisalpha = 1.0 - ( ( float )( ( starttime + ( Q3F_AGENT_INVISIBLE_TIME / 2 ) ) - cg.time ) ) /
									   ( Q3F_AGENT_INVISIBLE_TIME / 2 );
			}
		}
		if ( invisalpha <= 0 ) {
			if ( agentstate->mode & Q3F_AGENT_INVISEND ) {
				// The transition to visible is complete.
				// Clamp alpha to 0 and let the rest of the function run
				// so it properly flags the model to be drawn solid.
				invisalpha = 0;
			} else {
				/* Fully invisible, but still work out the disguise model below
				   so the movement silhouette uses the right model. */
				fullyInvisible = qtrue;
				invisalpha	   = 0;
			}
		}
		if ( invisalpha > 1 ) {
			invisalpha = 1;
		}
	}

	drawmorph  = qtrue;
	morphalpha = 0;
	*newmodel  = qfalse;
	if ( agentstate->mode & Q3F_AGENT_DISGUISE ) {
		if ( agentstate->mode & Q3F_AGENT_DISGUISEEND ) {
			// Going backwards, normal fade, or else not disguising
			starttime = agentstate->startTime;
			endtime	  = agentstate->morphEndTime;
		} else {
			// Going forwards, staggered fade
			starttime = agentstate->startTime + ( agentstate->morphEndTime - agentstate->startTime ) * fracstart;
			endtime	  = agentstate->startTime + ( agentstate->morphEndTime - agentstate->startTime ) * fracend;
		}

		if ( cg.time >= starttime ) {
			if ( cg.time >= endtime || endtime <= starttime ) {
				*newmodel = qtrue;
			} else {
				// Mid-morph, calculate the alpha

				currfrac = ( ( float )( cg.time - starttime ) ) / ( float )( endtime - starttime );

				if ( agentstate->mode & Q3F_AGENT_DISGUISEEND ) {
					// Fast fadeout.

					morphalpha = 1 - currfrac;
					*newmodel  = qtrue;
				} else if ( currfrac < 0.5 ) // Fade in chrome
				{
					morphalpha = 2 * currfrac;
				} else if ( currfrac < 0.625 ) {
					morphalpha = 1 - 8 * ( currfrac - 0.5 );
					drawmorph  = qfalse;
				} else if ( currfrac < 0.75 ) {
					morphalpha = 8 * ( currfrac - 0.625 );
					drawmorph  = qfalse;
					*newmodel  = qtrue;
				} else {
					morphalpha = 1 - 4 * ( currfrac - 0.75 );
					*newmodel  = qtrue;
				}
			}
		}
		if ( morphalpha < 0 ) {
			morphalpha = 0;
		}
		if ( morphalpha > 1 ) {
			morphalpha = 1;
		}
	}

	if ( agentstate->classNum && agentstate->disguising == DISGUISING_TEAM ) {
		if ( starttime && endtime && endtime > starttime ) {
			currfrac = ( ( float )( cg.time - starttime ) ) / ( float )( endtime - starttime );
		} else {
			currfrac = 1.0;
		}
		if ( currfrac > 0.5 ) {
			*newmodel = qtrue;
		}
	}

	if ( fullyInvisible ) {
		// Keep the disguise-derived model selection, but don't draw the normal
		// or coloured agent effect while the cloak is fully active.
		*drawmodel	 = qfalse;
		*shaderalpha = 0.0f;
		return;
	}

	if ( drawmorph && drawinvis ) {
		// Draw model, use highest shader alpha effect.

		*drawmodel	 = qtrue;
		*shaderalpha = ( morphalpha > invisalpha ) ? morphalpha : invisalpha;
	} else {
		// Don't draw model, use combined shader alpha effect.

		*drawmodel	 = qfalse;
		*shaderalpha = morphalpha ? ( invisalpha ? ( invisalpha * morphalpha ) : morphalpha ) : invisalpha;
	}
}

qboolean CG_Q3F_AgentMovingInvis( const entityState_t *playerState, const bg_q3f_agentstate_t *agentState,
								  float *moveOpacity ) {
	float speedSquared;

	*moveOpacity = 0.0f;

	// Only show the movement tell while the cloak is fully active, not while
	// fading in or out.
	if ( ( agentState->mode & Q3F_AGENT_INVISMASK ) != Q3F_AGENT_INVIS ||
		 cg.time < agentState->invisStartTime + Q3F_AGENT_INVISIBLE_TIME ) {
		return qfalse;
	}

	// Calculate speed from the player's trajectory delta
	speedSquared = VectorLengthSquared( playerState->pos.trDelta );
	if ( speedSquared > ( 20.0f * 20.0f ) ) {
		// Keep a small floor so slow movement still shimmers.
		*moveOpacity = 0.10f + ( sqrtf( speedSquared ) / Q3F_AGENT_CLOAK_MAXSPEED ) * 0.30f;
		if ( *moveOpacity > 0.4f ) {
			*moveOpacity = 0.4f;
		}
		return qtrue;
	}

	return qfalse;
}

/*
==================
CG_Q3F_AddAgentOverlay

Adds the agent morph shader overlay, or the movement silhouette while fully
invisible, to an already-positioned refEntity.  The agent overlay colour is
always the real player's team colour, never the apparent/gas team used for
powerup shaders.
==================
*/
void CG_Q3F_AddAgentOverlay( refEntity_t *ent, centity_t *cent, int realTeam, float shaderalpha,
							 qboolean movingWhileInvis, float moveOpacity ) {
	if ( shaderalpha > 0 ) {
		// Invalid team data falls back to the neutral white entry rather than
		// indexing before the colour table.
		int colorIndex = CG_Q3F_IsValidTeam( realTeam ) ? realTeam - Q3F_TEAM_RED : 4;

		memcpy( ent->shaderRGBA, cg_q3f_agentcolours[colorIndex], 3 );
		ent->shaderRGBA[3] = 255.0f * shaderalpha;
		ent->customShader  = cgs.media.agentShader;
		trap_R_AddRefEntityToScene( ent, cent );
	} else if ( movingWhileInvis ) {
		// Draw the faint black silhouette if they are moving while fully invisible
		ent->shaderRGBA[0] = 0;
		ent->shaderRGBA[1] = 0;
		ent->shaderRGBA[2] = 0;
		ent->shaderRGBA[3] = 255.0f * moveOpacity;
		ent->customShader  = cgs.media.agentInvisShader;
		trap_R_AddRefEntityToScene( ent, cent );
	}
}

qboolean CG_Q3F_AddRefEntityWithAgentEffect( refEntity_t *ent, centity_t *cent, entityState_t *state,
											 const bg_q3f_agentstate_t *agentState, int team, int section,
											 qboolean movingWhileInvis, float moveOpacity ) {
	// Render with agent effect
	// Effect is divided into 6 units, with each of the 3 parts covering 4 units.
	// Frame bit 0: disguise
	// Frame bit 1: 0 for forward, 1 for reverse.
	// Frame bit 2: invis
	// Frame bit 3: 0 for forward, 1 for reverse
	// New class is held in torsoAnim, new team in weapon.
	// Disguise times are held

	float					   shaderalpha;
	qboolean				   drawmodel, newmodel, oldnewmodel;
	const bg_q3f_agentstate_t *agentstate;
	int						   playerclass = 0, playerteam = 0;
	int						   realTeam, realClass;

	if ( !agentState || ( state->powerups & ( 1 << PW_INVIS ) ) ) {
		// Do nothing if 'invisible'
		CG_AddRefEntityWithPowerups( ent, state, team );
		return ( qfalse );
	}

	agentstate = agentState;
	realClass  = CG_Q3F_IsValidPlayerClass( state->otherEntityNum2 ) ? state->otherEntityNum2 : 0;

	if ( state->clientNum >= 0 && state->clientNum < MAX_CLIENTS ) {
		realTeam = cgs.clientinfo[state->clientNum].team;
	} else {
		realTeam = Q3F_TEAM_FREE;
	}

	// This should never happen anymore
	if ( !cgs.media.agentShader ) {
		cgs.media.agentShader = trap_R_RegisterShader( "gfx/agenteffect" );
	}

	CG_Q3F_CalcAgentVisibility( &drawmodel, &shaderalpha, &newmodel, section / 6.0, ( section + 4.0 ) / 6.0,
								agentstate );

	// if we are doing disguise->disguise, grab the old disguise class/team
	oldnewmodel = qfalse;
	if ( ( agentstate->mode & Q3F_AGENT_DISGUISE ) && ( agentstate->previousClass || agentstate->previousTeam ) ) {
		oldnewmodel = qtrue;
		playerclass = CG_Q3F_IsValidPlayerClass( agentstate->previousClass ) ? agentstate->previousClass : 0;
		playerteam	= CG_Q3F_IsValidTeam( agentstate->previousTeam ) ? agentstate->previousTeam : 0;
	}

	if ( newmodel ) {
		playerclass = CG_Q3F_IsValidPlayerClass( agentstate->classNum ) ? agentstate->classNum : 0;
		playerteam	= CG_Q3F_IsValidTeam( agentstate->teamNum ) ? agentstate->teamNum : 0;
	}

	if ( newmodel || oldnewmodel ) {
		int colorClass = playerclass ? playerclass : realClass;
		int colorTeam  = playerteam ? playerteam : realTeam;

		if ( !CG_Q3F_IsValidTeam( colorTeam ) ) {
			colorTeam = Q3F_TEAM_RED;
		}

		if ( playerclass ) {
			ent->hModel		= cgs.media.modelcache[playerclass][section];
			ent->customSkin = cgs.media.skincache[playerclass][section];
		}
		if ( playerclass || playerteam ) {
			switch ( section ) {
				case 0:
					memcpy( ent->shaderRGBA, CG_Q3F_LegsColour( colorClass, colorTeam ), 3 );
					break;
				case 1:
					memcpy( ent->shaderRGBA, CG_Q3F_TorsoColour( colorClass, colorTeam ), 3 );
					break;
				case 2:
					memcpy( ent->shaderRGBA, CG_Q3F_HeadColour( colorClass, colorTeam ), 3 );
					break;
			}
			ent->shaderRGBA[3] = 255.0;
		}
	}

	if ( drawmodel ) {
		CG_AddRefEntityWithPowerups( ent, state, team );
	}

	CG_Q3F_AddAgentOverlay( ent, cent, realTeam, shaderalpha, movingWhileInvis, moveOpacity );

	return ( newmodel );
}

void CG_Q3F_AddBackPack( centity_t *cent, clientInfo_t *ci, int cls, int team, int renderfx,
						 const bg_q3f_agentstate_t *agentState, qboolean movingWhileInvis, float moveOpacity ) {
	int			i;
	float		shaderalpha;
	qboolean	drawmodel, newmodel;
	refEntity_t backpack;

	drawmodel	= qtrue;
	shaderalpha = 0.f;

	if ( cls == Q3F_CLASS_CIVILIAN ) {
		return;
	}

	if ( agentState ) {
		int agentclass;

		CG_Q3F_CalcAgentVisibility( &drawmodel, &shaderalpha, &newmodel, 1.0f / 6.0f, 5.0f / 6.0f, agentState );
		agentclass = CG_Q3F_GetAgentClassFromModelState( agentState, newmodel );

		if ( agentclass == Q3F_CLASS_CIVILIAN ) {
			return;
		}
	}

	memset( &backpack, 0, sizeof( backpack ) );

	// lerp the tag
	VectorCopy( ci->torso_refent.origin, backpack.origin );
	for ( i = 0; i < 3; i++ ) {
		VectorMA( backpack.origin, ci->tag_pack.origin[i], ci->torso_refent.axis[i], backpack.origin );
	}

	MatrixMultiply( ci->tag_pack.axis, ci->torso_refent.axis, backpack.axis );
	backpack.backlerp = ci->torso_backlerp;

	// RR2DO2: for lerping functions drawing these models
	VectorCopy( backpack.origin, backpack.oldorigin );

	VectorCopy( cent->lerpOrigin, backpack.lightingOrigin );

	backpack.reType	  = RT_MODEL;
	backpack.renderfx = renderfx;
	backpack.hModel	  = cgs.media.backpack;

	if ( drawmodel ) {
		CG_AddRefEntityWithPowerups( &backpack, &cent->currentState, team );
	}

	CG_Q3F_AddAgentOverlay( &backpack, cent, ci->team, shaderalpha, movingWhileInvis, moveOpacity );
}

static void CG_AddPlayerEffects( centity_t *cent, refEntity_t *torso ) {
	int	   clientNum = cent->currentState.clientNum;
	vec3_t origin;

	if ( cgs.clientinfo[clientNum].team == Q3F_TEAM_SPECTATOR || cgs.clientinfo[clientNum].cls == Q3F_CLASS_NULL ) {
		return;
	}

	// Don't show when invisible
	if ( ( cent->currentState.powerups & ( 1 << PW_INVIS ) ) || ( cent->currentState.eFlags & EF_Q3F_INVISIBLE ) ) {
		return;
	}

	// Diseased player effect
	if ( cent->currentState.eFlags & EF_Q3F_DISEASED ) {
		Spirit_RunScript( cgs.spirit.diseased, cent->lerpOrigin, cent->lerpOrigin, axisDefault, ( intptr_t )cent );
		cent->pe.EffectFlags |= PE_EF_DISEASED;
	} else if ( cent->pe.EffectFlags & PE_EF_DISEASED ) {
		if ( !Spirit_UpdateScript( cgs.spirit.diseased, cent->lerpOrigin, axisDefault, ( intptr_t )cent ) ) {
			cent->pe.EffectFlags &= ~PE_EF_DISEASED;
		}
	}

	VectorCopy( cent->lerpOrigin, origin );
	origin[2] -= 16;

	// Leg wounded player effect
	if ( cent->currentState.extFlags & EXTF_LEGWOUNDS ) {
		Spirit_RunScript( cgs.spirit.legshot, origin, origin, axisDefault, ( intptr_t )cent );
		cent->pe.EffectFlags |= PE_EF_LEGWOUNDS;
	} else if ( cent->pe.EffectFlags & PE_EF_LEGWOUNDS ) {
		if ( !Spirit_UpdateScript( cgs.spirit.legshot, origin, axisDefault, ( intptr_t )cent ) ) {
			cent->pe.EffectFlags &= ~PE_EF_LEGWOUNDS;
		}
	}

	/* Don't show the rest of the effects when your in 1st person */
	if ( CG_IsFirstPersonSelf( cent ) ) {
		return;
	}

	// Stunned player effect
	if ( cent->currentState.powerups & ( 1 << PW_Q3F_CONCUSS ) ) {
		Spirit_RunModel( cgs.spirit.stunned, torso, "tag_head", ( intptr_t )cent );
		cent->pe.EffectFlags |= PE_EF_STUNNED;
	} else if ( cent->pe.EffectFlags & PE_EF_STUNNED ) {
		if ( !Spirit_UpdateModel( cgs.spirit.stunned, torso, "tag_head", ( intptr_t )cent ) ) {
			cent->pe.EffectFlags &= ~PE_EF_STUNNED;
		}
	}

	// Gassed player effect
	if ( cent->currentState.powerups & ( 1 << PW_Q3F_GAS ) ) {
		Spirit_RunModel( cgs.spirit.gassed, torso, "tag_head", ( intptr_t )cent );
		cent->pe.EffectFlags |= PE_EF_GASSED;
	} else if ( cent->pe.EffectFlags & PE_EF_GASSED ) {
		if ( !Spirit_UpdateModel( cgs.spirit.gassed, torso, "tag_head", ( intptr_t )cent ) ) {
			cent->pe.EffectFlags &= ~PE_EF_GASSED;
		}
	}

	// Flashed player effect
	if ( cent->currentState.powerups & ( 1 << PW_Q3F_FLASH ) ) {
		Spirit_RunModel( cgs.spirit.flashed, torso, "tag_head", ( intptr_t )cent );
		cent->pe.EffectFlags |= PE_EF_FLASHED;
	} else if ( cent->pe.EffectFlags & PE_EF_FLASHED ) {
		if ( !Spirit_UpdateModel( cgs.spirit.flashed, torso, "tag_head", ( intptr_t )cent ) ) {
			cent->pe.EffectFlags &= ~PE_EF_FLASHED;
		}
	}

	// Tranqed player effect
	if ( cent->currentState.extFlags & EXTF_TRANQED ) {
		Spirit_RunModel( cgs.spirit.tranqed, torso, "tag_head", ( intptr_t )cent );
		cent->pe.EffectFlags |= PE_EF_TRANQED;
	} else if ( cent->pe.EffectFlags & PE_EF_TRANQED ) {
		if ( !Spirit_UpdateModel( cgs.spirit.tranqed, torso, "tag_head", ( intptr_t )cent ) ) {
			cent->pe.EffectFlags &= ~PE_EF_TRANQED;
		}
	}
}

/*
===============
CG_Player
===============
*/
void CG_Player( centity_t *cent ) {
	// Golliwog: Modified for agent effects.
	clientInfo_t	   *ci;
	refEntity_t			legs;
	refEntity_t			torso;
	refEntity_t			head;
	int					clientNum;
	int					renderfx;
	bg_q3f_agentstate_t agentState;
	qboolean			hasAgentState = qfalse;
	qboolean			shadow		  = qfalse;
	float				shadowPlane	  = 0.0f;
	qboolean			corpse;
	int					team, cls;
	qboolean			movingWhileInvis = qfalse;
	float				moveOpacity		 = 0.0f;

	// the client number is stored in clientNum.  It can't be derived
	// from the entity number, because a single client may have
	// multiple corpses on the level using the same clientinfo
	clientNum = cent->currentState.clientNum;
	if ( clientNum < 0 || clientNum >= MAX_CLIENTS ) {
		CG_Error( "Bad clientNum on player entity" );
	}
	ci = &cgs.clientinfo[clientNum];

	if ( cent->currentState.eType == ET_Q3F_CORPSE ) {
		corpse = qtrue;
		team   = cent->currentState.modelindex;
		cls	   = cent->currentState.modelindex2;
	} else {
		corpse = qfalse;
		team   = ci->team;
		cls	   = cent->currentState.otherEntityNum2; // ci->cls?
	}

	// it is possible to see corpses from disconnected players that may
	// not have valid clientinfo (Golliwog: Or unteamed players)
	if ( !ci->infoValid || !( cgs.teams & ( 1 << team ) ) || ( cent->currentState.eFlags & EF_Q3F_NOSPAWN ) ) {
		if ( cg_debugAnim.integer && !ci->infoValid ) {
			CG_Printf( BOX_PRINT_MODE_CHAT, "Invalid clientinfo for %d (%s)\n.", clientNum,
					   corpse ? "corpse" : "player" );
		}
		return;
	}
	// Golliwog: Check the class is valid too
	if ( !CG_Q3F_IsValidPlayerClass( cls ) || !( cgs.classes & ( 1 << cls ) ) ) {
		if ( cg_debugAnim.integer ) {
			CG_Printf( BOX_PRINT_MODE_CHAT, "Invalid class (%d) for %d (%s)\n.", cls, clientNum,
					   corpse ? "corpse" : "player" );
		}
		return;
	}

	if ( !corpse ) {
		hasAgentState = CG_Q3F_GetAgentStateForEntity( cent, &agentState );

		{
			int gasClass, gasTeam;

			if ( CG_Q3F_GetGasOverride( cent, &gasClass, &gasTeam ) ) {
				cls = gasClass;
				if ( gasTeam ) {
					team = gasTeam;
				}
			}
		}
	}

	if ( hasAgentState ) {
		movingWhileInvis = CG_Q3F_AgentMovingInvis( &cent->currentState, &agentState, &moveOpacity );
	}

	// get the player model information
	renderfx = 0;
	if ( cent->currentState.number == cg.snap->ps.clientNum ) {
		if ( CG_IsFirstPersonSelf( cent ) ) {
			renderfx = RF_THIRD_PERSON; // only draw in mirrors
		} else if ( cg_cameraMode.integer ) {
			return;
		}
	}

	memset( &legs, 0, sizeof( legs ) );
	memset( &torso, 0, sizeof( torso ) );
	memset( &head, 0, sizeof( head ) );

	// get the rotation information
	CG_PlayerAngles( cent, cls, legs.axis, torso.axis, head.axis );

	// get the animation state (after rotation, to allow feet shuffle)
	CG_PlayerAnimation( cent, cls, &legs, &torso, hasAgentState ? &agentState : NULL );

	if ( !corpse ) {
		CG_PlayerSprites( cent, hasAgentState ? &agentState : NULL );
	}

	// no shadows when invisible (Golliwog: That includes agent invisible)
	if ( !( cent->currentState.powerups & ( 1 << PW_INVIS ) ) && !( cent->currentState.eFlags & EF_Q3F_INVISIBLE ) &&
		 !corpse && !( cent->currentState.eFlags & EF_DEAD ) ) {
		shadow = CG_ShadowMark( cent->lerpOrigin, 15, 128, &shadowPlane );
	}

	// add a water splash if partially in and out of water
	CG_PlayerSplash( cent );

	if ( cg_shadows.integer == 3 && shadow ) {
		renderfx |= RF_SHADOW_PLANE;
	}
	renderfx |= RF_LIGHTING_ORIGIN; // use the same origin for all
	renderfx |= RF_NOSKYPORTAL;		// RR2DO2

	//
	// add the legs
	//
	legs.hModel		= *CG_Q3F_LegsModel( cls );
	legs.customSkin = *CG_Q3F_LegsSkin( cls );

	VectorCopy( cent->lerpOrigin, legs.origin );
	VectorCopy( legs.origin, legs.oldorigin );

	VectorCopy( cent->lerpOrigin, legs.lightingOrigin );
	legs.shadowPlane = shadowPlane;
	legs.renderfx	 = renderfx;
	VectorCopy( legs.origin, legs.oldorigin ); // don't positionally lerp at all

	memcpy( legs.shaderRGBA, CG_Q3F_LegsColour( cls, team ), 3 );
	legs.shaderRGBA[3] = 255.0;

	if ( hasAgentState ) {
		CG_Q3F_AddRefEntityWithAgentEffect( &legs, cent, &cent->currentState, &agentState, team, 0, movingWhileInvis,
											moveOpacity );
	} else {
		CG_AddRefEntityWithPowerups( &legs, &cent->currentState, team );
	}

	// if the model failed, allow the default nullmodel to be displayed
	if ( !legs.hModel ) {
		return;
	}

	//
	// add the torso
	//
	torso.hModel = *CG_Q3F_TorsoModel( cls );
	if ( !torso.hModel ) {
		return;
	}

	torso.customSkin = *CG_Q3F_TorsoSkin( cls );

	VectorCopy( cent->lerpOrigin, torso.lightingOrigin );

	CG_PositionRotatedEntityOnTag( &torso, &legs, "tag_torso" );
	VectorCopy( torso.origin, torso.oldorigin );

	torso.shadowPlane = shadowPlane;
	torso.renderfx	  = renderfx;

	memcpy( torso.shaderRGBA, CG_Q3F_TorsoColour( cls, team ), 3 );
	torso.shaderRGBA[3] = 255.0;

	if ( hasAgentState ) {
		/*newModel = */ CG_Q3F_AddRefEntityWithAgentEffect( &torso, cent, &cent->currentState, &agentState, team, 1,
															movingWhileInvis, moveOpacity );
	} else {
		CG_AddRefEntityWithPowerups( &torso, &cent->currentState, team );
	}

	// RR2DO2: get tag_pack for usage with attached goal objects
	if ( !( cent->currentState.eFlags & EF_DEAD ) ) {
		trap_R_LerpTag( &ci->tag_pack, &torso, "tag_pack", 0 );
		VectorCopy( torso.origin, ci->torso_refent.origin );
		VectorCopy( torso.axis[0], ci->torso_refent.axis[0] );
		VectorCopy( torso.axis[1], ci->torso_refent.axis[1] );
		VectorCopy( torso.axis[2], ci->torso_refent.axis[2] );
		ci->torso_backlerp = torso.backlerp;
	}

	//
	// add the head
	//
	head.hModel = *CG_Q3F_HeadModel( cls );
	if ( !head.hModel ) {
		return;
	}

	VectorCopy( cent->lerpOrigin, head.lightingOrigin );

	CG_PositionRotatedEntityOnTag( &head, &torso, "tag_head" );
	VectorCopy( head.origin, head.oldorigin );

	head.shadowPlane = shadowPlane;
	head.renderfx	 = renderfx;

	memcpy( head.shaderRGBA, CG_Q3F_HeadColour( cls, team ), 3 );
	head.shaderRGBA[3] = 255.0;

	if ( hasAgentState ) {
		CG_Q3F_AddRefEntityWithAgentEffect( &head, cent, &cent->currentState, &agentState, team, 2, movingWhileInvis,
											moveOpacity );
	} else {
		CG_AddRefEntityWithPowerups( &head, &cent->currentState, team );
	}

	// add the gun / barrel / flash
	//
	// add weapon if the player is alive
	if ( !( cent->currentState.eFlags & EF_DEAD ) ) {
		CG_AddPlayerWeapon( &torso, NULL, cent, team, hasAgentState ? &agentState : NULL, movingWhileInvis,
							moveOpacity );
	}

	// add powerups floating behind the player
	if ( !corpse ) {
		CG_PlayerPowerups( cent, &torso );
		CG_AddPlayerEffects( cent, &torso );
	}

	// add backpack if the player is alive
	if ( !( cent->currentState.eFlags & EF_DEAD ) ) {
		CG_Q3F_AddBackPack( cent, ci, cls, team, renderfx, hasAgentState ? &agentState : NULL, movingWhileInvis,
							moveOpacity );
	}
	// add the bounding box (if cg_drawBBox is 1)
	if ( cg_drawBBox.integer ) {
		CG_AddBoundingBox( cent, CG_TeamColor( team ) );
	}
}

//=====================================================================

/*
===============
CG_ResetPlayerEntity

A player just came into view or teleported, so reset all animation info
===============
*/
void CG_ResetPlayerEntity( centity_t *cent ) {
	cent->errorTime	   = -99999; // guarantee no error decay added
	cent->extrapolated = qfalse;

	if ( !( cent->currentState.eFlags & EF_DEAD ) ) {
		memset( &cent->pe.legs, 0, sizeof( cent->pe.legs ) );
		cent->pe.legs.yawAngle	 = cent->lerpAngles[YAW];
		cent->pe.legs.yawing	 = qfalse;
		cent->pe.legs.pitchAngle = 0;
		cent->pe.legs.pitching	 = qfalse;

		memset( &cent->pe.torso, 0, sizeof( cent->pe.torso ) );
		cent->pe.torso.yawAngle	  = cent->lerpAngles[YAW];
		cent->pe.torso.yawing	  = qfalse;
		cent->pe.torso.pitchAngle = cent->lerpAngles[PITCH];
		cent->pe.torso.pitching	  = qfalse;

		// Barrel/minigun state lives outside the leg/torso lerp frames.
		cent->pe.barrelTime		= cg.time;
		cent->pe.barrelAngle	= 0;
		cent->pe.barrelSpinning = qfalse;
		cent->pe.barrelCoasting = qfalse;
		cent->pe.flameFiring	= qfalse;
		cent->pe.minigunTime	= 0;
	}

	BG_EvaluateTrajectory( &cent->currentState.pos, cg.time, cent->lerpOrigin );
	BG_EvaluateTrajectory( &cent->currentState.apos, cg.time, cent->lerpAngles );

	VectorCopy( cent->lerpOrigin, cent->rawOrigin );
	VectorCopy( cent->lerpAngles, cent->rawAngles );

	cent->pe.EffectFlags = 0;

	if ( cg_debugPosition.integer ) {
		CG_Printf( BOX_PRINT_MODE_CHAT, "%i ResetPlayerEntity yaw=%i\n", cent->currentState.number,
				   cent->pe.torso.yawAngle );
	}
}
