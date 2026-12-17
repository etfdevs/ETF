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
 * UI-side F2R reader.
 *
 * Menu class previews only need the idle clips: the standing leg idle and
 * the default-weapon idle on the torso.  Spirit tags and the other animation
 * data are parsed past but not stored, so the UI module stays independent of
 * the cgame Spirit system.
 */

#include "ui_local.h"

static F2RDef_t uiF2RScripts[MAX_F2R];
static int		uiF2RCount;

void PC_SourceError( int handle, const char *format, ... );

/*
===============
UI_F2R_IsIdleAnimation
===============
*/
static qboolean UI_F2R_IsIdleAnimation( int animNumber ) {
	switch ( animNumber ) {
		case ANI_MOVE_IDLESTAND:
		case ANI_WEAPON_AXE_IDLE:
		case ANI_WEAPON_KNIFE_IDLE:
		case ANI_WEAPON_SYRINGE_IDLE:
		case ANI_WEAPON_WRENCH_IDLE:
		case ANI_WEAPON_SHOTGUN_IDLE:
		case ANI_WEAPON_SSHOTGUN_IDLE:
		case ANI_WEAPON_NAILGUN_IDLE:
		case ANI_WEAPON_SNAILGUN_IDLE:
		case ANI_WEAPON_GLAUNCHER_IDLE:
		case ANI_WEAPON_RLAUNCHER_IDLE:
		case ANI_WEAPON_SRIFLE_IDLE:
		case ANI_WEAPON_RAILGUN_IDLE:
		case ANI_WEAPON_FTHROWER_IDLE:
		case ANI_WEAPON_MINIGUN_IDLE:
		case ANI_WEAPON_ARIFLE_IDLE:
		case ANI_WEAPON_DARTGUN_IDLE:
		case ANI_WEAPON_PLAUNCHER_IDLE:
		case ANI_WEAPON_NAPCANNON_IDLE:
			return qtrue;
		default:
			return qfalse;
	}
}

/*
===============
UI_F2R_SkipBlock

The opening brace has already been consumed.
===============
*/
static qboolean UI_F2R_SkipBlock( int handle ) {
	pc_token_t token;
	int		   depth = 1;

	while ( depth > 0 ) {
		if ( !trap_PC_ReadToken( handle, &token ) ) {
			return qfalse;
		}

		if ( token.string[0] == '{' ) {
			depth++;
		} else if ( token.string[0] == '}' ) {
			depth--;
		}
	}

	return qtrue;
}

/*
===============
UI_F2R_ParseAnimation
===============
*/
static qboolean UI_F2R_ParseAnimation( int handle, const char *F2RFile, F2RDef_t *F2RScript, int animNumber ) {
	pc_token_t	 token;
	int			 firstFrame, numFrames, loopFrames, fps, reversed, flipflop;
	animation_t *animation;

	if ( !PC_Int_Parse( handle, &firstFrame ) || !PC_Int_Parse( handle, &numFrames ) ||
		 !PC_Int_Parse( handle, &loopFrames ) || !PC_Int_Parse( handle, &fps ) || !PC_Int_Parse( handle, &reversed ) ||
		 !PC_Int_Parse( handle, &flipflop ) ) {
		return qfalse;
	}

	if ( !trap_PC_ReadToken( handle, &token ) || token.string[0] != '{' ) {
		PC_SourceError( handle, "missing animation block in F2R file '%s'", F2RFile );
		return qfalse;
	}

	// Spirit tags and other effect data live inside this block.
	if ( !UI_F2R_SkipBlock( handle ) ) {
		PC_SourceError( handle, "unterminated animation block in F2R file '%s'", F2RFile );
		return qfalse;
	}

	if ( animNumber < 1 || animNumber > ANI_NUM || !UI_F2R_IsIdleAnimation( animNumber ) ) {
		return qtrue;
	}

	if ( F2RScript->animations[animNumber - 1] ) {
		return qtrue;
	}

	if ( fps <= 0 ) {
		Com_Printf( "^3Bad F2R animation %i in '%s': invalid fps %i\n", animNumber, F2RFile, fps );
		return qtrue;
	}

	animation = ( animation_t * )UI_Alloc( sizeof( animation_t ) );
	if ( !animation ) {
		Com_Printf( "^3F2R animation allocation failed: %s\n", F2RFile );
		return qfalse;
	}

	animation->animNumber = animNumber;
	animation->firstFrame = firstFrame;
	animation->numFrames  = numFrames;
	animation->loopFrames = loopFrames;
	animation->frameLerp = animation->initialLerp = 1000 / ( float )fps;
	animation->reversed							  = reversed;
	animation->flipflop							  = flipflop;

	F2RScript->animations[animNumber - 1] = animation;
	F2RScript->numAnims++;

	return qtrue;
}

/*
===============
UI_F2R_ParseAnimations
===============
*/
static qboolean UI_F2R_ParseAnimations( int handle, const char *F2RFile, F2RDef_t *F2RScript ) {
	pc_token_t token;

	if ( !trap_PC_ReadToken( handle, &token ) || token.string[0] != '{' ) {
		PC_SourceError( handle, "missing '{' in animations section of F2R file '%s'", F2RFile );
		return qfalse;
	}

	while ( 1 ) {
		if ( !trap_PC_ReadToken( handle, &token ) ) {
			PC_SourceError( handle, "unexpected end of F2R file '%s'", F2RFile );
			return qfalse;
		}

		if ( token.string[0] == '}' ) {
			return qtrue;
		}

		if ( token.type != TT_NUMBER ) {
			PC_SourceError( handle, "expected integer but found %s", token.string );
			return qfalse;
		}

		if ( !UI_F2R_ParseAnimation( handle, F2RFile, F2RScript, token.intvalue ) ) {
			return qfalse;
		}
	}
}

/*
===============
UI_ParseF2RFile
===============
*/
static F2RDef_t *UI_ParseF2RFile( const char *F2RFile ) {
	pc_token_t token;
	int		   handle;
	F2RDef_t  *F2RScript;
	qboolean   haveToken = qfalse;
	qboolean   ok		 = qtrue;

	handle = trap_PC_LoadSource( F2RFile );
	if ( !handle ) {
		return NULL;
	}

	if ( uiF2RCount >= MAX_F2R ) {
		Com_Printf( "^3Too many F2R files; skipping '%s'\n", F2RFile );
		trap_PC_FreeSource( handle );
		return NULL;
	}

	F2RScript = &uiF2RScripts[uiF2RCount];
	memset( F2RScript, 0, sizeof( *F2RScript ) );
	Q_strncpyz( F2RScript->F2RFile, F2RFile, sizeof( F2RScript->F2RFile ) );

	while ( ok && ( haveToken || trap_PC_ReadToken( handle, &token ) ) ) {
		haveToken = qfalse;

		if ( token.string[0] == '}' ) {
			break;
		}

		if ( !Q_stricmp( token.string, "animations" ) ) {
			if ( !UI_F2R_ParseAnimations( handle, F2RFile, F2RScript ) ) {
				ok = qfalse;
			}
			continue;
		}

		// Skip sections such as init/client/spirittags that the UI does not use.
		if ( trap_PC_ReadToken( handle, &token ) ) {
			if ( token.string[0] == '{' ) {
				if ( !UI_F2R_SkipBlock( handle ) ) {
					ok = qfalse;
				}
			} else {
				haveToken = qtrue;
			}
		} else {
			break;
		}
	}

	trap_PC_FreeSource( handle );

	if ( !ok ) {
		memset( F2RScript, 0, sizeof( *F2RScript ) );
		return NULL;
	}

	uiF2RCount++;
	return F2RScript;
}

/*
===============
UI_LoadF2RFile
===============
*/
static F2RDef_t *UI_LoadF2RFile( const char *modelFile ) {
	char F2RFile[256];
	int	 i;

	COM_StripExtension( modelFile, F2RFile, sizeof( F2RFile ) );
	Q_strcat( F2RFile, sizeof( F2RFile ), ".f2r" );

	// Avoid parsing the same file again when a model is registered twice.
	for ( i = 0; i < uiF2RCount; i++ ) {
		if ( !Q_stricmp( uiF2RScripts[i].F2RFile, F2RFile ) ) {
			return NULL;
		}
	}

	return UI_ParseF2RFile( F2RFile );
}

/*
===============
F2R_GetForModel
===============
*/
F2RDef_t *F2R_GetForModel( qhandle_t model ) {
	int i;

	if ( !model ) {
		return NULL;
	}

	for ( i = 0; i < uiF2RCount; i++ ) {
		if ( uiF2RScripts[i].model == model ) {
			return &uiF2RScripts[i];
		}
	}

	return NULL;
}

/*
===============
trap_R_RegisterModel

Wrapper around trap_R_RealRegisterModel that also parses the matching F2R
animation data.
===============
*/
qhandle_t trap_R_RegisterModel( const char *name ) {
	F2RDef_t *F2RScript;
	qhandle_t model;

	F2RScript = UI_LoadF2RFile( name );
	model	  = trap_R_RealRegisterModel( name );

	if ( F2RScript ) {
		F2RScript->model = model;
	}

	return model;
}
