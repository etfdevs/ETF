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

// ui_players.c

#include "ui_local.h"

#define UI_CLASS_PREVIEW_TURNTABLE_MS 12000

F2RDef_t *F2R_GetForModel( qhandle_t model );

/*
======================
UI_PositionEntityOnTag
======================
*/
static void UI_PositionEntityOnTag( refEntity_t *entity, /*const */ refEntity_t *parent, const char *tagName ) {
	int			  i;
	orientation_t lerped;

	// lerp the tag
	trap_CM_LerpTag( &lerped, parent, tagName, 0 );

	// FIXME: allow origin offsets along tag?
	VectorCopy( parent->origin, entity->origin );
	for ( i = 0; i < 3; i++ ) {
		VectorMA( entity->origin, lerped.origin[i], parent->axis[i], entity->origin );
	}

	// cast away const because of compiler problems
	MatrixMultiply( lerped.axis, parent->axis, entity->axis );
	entity->backlerp = parent->backlerp;
}

/*
======================
UI_PositionRotatedEntityOnTag
======================
*/
static void UI_PositionRotatedEntityOnTag( refEntity_t *entity, /*const */ refEntity_t *parent, const char *tagName ) {
	int			  i;
	orientation_t lerped;
	matrix3_t	  tempAxis;

	// lerp the tag
	trap_CM_LerpTag( &lerped, parent, tagName, 0 );

	// FIXME: allow origin offsets along tag?
	VectorCopy( parent->origin, entity->origin );
	for ( i = 0; i < 3; i++ ) {
		VectorMA( entity->origin, lerped.origin[i], parent->axis[i], entity->origin );
	}

	// cast away const because of compiler problems
	MatrixMultiply( entity->axis, parent->axis, tempAxis );
	MatrixMultiply( lerped.axis, tempAxis, entity->axis );
}

/*
====================
UI_ClassWeaponIdleAnim
====================
*/
static int UI_ClassWeaponIdleAnim( int weaponNum ) {
	switch ( weaponNum ) {
		case WP_AXE:
			return ANI_WEAPON_AXE_IDLE;
		case WP_SHOTGUN:
			return ANI_WEAPON_SHOTGUN_IDLE;
		case WP_SUPERSHOTGUN:
			return ANI_WEAPON_SSHOTGUN_IDLE;
		case WP_NAILGUN:
			return ANI_WEAPON_NAILGUN_IDLE;
		case WP_SUPERNAILGUN:
			return ANI_WEAPON_SNAILGUN_IDLE;
		case WP_GRENADE_LAUNCHER:
			return ANI_WEAPON_GLAUNCHER_IDLE;
		case WP_ROCKET_LAUNCHER:
			return ANI_WEAPON_RLAUNCHER_IDLE;
		case WP_SNIPER_RIFLE:
			return ANI_WEAPON_SRIFLE_IDLE;
		case WP_RAILGUN:
			return ANI_WEAPON_RAILGUN_IDLE;
		case WP_FLAMETHROWER:
			return ANI_WEAPON_FTHROWER_IDLE;
		case WP_MINIGUN:
			return ANI_WEAPON_MINIGUN_IDLE;
		case WP_ASSAULTRIFLE:
			return ANI_WEAPON_ARIFLE_IDLE;
		case WP_DARTGUN:
			return ANI_WEAPON_DARTGUN_IDLE;
		case WP_PIPELAUNCHER:
			return ANI_WEAPON_PLAUNCHER_IDLE;
		case WP_NAPALMCANNON:
			return ANI_WEAPON_NAPCANNON_IDLE;
		default:
			return 0;
	}
}

/*
====================
UI_RegisterWeapon
====================
*/
static void UI_RegisterWeapon( int weaponNum ) {
	gitem_t *item;
	char	 path[MAX_QPATH];

	if ( weaponNum <= WP_NONE || weaponNum >= WP_NUM_WEAPONS ) {
		return;
	}

	if ( uiInfo.weaponModels[weaponNum] ) {
		return;
	}

	for ( item = bg_itemlist + 1; item->classname; item++ ) {
		if ( item->giType == IT_WEAPON && item->giTag == weaponNum ) {
			break;
		}
	}

	if ( !item->classname ) {
		return;
	}

	uiInfo.weaponModels[weaponNum] = trap_R_RegisterModel( item->world_model[0] );

	if ( weaponNum != WP_AXE ) {
		COM_StripExtension( item->world_model[0], path, sizeof( path ) );
		Q_strcat( path, sizeof( path ), "_barrel.md3" );
		uiInfo.weaponBarrelModels[weaponNum] = trap_R_RegisterModel( path );
	}
}

/*
==========================
UI_Q3F_RegisterClassModels
==========================
*/
qboolean UI_Q3F_RegisterClassModels( int classNum ) {
	qboolean			  noErrors = qtrue;
	bg_q3f_playerclass_t *cls;
	char				  filename[MAX_QPATH], f2rname[MAX_QPATH];
	fileHandle_t		  skinColourHandle;
	int					  lores, weaponIdle;

	if ( classNum <= Q3F_CLASS_NULL || classNum >= Q3F_CLASS_MAX ) {
		return qfalse;
	}

	cls = bg_q3f_classlist[classNum];
	if ( !cls ) {
		return qfalse;
	}

	//
	// Load models - F2R automatically loads the idle animation data
	//

	// Load legs
	Com_sprintf( filename, sizeof( filename ), "models/classes/%s/lower.md3", cls->commandstring );
	uiInfo.modelcache[classNum][0] = trap_R_RegisterModel( filename );
	if ( !uiInfo.modelcache[classNum][0] ) {
		Com_Printf( "^3Leg model load failure: %s\n", filename );
		noErrors = qfalse;
	} else {
		// Find F2RDef_t belonging to this model
		uiInfo.f2rcache[classNum][0] = F2R_GetForModel( uiInfo.modelcache[classNum][0] );
		if ( !uiInfo.f2rcache[classNum][0] ) {
			COM_StripExtension( filename, f2rname, sizeof( f2rname ) );
			Q_strcat( f2rname, sizeof( f2rname ), ".f2r" );
			Com_Printf( "^3Leg model F2R load failure: %s\n", f2rname );
			noErrors = qfalse;
		}
	}

	// Load torso
	Com_sprintf( filename, sizeof( filename ), "models/classes/%s/upper.md3", cls->commandstring );
	uiInfo.modelcache[classNum][1] = trap_R_RegisterModel( filename );
	if ( !uiInfo.modelcache[classNum][1] ) {
		Com_Printf( "^3Torso model load failure: %s\n", filename );
		noErrors = qfalse;
	} else {
		// Find F2RDef_t belonging to this model
		uiInfo.f2rcache[classNum][1] = F2R_GetForModel( uiInfo.modelcache[classNum][1] );
		if ( !uiInfo.f2rcache[classNum][1] ) {
			COM_StripExtension( filename, f2rname, sizeof( f2rname ) );
			Q_strcat( f2rname, sizeof( f2rname ), ".f2r" );
			Com_Printf( "^3Torso model F2R load failure: %s\n", f2rname );
			noErrors = qfalse;
		}
	}

	// Load head
	Com_sprintf( filename, sizeof( filename ), "models/classes/%s/head.md3", cls->commandstring );
	uiInfo.modelcache[classNum][2] = trap_R_RegisterModel( filename );
	if ( !uiInfo.modelcache[classNum][2] ) {
		Com_Printf( "^3Head model load failure: %s\n", filename );
		noErrors = qfalse;
	}

	//
	// Load skins
	//

	lores = trap_Cvar_VariableValue( "r_loresskins" );

	// Load legs skin
	Com_sprintf( filename, sizeof( filename ),
				 lores ? "models/classes/%s/lower_lores.skin" : "models/classes/%s/lower.skin", cls->commandstring );
	uiInfo.skincache[classNum][0] = trap_R_RegisterSkin( filename );
	if ( !uiInfo.skincache[classNum][0] ) {
		Com_Printf( "^3Leg skin load failure: %s\n", filename );
		noErrors = qfalse;
	}

	// Load torso skin
	Com_sprintf( filename, sizeof( filename ),
				 lores ? "models/classes/%s/upper_lores.skin" : "models/classes/%s/upper.skin", cls->commandstring );
	uiInfo.skincache[classNum][1] = trap_R_RegisterSkin( filename );
	if ( !uiInfo.skincache[classNum][1] ) {
		Com_Printf( "^3Torso skin load failure: %s\n", filename );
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
						uiInfo.skincolours[classNum][teamNum][i][j] = ( byte )token.intvalue;
					}
				}
			}
		}

		trap_PC_FreeSource( skinColourHandle );
	} else {
		Com_Printf( "^3Skin colour load failure: %s\n", filename );
		noErrors = qfalse;
	}

	if ( noErrors ) {
		weaponIdle = UI_ClassWeaponIdleAnim( cls->defweapon );
		if ( !uiInfo.f2rcache[classNum][0] || !uiInfo.f2rcache[classNum][0]->animations[ANI_MOVE_IDLESTAND - 1] ||
			 !uiInfo.f2rcache[classNum][1] || weaponIdle < 1 ||
			 !uiInfo.f2rcache[classNum][1]->animations[weaponIdle - 1] ) {
			Com_Printf( "^3Class model idle animation load failure: %s\n", cls->commandstring );
			noErrors = qfalse;
		}
	}

	return noErrors;
}

/*
==========================
UI_Q3F_EnsureClassModels
==========================
*/
qboolean UI_Q3F_EnsureClassModels( int classNum ) {
	if ( classNum <= Q3F_CLASS_NULL || classNum >= Q3F_CLASS_MAX ) {
		return qfalse;
	}

	if ( !uiInfo.classModelsRegistered[classNum] ) {
		uiInfo.classModelsRegistered[classNum] = qtrue;
		uiInfo.classModelsAvailable[classNum]  = UI_Q3F_RegisterClassModels( classNum );
	}

	return uiInfo.classModelsAvailable[classNum];
}

/*
===============
UI_ClassPreviewFrame

Maps a sequence frame into the MD3 frame range, honoring F2R loop flags.
===============
*/
static int UI_ClassPreviewFrame( const animation_t *anim, int sequenceFrame ) {
	int totalFrames = anim->numFrames * ( anim->flipflop ? 2 : 1 );

	if ( sequenceFrame < 0 ) {
		sequenceFrame = 0;
	} else if ( sequenceFrame >= totalFrames ) {
		sequenceFrame %= totalFrames;
	}

	if ( anim->flipflop && sequenceFrame >= anim->numFrames ) {
		sequenceFrame = ( anim->numFrames * 2 - 1 ) - sequenceFrame;
	}

	if ( anim->reversed ) {
		sequenceFrame = anim->numFrames - 1 - ( sequenceFrame % anim->numFrames );
	}

	if ( sequenceFrame < 0 || sequenceFrame >= anim->numFrames ) {
		sequenceFrame = 0;
	}

	return anim->firstFrame + sequenceFrame;
}

/*
===============
UI_ClassPreviewFrames

Computes an interpolated idle frame pair.  Menu previews do not need the full
player animation state machine; looping idle clips are enough.
===============
*/
static void UI_ClassPreviewFrames( const animation_t *anim, int time, int *oldFrame, int *frame, float *backlerp ) {
	int	  loopFrames, cycleMs, phase, sequenceIndex;
	float framePos, fraction;

	*oldFrame = *frame = 0;
	*backlerp		   = 0.0f;

	if ( !anim || anim->numFrames <= 0 || anim->frameLerp <= 0.0f ) {
		return;
	}

	// Non-looping clips hold their final frame; one-frame weapon idles are static.
	if ( anim->loopFrames <= 0 || anim->numFrames == 1 ) {
		*oldFrame = *frame = anim->firstFrame + anim->numFrames - 1;
		return;
	}

	loopFrames = anim->loopFrames > anim->numFrames ? anim->numFrames : anim->loopFrames;
	cycleMs	   = ( int )( loopFrames * anim->frameLerp );
	if ( cycleMs <= 0 ) {
		*oldFrame = *frame = anim->firstFrame + anim->numFrames - 1;
		return;
	}

	phase = time % cycleMs;
	if ( phase < 0 ) {
		phase += cycleMs;
	}

	framePos	  = ( float )phase / anim->frameLerp;
	sequenceIndex = ( int )framePos;
	if ( sequenceIndex >= loopFrames ) {
		sequenceIndex = 0;
	}
	fraction = framePos - ( float )( int )framePos;

	// Loop only the tail when loopFrames is a subset of the clip.
	{
		int firstLoopFrame = anim->numFrames - loopFrames;
		int nextIndex	   = firstLoopFrame + ( ( sequenceIndex + 1 >= loopFrames ) ? 0 : sequenceIndex + 1 );

		*oldFrame = UI_ClassPreviewFrame( anim, firstLoopFrame + sequenceIndex );
		*frame	  = UI_ClassPreviewFrame( anim, nextIndex );
	}
	*backlerp = 1.0f - fraction;
}

/*
===============
UI_DrawClassModelImage
===============
*/
static void UI_DrawClassModelImage( float x, float y, float w, float h, int classNum ) {
	float	  fitW, fitH, fitX, fitY;
	qhandle_t image;

	if ( classNum < Q3F_CLASS_RECON || classNum > Q3F_CLASS_CIVILIAN ) {
		return;
	}

	image = uiInfo.ModelImages[classNum];
	if ( !image ) {
		return;
	}

	fitW = w;
	fitH = h;
	fitX = x;
	fitY = y;

	// Class renders are 256x512; preserve their 1:2 aspect inside the frame.
	if ( w > 0.f && h > 0.f ) {
		const float aspect = 0.5f;

		if ( w / h > aspect ) {
			fitW = h * aspect;
			fitX = x + ( w - fitW ) * 0.5f;
		} else {
			fitH = w / aspect;
			fitY = y + ( h - fitH ) * 0.5f;
		}
	}

	UI_AdjustFrom640( &fitX, &fitY, &fitW, &fitH );
	trap_R_DrawStretchPic( fitX, fitY, fitW, fitH, 0, 0, 1, 1, image );
}

/*
===============
UI_DrawPlayerTeam
===============
*/
static int UI_DrawPlayerTeam( void ) {
	uiClientState_t cs;
	char			info[MAX_INFO_STRING];
	int				team;

	trap_GetClientState( &cs );
	if ( cs.clientNum < 0 || cs.clientNum >= MAX_CLIENTS ) {
		return Q3F_TEAM_RED;
	}

	trap_GetConfigString( CS_PLAYERS + cs.clientNum, info, sizeof( info ) );
	team = Q_atoi( Info_ValueForKey( info, "t" ) );
	if ( team < Q3F_TEAM_RED || team > Q3F_TEAM_GREEN ) {
		team = Q3F_TEAM_RED;
	}

	return team;
}

/*
===============
UI_DrawPlayer
===============
*/
void UI_DrawPlayer( float x, float y, float w, float h, int classNum, int time ) {
	refdef_t			  refdef;
	refEntity_t			  legs;
	refEntity_t			  torso;
	refEntity_t			  head;
	refEntity_t			  gun;
	refEntity_t			  barrel;
	vec3_t				  origin, angles;
	int					  renderfx;
	int					  team;
	int					  weaponNum, weaponIdle;
	qhandle_t			  barrelModel;
	bg_q3f_playerclass_t *cls;
	F2RDef_t			 *legsScript, *torsoScript;
	animation_t			 *legsAnim, *torsoAnim;

	if ( classNum < Q3F_CLASS_RECON || classNum > Q3F_CLASS_CIVILIAN ) {
		return;
	}

	if ( trap_Cvar_VariableValue( "ui_class_models" ) == 0.0f || !UI_Q3F_EnsureClassModels( classNum ) ||
		 !uiInfo.modelcache[classNum][0] || !uiInfo.modelcache[classNum][1] || !uiInfo.modelcache[classNum][2] ) {
		UI_DrawClassModelImage( x, y, w, h, classNum );
		return;
	}

	cls = bg_q3f_classlist[classNum];
	if ( !cls ) {
		UI_DrawClassModelImage( x, y, w, h, classNum );
		return;
	}

	weaponNum	= cls->defweapon;
	weaponIdle	= UI_ClassWeaponIdleAnim( weaponNum );
	legsScript	= uiInfo.f2rcache[classNum][0];
	torsoScript = uiInfo.f2rcache[classNum][1];
	legsAnim	= legsScript ? legsScript->animations[ANI_MOVE_IDLESTAND - 1] : NULL;
	torsoAnim	= ( torsoScript && weaponIdle > 0 ) ? torsoScript->animations[weaponIdle - 1] : NULL;

	if ( !legsAnim || !torsoAnim ) {
		UI_DrawClassModelImage( x, y, w, h, classNum );
		return;
	}

	if ( weaponNum > WP_NONE && weaponNum < WP_NUM_WEAPONS ) {
		UI_RegisterWeapon( weaponNum );
	}

	team = UI_DrawPlayerTeam();

	UI_AdjustFrom640( &x, &y, &w, &h );
	if ( w <= 0.f || h <= 0.f ) {
		return;
	}

	memset( &refdef, 0, sizeof( refdef ) );
	memset( &legs, 0, sizeof( legs ) );
	memset( &torso, 0, sizeof( torso ) );
	memset( &head, 0, sizeof( head ) );
	memset( &gun, 0, sizeof( gun ) );
	memset( &barrel, 0, sizeof( barrel ) );

	refdef.rdflags = RDF_NOWORLDMODEL;

	AxisClear( refdef.viewaxis );

	refdef.x	  = x;
	refdef.y	  = y;
	refdef.width  = w;
	refdef.height = h;

	// Use a fixed vertical FOV and derive the horizontal FOV from the preview aspect.
	refdef.fov_y = 30.0f;
	refdef.fov_x = RAD2DEG( 2.0f * atan( tan( DEG2RAD( refdef.fov_y ) * 0.5f ) * ( w / h ) ) );

	// Fit the full body (including the class weapon) inside the preview frame.
	{
		const float tanHalfFovY = tan( DEG2RAD( refdef.fov_y ) * 0.5f );
		const float distHeight	= 32.5f / ( 0.88f * tanHalfFovY );
		const float distWidth	= 19.0f / ( 0.92f * tanHalfFovY * ( w / h ) );

		origin[0] = distHeight > distWidth ? distHeight : distWidth;
	}
	origin[1] = 0.0f;
	origin[2] = -7.0f;

	refdef.time = time;

	trap_R_ClearScene();

	// Idle frame pair for legs and torso.
	UI_ClassPreviewFrames( legsAnim, time, &legs.oldframe, &legs.frame, &legs.backlerp );
	UI_ClassPreviewFrames( torsoAnim, time, &torso.oldframe, &torso.frame, &torso.backlerp );

	// Horizontal turntable spin.  All body parts inherit the legs axis through
	// their tags, so the weapon and barrel rotate with the model.
	angles[PITCH] = 0.0f;
	angles[YAW]	  = 180.0f + ( float )( uiInfo.uiDC.realTime % UI_CLASS_PREVIEW_TURNTABLE_MS ) *
								 ( 360.0f / ( float )UI_CLASS_PREVIEW_TURNTABLE_MS );
	angles[ROLL]  = 0.0f;
	AnglesToAxis( angles, legs.axis );
	AxisClear( torso.axis );
	AxisClear( head.axis );

	renderfx = RF_NOSHADOW;

	//
	// add the legs
	//
	legs.hModel		= uiInfo.modelcache[classNum][0];
	legs.customSkin = uiInfo.skincache[classNum][0];
	memcpy( legs.shaderRGBA, uiInfo.skincolours[classNum][team - Q3F_TEAM_RED][0], 3 );
	legs.shaderRGBA[3] = 255.0f;

	VectorCopy( origin, legs.origin );
	VectorCopy( origin, legs.lightingOrigin );
	legs.renderfx = renderfx;
	VectorCopy( legs.origin, legs.oldorigin );

	trap_R_AddRefEntityToScene( &legs );

	//
	// add the torso
	//
	torso.hModel	 = uiInfo.modelcache[classNum][1];
	torso.customSkin = uiInfo.skincache[classNum][1];
	memcpy( torso.shaderRGBA, uiInfo.skincolours[classNum][team - Q3F_TEAM_RED][1], 3 );
	torso.shaderRGBA[3] = 255.0f;

	VectorCopy( origin, torso.lightingOrigin );
	torso.renderfx = renderfx;

	UI_PositionRotatedEntityOnTag( &torso, &legs, "tag_torso" );
	VectorCopy( torso.origin, torso.oldorigin );

	trap_R_AddRefEntityToScene( &torso );

	//
	// add the head
	//
	head.hModel = uiInfo.modelcache[classNum][2];
	memcpy( head.shaderRGBA, uiInfo.skincolours[classNum][team - Q3F_TEAM_RED][2], 3 );
	head.shaderRGBA[3] = 255.0f;

	VectorCopy( origin, head.lightingOrigin );
	head.renderfx = renderfx;

	UI_PositionRotatedEntityOnTag( &head, &torso, "tag_head" );

	trap_R_AddRefEntityToScene( &head );

	//
	// add the class weapon
	//
	if ( weaponNum > WP_NONE && weaponNum < WP_NUM_WEAPONS ) {
		gun.hModel = uiInfo.weaponModels[weaponNum];
		if ( gun.hModel ) {
			VectorCopy( origin, gun.lightingOrigin );
			gun.renderfx = renderfx;

			if ( weaponNum == WP_AXE ) {
				UI_PositionEntityOnTag( &gun, &torso, "tag_melee" );
			} else {
				UI_PositionEntityOnTag( &gun, &torso, "tag_weapon" );
			}

			VectorCopy( gun.origin, gun.oldorigin );

			trap_R_AddRefEntityToScene( &gun );

			barrelModel = uiInfo.weaponBarrelModels[weaponNum];
			if ( barrelModel ) {
				VectorCopy( origin, barrel.lightingOrigin );
				barrel.renderfx = renderfx;
				barrel.hModel	= barrelModel;

				UI_PositionEntityOnTag( &barrel, &gun, "tag_barrel" );

				trap_R_AddRefEntityToScene( &barrel );
			}
		}
	}

	//
	// add accent lights
	//
	origin[0] -= 100; // + = behind, - = in front
	origin[1] += 100; // + = left, - = right
	origin[2] += 100; // + = above, - = below
	trap_R_AddLightToScene( origin, 500, 1.0, 1.0, 1.0, 1.0, 0, 0 );

	origin[0] -= 100;
	origin[1] -= 100;
	origin[2] -= 100;
	trap_R_AddLightToScene( origin, 500, 1.0, 1.0, 0.0, 0.0, 0, 0 );

	trap_R_RenderScene( &refdef );
}

/*
===============
UI_DrawPlayerHead
===============
*/
void UI_DrawPlayerHead( float x, float y, float w, float h, int classNum, int time ) {
	refdef_t	refdef;
	refEntity_t head;
	vec3_t		mins, maxs, origin, angles;
	int			team;

	if ( classNum < Q3F_CLASS_RECON || classNum > Q3F_CLASS_CIVILIAN ) {
		return;
	}

	if ( trap_Cvar_VariableValue( "ui_class_models" ) == 0.0f || !UI_Q3F_EnsureClassModels( classNum ) ) {
		return;
	}

	memset( &head, 0, sizeof( head ) );
	head.hModel = uiInfo.modelcache[classNum][2];
	if ( !head.hModel ) {
		return;
	}

	team = UI_DrawPlayerTeam();
	memcpy( head.shaderRGBA, uiInfo.skincolours[classNum][team - Q3F_TEAM_RED][2], 3 );
	head.shaderRGBA[3] = 255.0f;

	// setup the refdef
	memset( &refdef, 0, sizeof( refdef ) );
	refdef.rdflags = RDF_NOWORLDMODEL;
	AxisClear( refdef.viewaxis );

	UI_AdjustFrom640( &x, &y, &w, &h );
	if ( w <= 0.f || h <= 0.f ) {
		return;
	}

	refdef.x	  = x;
	refdef.y	  = y;
	refdef.width  = w;
	refdef.height = h;

	uiInfo.uiDC.modelBounds( head.hModel, mins, maxs );

	origin[2] = -0.5f * ( mins[2] + maxs[2] );
	origin[1] = 0.5f * ( mins[1] + maxs[1] );
	origin[0] = ( 0.5f * ( maxs[2] - mins[2] ) ) / 0.12f;

	refdef.fov_x = 25;
	refdef.fov_y = 35;

	trap_R_ClearScene();

	refdef.time = time;

	VectorSet( angles, 0, 180, 0 );
	AnglesToAxis( angles, head.axis );

	VectorCopy( origin, head.origin );
	VectorCopy( origin, head.lightingOrigin );
	head.renderfx = RF_LIGHTING_ORIGIN | RF_NOSHADOW;
	VectorCopy( head.origin, head.oldorigin );

	trap_R_AddRefEntityToScene( &head );
	trap_R_RenderScene( &refdef );
}
