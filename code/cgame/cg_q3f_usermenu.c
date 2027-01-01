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
**	cg_q3f_usermenu.c
**
**	Client-side custom user menu support.
*/

#include "cg_local.h"
#include "../game/bg_q3f_controllable.h"

#define CUSTOM_ITEM_MAX	  32
#define CUSTOM_STRING_MAX 2048

typedef struct {
	int	  key;
	char  keyString[2];
	char *title;
	char *command;
} customMenuItem_t;

typedef struct {
	char			 stringSpace[CUSTOM_STRING_MAX];
	int				 stringUsed;
	customMenuItem_t items[CUSTOM_ITEM_MAX];
	int				 itemCount;
} customMenu_t;

typedef enum { CUSTOM_MENU_FIELD_KEY, CUSTOM_MENU_FIELD_TITLE, CUSTOM_MENU_FIELD_COMMAND } customMenuField_t;

static customMenu_t customMenu;

static qboolean CG_Q3F_ReadMenuToken( fileHandle_t handle, int *filedone, int filelen, char *buffer, int size ) {
	char	 c		 = 0;
	qboolean quote	 = qfalse;
	qboolean started = qfalse;
	if ( !size ) {
		return qfalse;
	}
	while ( *filedone < filelen ) {
		( *filedone )++;
		trap_FS_Read( &c, 1, handle );
		switch ( c ) {
			case 0:
				*buffer = 0;
				return qfalse;
			case 10:
			case 13:
				if ( !started ) {
					break;
				}
				goto thatsit;
			case '"':
				if ( quote ) {
					goto thatsit;
				}
				quote	= qtrue;
				started = qtrue;
				break;
			case '\t':
			case ' ':
				if ( quote ) {
					if ( size > 1 ) {
						*buffer++ = c;
						size--;
					}
				} else if ( started ) {
					goto thatsit;
				}
				break;
			default:
				started = qtrue;
				if ( size > 1 ) {
					*buffer++ = c;
					size--;
				}
		}
	}
thatsit:
	*buffer = 0;
	return started;
}

static qboolean CG_Q3F_ParseCustomMenu( fileHandle_t handle, int filelen, customMenu_t *menu ) {
	int				  filedone = 0;
	char			  buffer[1024];
	customMenuItem_t  pending = { 0 };
	customMenuField_t field	  = CUSTOM_MENU_FIELD_KEY;

	while ( menu->itemCount < CUSTOM_ITEM_MAX &&
			CG_Q3F_ReadMenuToken( handle, &filedone, filelen, buffer, sizeof( buffer ) ) ) {
		int	  len  = ( int )strlen( buffer ) + 1;
		char *line = &menu->stringSpace[menu->stringUsed];

		if ( len > ( CUSTOM_STRING_MAX - menu->stringUsed ) ) {
			Com_Printf( "Overflowed custom menu string space.\n" );
			menu->itemCount = 0;
			return qfalse;
		}
		menu->stringUsed += len;
		Q_strncpyz( line, buffer, len );

		switch ( field ) {
			case CUSTOM_MENU_FIELD_KEY:
				pending.key			 = buffer[0];
				pending.keyString[0] = buffer[0];
				pending.keyString[1] = 0;
				field				 = CUSTOM_MENU_FIELD_TITLE;
				break;
			case CUSTOM_MENU_FIELD_TITLE:
				pending.title = line;
				field		  = CUSTOM_MENU_FIELD_COMMAND;
				break;
			case CUSTOM_MENU_FIELD_COMMAND:
				pending.command				   = line;
				menu->items[menu->itemCount++] = pending;
				memset( &pending, 0, sizeof( pending ) );
				field = CUSTOM_MENU_FIELD_KEY;
				break;
		}
	}

	return qtrue;
}

void CG_Q3F_CustomMenuShow( const char *filename ) {
	fileHandle_t handle = 0;
	int			 filelen;
	char		 fullname[MAX_QPATH * 2];

	memset( &customMenu, 0, sizeof( customMenu ) );

	if ( !filename[0] ) {
		Q_strncpyz( fullname, "/ui/usermenu/default_main.cfg", sizeof( fullname ) );
	} else if ( !strchr( filename, '/' ) ) {
		Q_strncpyz( fullname, "/ui/usermenu/", sizeof( fullname ) );
		Q_strcat( fullname, sizeof( fullname ), filename );
	} else {
		Q_strncpyz( fullname, filename, sizeof( fullname ) );
	}

	filelen = trap_FS_FOpenFile( fullname, &handle, FS_READ );
	if ( !handle || filelen <= 0 ) {
		if ( handle ) {
			trap_FS_FCloseFile( handle );
		}
		Com_Printf( "UserMenu failed to open %s\n", fullname );
		return;
	}

	if ( !CG_Q3F_ParseCustomMenu( handle, filelen, &customMenu ) ) {
		trap_FS_FCloseFile( handle );
		return;
	}
	trap_FS_FCloseFile( handle );

	if ( !customMenu.itemCount ) {
		Com_Printf( "UserMenu failed to read anything from %s\n", fullname );
		return;
	}
	CG_EventHandling( CGAME_EVENT_CUSTOMMENU, qfalse );
}

static int CG_Q3F_FindCustomMenuItem( int key, int startIndex ) {
	int i;

	for ( i = startIndex; i < customMenu.itemCount; i++ ) {
		if ( customMenu.items[i].key == key ) {
			return i;
		}
	}
	return -1;
}

qboolean CG_Q3F_CustomMenuExecKey( int key ) { return CG_Q3F_FindCustomMenuItem( key, 0 ) >= 0; }

void CG_Q3F_CustomMenuKeyEvent( int key ) {
	int i;

	for ( i = CG_Q3F_FindCustomMenuItem( key, 0 ); i >= 0; i = CG_Q3F_FindCustomMenuItem( key, i + 1 ) ) {
		CG_EventHandling( CGAME_EVENT_NONE, qfalse );
		trap_SendConsoleCommand( va( "%s\n", customMenu.items[i].command ) );
	}
}

int CG_Q3F_CustomMenuItems( void ) {
	if ( cgs.eventHandling != CGAME_EVENT_CUSTOMMENU ) {
		return 0;
	}
	if ( cg.scoreBoardShowing ) {
		return 0;
	}
	return customMenu.itemCount;
}

const char *CG_Q3F_CustomMenuGetItem( int index, int column ) {
	if ( index < 0 || index >= customMenu.itemCount ) {
		return "";
	}

	switch ( column ) {
		case 0:
			return customMenu.items[index].keyString;
		case 1:
			return customMenu.items[index].title;
	}
	return "";
}
