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

//
//
// gameinfo.c
//

#include "ui_local.h"

qboolean BG_LoadMapInfoFromFile( const char *rawmapname, const char *filename, displayContextDef_t *DC,
								 mapInfo_t *miList, int *index );

/*
=================
UI_ServersQsortCompare
=================
*/
static int QDECL UI_MapsQsortCompare( const void *arg1, const void *arg2 ) {
	const mapInfo_t *a1 = ( const mapInfo_t * )arg1;
	const mapInfo_t *a2 = ( const mapInfo_t * )arg2;

	return ( Q_stricmp( a1->mapName, a2->mapName ) );
}

/*
===============
UI_ParseMapinfo
===============
*/
void UI_ParseMapInfo( void ) {
	int	  numdirs;
	char  filename[MAX_QPATH], rawmapname[MAX_QPATH];
	char  dirlist[MAX_MAPLIST];
	char *dirptr;
	int	  i;
	int	  dirlen;

	uiInfo.mapCount = 0;

	// get all mapinfos from .mapinfo files
	numdirs = trap_FS_GetFileList( MAPINFODIR, MAPINFOEXT, dirlist, sizeof( dirlist ) );
	dirptr	= dirlist;
	for ( i = 0; i < numdirs && uiInfo.mapCount < MAX_MAPS; i++ ) {
		dirlen = strlen( dirptr );
		Com_sprintf( filename, sizeof( filename ), "%s/%s", MAPINFODIR, dirptr );
		COM_StripExtension( dirptr, rawmapname, sizeof( rawmapname ) );
		BG_LoadMapInfoFromFile( rawmapname, filename, &uiInfo.uiDC, uiInfo.mapList, &uiInfo.mapCount );
		dirptr += dirlen + 1;
	}
	trap_Print( va( "%i mapinfos parsed\n", uiInfo.mapCount ) );
	if ( UI_OutOfMemory() ) {
		trap_Print( S_COLOR_YELLOW "WARNING: not enough memory in pool to load all mapinfos\n" );
	}

	// slothy: sort map list
	qsort( &uiInfo.mapList[0], uiInfo.mapCount, sizeof( mapInfo_t ), UI_MapsQsortCompare );
}

/*
=================
UI_ServersQsortCompare
=================
*/
static int QDECL UI_HudsQsortCompare( const void *arg1, const void *arg2 ) {
	return ( Q_stricmp( ( const char * )arg1, ( const char * )arg2 ) );
}

/*
===============
UI_ParseHudInfo
===============
*/
void UI_ParseHudInfo( void ) {
	int	  numdirs;
	char  filename[128];
	char  dirlist[MAX_HUDLIST];
	char *dirptr;
	int	  i;
	int	  dirlen;
	char  curhud[128];
	char  hudname[128];
	char  wanthud[128];

	uiInfo.hudCount		  = 0;
	uiInfo.uiDC.curHudInt = 0;

	// find the current hud
	trap_Cvar_VariableStringBuffer( "cg_hudfiles", filename, 128 );
	COM_FixPath( filename );
	COM_StripExtension( filename, curhud, sizeof( curhud ) );
	dirptr = COM_SkipPath( curhud );
	Q_strncpyz( uiInfo.uiDC.curHudVariant, dirptr, 64 );
	--dirptr;
	dirptr[0] = 0;
	dirptr	  = COM_SkipPath( curhud );
	Q_strncpyz( wanthud, dirptr, 128 );

	// find all .hud files
	numdirs = trap_FS_GetFileList( HUDINFODIR, HUDINFOEXT, dirlist, sizeof( dirlist ) );
	dirptr	= dirlist;
	for ( i = 0; i < numdirs && uiInfo.hudCount < MAX_HUDS; i++ ) {
		dirlen = strlen( dirptr );
		if ( strchr( dirptr, '/' ) || strchr( dirptr, '\\' ) ) {
			dirptr += dirlen + 1;
			continue;
		}
		Com_sprintf( filename, sizeof( filename ), "%s/%s", HUDINFODIR, dirptr );
		// do something here to store hud name
		COM_StripExtension( dirptr, hudname, sizeof( hudname ) );
		Q_strncpyz( uiInfo.hudFiles[uiInfo.hudCount++], hudname, 64 );
		dirptr += dirlen + 1;
	}
#ifdef _DEBUG
	trap_Print( va( "%i huds found\n", uiInfo.hudCount ) );
#endif

	if ( uiInfo.hudCount ) {

		qsort( &uiInfo.hudFiles[0], uiInfo.hudCount, 64, UI_HudsQsortCompare );
		for ( i = 0; i < uiInfo.hudCount; i++ ) {
			if ( Q_stricmp( uiInfo.hudFiles[i], wanthud ) == 0 ) {
				uiInfo.uiDC.curHudInt = i;
				break;
			}
		}
		// now to set:
		Q_strncpyz( uiInfo.uiDC.curHud, uiInfo.hudFiles[uiInfo.uiDC.curHudInt], 64 );
		UI_ParseHudVariantInfo();
	} else {
		Q_strncpyz( uiInfo.uiDC.curHud, "", 64 );
		uiInfo.hudVariationCount = 0;
		Q_strncpyz( uiInfo.uiDC.curHudVariant, "", 64 );
		uiInfo.uiDC.curHudInt = -1;
	}
}

/*
===============
UI_ParseHudInfo
===============
*/
void UI_ParseHudVariantInfo( void ) {
	char	   filename[128];
	char	   want[64];
	int		   handle;
	pc_token_t token;

	uiInfo.hudVariationCount = 0;
	uiInfo.uiDC.curHudVarInt = 0;
	Q_strncpyz( want, uiInfo.uiDC.curHudVariant, 64 );
	Q_strncpyz( uiInfo.uiDC.curHudVariant, "", 64 );

	if ( strlen( uiInfo.uiDC.curHud ) ) {

		Com_sprintf( filename, sizeof( filename ), "%s/%s%s", HUDINFODIR, uiInfo.uiDC.curHud, HUDINFOEXT );

		handle = trap_PC_LoadSource( filename );
		if ( !handle ) {
			uiInfo.uiDC.Print( va( S_COLOR_RED "hud file not found: %s\n", uiInfo.uiDC.curHud ) );
			return;
		}

		if ( !trap_PC_ReadToken( handle, &token ) ) {
			uiInfo.uiDC.Print( va( S_COLOR_RED "hud file empty: %s\n", uiInfo.uiDC.curHud ) );
			return;
		}

		while ( uiInfo.hudVariationCount < ETF_HUDVARCOUNT ) {
			Q_strncpyz( uiInfo.hudVariants[uiInfo.hudVariationCount], token.string, 64 );

			if ( Q_stricmp( token.string, want ) == 0 ) {
				uiInfo.uiDC.curHudVarInt = uiInfo.hudVariationCount;
			}

			++uiInfo.hudVariationCount;

			if ( !trap_PC_ReadToken( handle, &token ) ) {
				break;
			}
		}

		trap_PC_FreeSource( handle );

#ifdef _DEBUG
		trap_Print( va( "%i huds variants found\n", uiInfo.hudVariationCount ) );
#endif
	}

	if ( uiInfo.hudVariationCount ) {
		// now to set:
		Q_strncpyz( uiInfo.uiDC.curHudVariant, uiInfo.hudVariants[uiInfo.uiDC.curHudVarInt], 64 );
		uiInfo.uiDC.hudPreviewCin = -1;
	}
}

/*
===============
UI_ParseHudInfo
===============
*/
void UI_LoadHudPreview( void ) {

	if ( strlen( uiInfo.uiDC.curHud ) ) {
		if ( strlen( uiInfo.uiDC.curHudVariant ) ) {
			// start cinematic next time...
			uiInfo.uiDC.hudPreviewCin = -1;
		}
	}
}
