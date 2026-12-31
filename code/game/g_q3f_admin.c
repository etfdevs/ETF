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
**	g_q3f_admin.c
**
**	Administrative functions for non-RCON users, as well as automated
**	banning and banlist maintenance functions.
*/

#include "g_q3f_admin.h"
#include "g_q3f_team.h"
#include "g_q3f_playerclass.h"
#include "g_q3f_mapselect.h"
#include "g_bot_interface.h"

/*
==============================================================================

PACKET FILTERING


You can add or remove addresses from the filter list with:

addip <ip>
removeip <ip>

The ip address is specified in dot format, and any unspecified digits will match any value, so you can specify an entire
class C network with "addip 192.246.40".

Removeip will only remove an address specified exactly the same way.  You cannot addip a subnet, then removeip a single
host.

listip
Prints the current list of filters.

g_filterban <0 or 1>

If 1 (the default), then ip addresses matching the current list will be prohibited from entering the game.  This is the
default setting.

If 0, then only addresses matching the list will be allowed.  This lets you easily set up a private game, or a game that
only allows players from your local network.


==============================================================================
*/

q3f_array_t *ipFilters;
int			 g_q3f_banCheckTime;

static void G_Q3F_CleanText( const char *in, char *out, int outSize ) {
	int i = 0;

	if ( !out || outSize <= 0 ) {
		return;
	}
	if ( !in ) {
		in = "";
	}
	while ( *in && i < outSize - 1 ) {
		unsigned char c = ( unsigned char )*in++;
		if ( c < ' ' || c == 127 ) {
			continue;
		}
		if ( c == '"' ) {
			c = '\'';
		}
		out[i++] = ( char )c;
	}
	out[i] = '\0';
}

static void G_Q3F_AdminPrint( gentity_t *admin, const char *fmt, ... ) {
	// Print to the admin, or the console (if done as an RCON command)

	va_list argptr;
	char	text[1024] = { 0 };
	char	safe[1024];
	int		src, dst;

	va_start( argptr, fmt );
	Q_vsnprintf( text, sizeof( text ), fmt, argptr );
	va_end( argptr );

	// Never let embedded quotes in names/reasons break out of the print command.
	// Keep newlines/tabs used by the existing multi-line messages.
	for ( src = 0, dst = 0; text[src] && dst < ( int )sizeof( safe ) - 1; src++ ) {
		unsigned char c = ( unsigned char )text[src];
		if ( ( c < ' ' && c != '\n' && c != '\t' ) || c == 127 ) {
			continue;
		}
		safe[dst++] = ( c == '"' ) ? '\'' : ( char )c;
	}
	safe[dst] = '\0';

	if ( admin ) {
		trap_SendServerCommand( admin->s.number, va( "print \"%s\"\n", safe ) );
	} else {
		trap_Print( safe );
	}
}

// Strict dotted-quad parser used for addresses supplied by the server and for IPv4 tails in IPv6.
static qboolean G_Q3F_ParseIPv4Address( const char *s, int len, byte out[4] ) {
	int i;

	for ( i = 0; i < 4; i++ ) {
		int val = 0, digits = 0;
		if ( i > 0 ) {
			if ( len <= 0 || *s != '.' ) {
				return qfalse;
			}
			s++;
			len--;
		}
		while ( len > 0 && *s >= '0' && *s <= '9' ) {
			val = val * 10 + ( *s - '0' );
			digits++;
			if ( digits > 3 || val > 255 ) {
				return qfalse;
			}
			s++;
			len--;
		}
		if ( !digits ) {
			return qfalse;
		}
		out[i] = ( byte )val;
	}
	return len == 0;
}

// Legacy filter syntax: 1-4 dot-separated octets, zero octets are wildcards.
static qboolean G_Q3F_ParseIPv4Mask( const char *s, unsigned *mask, unsigned *compare ) {
	byte b[4] = { 0, 0, 0, 0 };
	byte m[4] = { 0, 0, 0, 0 };
	int	 i;

	for ( i = 0; i < 4; i++ ) {
		int val = 0, digits = 0;
		if ( *s < '0' || *s > '9' ) {
			return qfalse;
		}
		while ( *s >= '0' && *s <= '9' ) {
			if ( ++digits > 3 ) {
				return qfalse;
			}
			val = val * 10 + ( *s - '0' );
			if ( val > 255 ) {
				return qfalse;
			}
			s++;
		}
		b[i] = ( byte )val;
		m[i] = val ? 255 : 0;

		if ( !*s ) {
			break;
		}
		if ( *s != '.' || i == 3 ) {
			return qfalse;
		}
		s++;
		if ( !*s ) {
			return qfalse;
		}
	}
	if ( *s ) {
		return qfalse;
	}
	memcpy( mask, m, sizeof( m ) );
	memcpy( compare, b, sizeof( b ) );
	return qtrue;
}

static qboolean G_Q3F_ParseHexGroup( const char **pp, const char *end, int *out ) {
	const char *p	   = *pp;
	int			val	   = 0;
	int			digits = 0;

	while ( p < end ) {
		int d;
		if ( *p >= '0' && *p <= '9' ) {
			d = *p - '0';
		} else if ( *p >= 'a' && *p <= 'f' ) {
			d = *p - 'a' + 10;
		} else if ( *p >= 'A' && *p <= 'F' ) {
			d = *p - 'A' + 10;
		} else {
			break;
		}
		if ( ++digits > 4 ) {
			return qfalse;
		}
		val = ( val << 4 ) | d;
		p++;
	}
	if ( !digits ) {
		return qfalse;
	}
	*pp	 = p;
	*out = val;
	return qtrue;
}

static qboolean G_Q3F_ParseIPv6Address( const char *s, const char *end, byte out[16] ) {
	int			groups[8];
	int			count = 0, compress = -1, i, idx = 0;
	const char *p = s;

	if ( !s || !end || s >= end ) {
		return qfalse;
	}

	if ( *p == ':' ) {
		if ( p + 1 >= end || p[1] != ':' ) {
			return qfalse;
		}
		compress = 0;
		p += 2;
		if ( p == end ) {
			memset( out, 0, 16 );
			return qtrue;
		}
	}

	while ( p < end ) {
		const char *seg = p;
		const char *q;
		qboolean	hasDot = qfalse;
		int			g;

		while ( p < end && *p != ':' ) {
			if ( *p == '.' ) {
				hasDot = qtrue;
			}
			p++;
		}
		if ( p == seg ) {
			return qfalse;
		}

		if ( hasDot ) {
			byte v4[4];
			if ( count + 2 > 8 ) {
				return qfalse;
			}
			if ( !G_Q3F_ParseIPv4Address( seg, ( int )( p - seg ), v4 ) ) {
				return qfalse;
			}
			groups[count++] = ( v4[0] << 8 ) | v4[1];
			groups[count++] = ( v4[2] << 8 ) | v4[3];
			if ( p != end ) {
				return qfalse; // IPv4 tail must be last
			}
			break;
		}

		q = seg;
		if ( !G_Q3F_ParseHexGroup( &q, p, &g ) || q != p ) {
			return qfalse;
		}
		if ( count >= 8 ) {
			return qfalse;
		}
		groups[count++] = g;

		if ( p == end ) {
			break;
		}

		p++; // skip ':'
		if ( p < end && *p == ':' ) {
			if ( compress != -1 ) {
				return qfalse;
			}
			compress = count;
			p++;
			if ( p == end ) {
				break;
			}
		} else if ( p == end ) {
			return qfalse; // trailing single colon
		}
	}

	if ( compress == -1 ) {
		if ( count != 8 ) {
			return qfalse;
		}
	} else if ( count > 7 ) {
		return qfalse;
	}

	if ( compress == -1 ) {
		for ( i = 0; i < count; i++ ) {
			out[idx++] = ( byte )( groups[i] >> 8 );
			out[idx++] = ( byte )( groups[i] & 0xFF );
		}
	} else {
		int zeros	= 8 - count;
		int emitted = 0;
		for ( i = 0; i < count; i++ ) {
			if ( i == compress ) {
				while ( zeros-- > 0 ) {
					out[idx++] = 0;
					out[idx++] = 0;
				}
				emitted = 1;
			}
			out[idx++] = ( byte )( groups[i] >> 8 );
			out[idx++] = ( byte )( groups[i] & 0xFF );
		}
		if ( !emitted ) {
			while ( zeros-- > 0 ) {
				out[idx++] = 0;
				out[idx++] = 0;
			}
		}
	}
	return idx == 16;
}

static qboolean G_Q3F_ParseIPv6Filter( const char *s, byte out[16], int *bits ) {
	const char *slash = strchr( s, '/' );
	const char *end	  = slash ? slash : s + strlen( s );

	if ( slash ) {
		const char *p	   = slash + 1;
		int			b	   = 0;
		int			digits = 0;
		if ( !*p ) {
			return qfalse;
		}
		while ( *p ) {
			if ( *p < '0' || *p > '9' ) {
				return qfalse;
			}
			b = b * 10 + ( *p - '0' );
			if ( b > 128 || ++digits > 3 ) {
				return qfalse;
			}
			p++;
		}
		*bits = b;
	} else {
		*bits = 128;
	}
	return G_Q3F_ParseIPv6Address( s, end, out );
}

static void G_Q3F_FormatIPv6( const byte addr[16], int bits, char *out, int outSize ) {
	int	 words[8], i, len = 0;
	int	 bestStart = -1, bestLen = 0, curStart = -1, curLen = 0;
	char buf[64];

	if ( outSize <= 0 ) {
		return;
	}
	for ( i = 0; i < 8; i++ ) {
		words[i] = ( addr[i * 2] << 8 ) | addr[i * 2 + 1];
	}
	for ( i = 0; i < 8; i++ ) {
		if ( words[i] == 0 ) {
			if ( curStart == -1 ) {
				curStart = i;
				curLen	 = 1;
			} else {
				curLen++;
			}
			if ( curLen > bestLen ) {
				bestLen	  = curLen;
				bestStart = curStart;
			}
		} else {
			curStart = -1;
			curLen	 = 0;
		}
	}
	if ( bestLen < 2 ) {
		bestStart = -1;
	}
	for ( i = 0; i < 8; ) {
		if ( i == bestStart ) {
			buf[len++] = ':';
			buf[len++] = ':';
			i += bestLen;
			continue;
		}
		if ( len > 0 && buf[len - 1] != ':' ) {
			buf[len++] = ':';
		}
		Com_sprintf( buf + len, ( int )sizeof( buf ) - len, "%x", words[i] );
		len += strlen( buf + len );
		i++;
	}
	buf[len] = '\0';
	if ( bits < 0 ) {
		bits = 0;
	}
	if ( bits > 128 ) {
		bits = 128;
	}
	if ( bits < 128 ) {
		Com_sprintf( buf + len, ( int )sizeof( buf ) - len, "/%d", bits );
	}
	Q_strncpyz( out, buf, outSize );
}

qboolean G_Q3F_CanonicalizeIP( const char *in, char *out, int outSize ) {
	byte addr[16];

	if ( !in || !out || outSize <= 0 || !strchr( in, ':' ) ) {
		return qfalse;
	}
	if ( !G_Q3F_ParseIPv6Address( in, in + strlen( in ), addr ) ) {
		return qfalse;
	}
	G_Q3F_FormatIPv6( addr, 128, out, outSize );
	return qtrue;
}

void G_Q3F_FormatIPFilter( const g_q3f_extIpFilter_t *filter, char *out, int outSize ) {
	byte b[4];

	if ( !filter || !out || outSize <= 0 ) {
		return;
	}
	if ( filter->isIPv6 ) {
		Q_strncpyz( out, filter->v6text, outSize );
		return;
	}
	memcpy( b, &filter->compare, sizeof( b ) );
	Com_sprintf( out, outSize, "%d.%d.%d.%d", b[0], b[1], b[2], b[3] );
}

void G_Q3F_FreeIPFilter( g_q3f_extIpFilter_t *filter ) {
	if ( !filter ) {
		return;
	}
	G_Q3F_RemString( &filter->reason );
	G_Free( filter );
}

qboolean StringToFilter( gentity_t *admin, const char *s, g_q3f_extIpFilter_t *f ) {
	// Accepts IPv4 masks (partial dot notation), IPv6 addresses/prefixes,
	// and a single client number to ban that player's current IP.

	int i;

	if ( !s || !*s || !f ) {
		G_Q3F_AdminPrint( admin, "Bad filter address: %s\n", s ? s : "" );
		return qfalse;
	}
	memset( f, 0, sizeof( *f ) );

	if ( strchr( s, ':' ) ) {
		if ( !G_Q3F_ParseIPv6Filter( s, f->v6, &f->bits ) ) {
			G_Q3F_AdminPrint( admin, "Bad filter address: %s\n", s );
			return qfalse;
		}
		f->isIPv6 = qtrue;
		G_Q3F_FormatIPv6( f->v6, f->bits, f->v6text, sizeof( f->v6text ) );
		return qtrue;
	}

	if ( strchr( s, '.' ) ) {
		if ( !G_Q3F_ParseIPv4Mask( s, &f->mask, &f->compare ) ) {
			G_Q3F_AdminPrint( admin, "Bad filter address: %s\n", s );
			return qfalse;
		}
		return qtrue;
	}

	for ( i = 0; s[i]; i++ ) {
		if ( s[i] < '0' || s[i] > '9' ) {
			G_Q3F_AdminPrint( admin, "Bad filter address: %s\n", s );
			return qfalse;
		}
	}

	{
		int		   num = 0;
		gentity_t *ent;
		for ( i = 0; s[i] && num <= 100000; i++ ) {
			num = num * 10 + ( s[i] - '0' );
		}
		if ( num < 0 || num >= level.maxclients || num >= MAX_CLIENTS ) {
			G_Q3F_AdminPrint( admin, "No client with number %s\n", s );
			return qfalse;
		}
		ent = &g_entities[num];
		if ( !ent->client || ent->client->pers.connected != CON_CONNECTED ) {
			G_Q3F_AdminPrint( admin, "No client with number %i\n", num );
			return qfalse;
		}
		if ( ( ent->r.svFlags & SVF_BOT ) || ent->client->pers.localClient ) {
			G_Q3F_AdminPrint( admin, "Cannot ban local clients\n" );
			return qfalse;
		}
		if ( !*ent->client->pers.ipStr ) {
			G_Q3F_AdminPrint( admin, "Unknown client IP?\n" );
			return qfalse;
		}
		return StringToFilter( admin, ent->client->pers.ipStr, f );
	}
}

/*
=================
UpdateIPBans
=================
*/
void UpdateIPBans( void ) {
	// The ban list file is the only persistent store for IP bans.
	q3f_data_t			*data;
	intptr_t			 index;
	g_q3f_extIpFilter_t *filter;
	char				 ipstr[64];
	fileHandle_t		 fh;
	const char			*str;

	if ( trap_FS_FOpenFile( Q3F_ADMIN_BANFILE, &fh, FS_WRITE ) < 0 ) {
		return;
	}

	str = va( "%d\n", level.time );
	trap_FS_Write( str, strlen( str ), fh );

	if ( ipFilters ) {
		index = -1;
		while ( ( data = G_Q3F_ArrayTraverse( ipFilters, &index ) ) != NULL ) {
			filter = data->d.ptrdata;
			G_Q3F_FormatIPFilter( filter, ipstr, sizeof( ipstr ) );
			str = va( "%s %i %s\n", ipstr, filter->endtime, filter->reason ? filter->reason : "No reason" );
			trap_FS_Write( str, strlen( str ), fh );
		}
	}
	trap_FS_FCloseFile( fh );
}

/*
=================
G_FilterPacket
=================
*/
static qboolean G_Q3F_MatchIPv6( const byte addr[16], const byte prefix[16], int bits ) {
	int i;

	for ( i = 0; bits > 0; i++, bits -= 8 ) {
		byte mask = ( bits >= 8 ) ? 0xFF : ( byte )( 0xFF << ( 8 - bits ) );
		if ( ( addr[i] & mask ) != ( prefix[i] & mask ) ) {
			return qfalse;
		}
	}
	return qtrue;
}

qboolean G_FilterPacket( const char *from, char **reason ) {
	intptr_t			 i;
	unsigned			 in = 0;
	byte				 addr[16];
	qboolean			 isIPv6 = qfalse;
	qboolean			 parsed = qfalse;
	q3f_data_t			*data;
	g_q3f_extIpFilter_t *filter;

	if ( reason ) {
		*reason = NULL;
	}

	if ( !from || !*from ) {
		if ( g_filterBan.integer == 0 ) {
			if ( reason ) {
				*reason = "Server is in whitelist mode";
			}
			return qtrue;
		}
		return qfalse;
	}

	// IPv4 addresses may still arrive with a trailing :port; IPv6 addresses contain multiple colons.
	{
		const char *colon = strchr( from, ':' );
		if ( colon && !strchr( colon + 1, ':' ) && strchr( from, '.' ) ) {
			byte v4[4];
			parsed = G_Q3F_ParseIPv4Address( from, ( int )( colon - from ), v4 );
			if ( parsed ) {
				memcpy( &in, v4, sizeof( in ) );
			}
		} else if ( strchr( from, ':' ) ) {
			isIPv6 = qtrue;
			parsed = G_Q3F_ParseIPv6Address( from, from + strlen( from ), addr );
		} else {
			byte v4[4];
			parsed = G_Q3F_ParseIPv4Address( from, ( int )strlen( from ), v4 );
			if ( parsed ) {
				memcpy( &in, v4, sizeof( in ) );
			}
		}
	}

	i = -1;
	while ( ( data = G_Q3F_ArrayTraverse( ipFilters, &i ) ) != NULL ) {
		filter = data->d.ptrdata;
		if ( filter->isIPv6 != isIPv6 ) {
			continue;
		}
		if ( filter->isIPv6 ) {
			if ( parsed && G_Q3F_MatchIPv6( addr, filter->v6, filter->bits ) ) {
				if ( g_filterBan.integer != 0 ) {
					if ( reason ) {
						*reason = filter->reason ? filter->reason : "Banned";
					}
					return qtrue;
				}
				return qfalse;
			}
		} else if ( parsed && ( in & filter->mask ) == filter->compare ) {
			if ( g_filterBan.integer != 0 ) {
				if ( reason ) {
					*reason = filter->reason ? filter->reason : "Banned";
				}
				return qtrue;
			}
			return qfalse;
		}
	}

	if ( g_filterBan.integer == 0 ) {
		if ( reason ) {
			*reason = "Server is in whitelist mode";
		}
		return qtrue;
	}
	return qfalse;
}

/*
=================
AddIP
=================
*/
static qboolean G_Q3F_IPFilterEquals( const g_q3f_extIpFilter_t *a, const g_q3f_extIpFilter_t *b ) {
	if ( a->isIPv6 != b->isIPv6 ) {
		return qfalse;
	}
	if ( a->isIPv6 ) {
		return a->bits == b->bits && !memcmp( a->v6, b->v6, sizeof( a->v6 ) );
	}
	return a->mask == b->mask && a->compare == b->compare;
}

static void AddIPInternal( gentity_t *admin, const char *str, int time, const char *reason, qboolean save ) {
	g_q3f_extIpFilter_t *filter, *scan;
	q3f_data_t			*data;
	intptr_t			 index;
	char				 cleanReason[256];

	filter = G_Alloc( sizeof( g_q3f_extIpFilter_t ) );
	if ( !StringToFilter( admin, str, filter ) ) {
		G_Free( filter );
		return;
	}

	if ( ipFilters ) {
		// Remove any existing entry matching this first
		for ( index = -1; ( data = G_Q3F_ArrayTraverse( ipFilters, &index ) ) != NULL; ) {
			scan = data->d.ptrdata;
			if ( G_Q3F_IPFilterEquals( scan, filter ) ) {
				G_Q3F_FreeIPFilter( scan );
				G_Q3F_ArrayDel( ipFilters, index );
				break;
			}
		}
	} else {
		ipFilters = G_Q3F_ArrayCreate();
	}

	G_Q3F_CleanText( ( reason && *reason ) ? reason : "No reason", cleanReason, sizeof( cleanReason ) );
	if ( !*cleanReason ) {
		Q_strncpyz( cleanReason, "No reason", sizeof( cleanReason ) );
	}

	if ( time > 0 ) {
		int maxSeconds = ( INT_MAX - level.time ) / 1000;
		if ( time > maxSeconds ) {
			time = maxSeconds;
		}
		if ( time > 0 ) {
			filter->endtime = level.time + 1000 * time;
		}
	}

	G_Q3F_AddString( &filter->reason, cleanReason );
	G_Q3F_ArrayAdd( ipFilters, Q3F_TYPE_OTHER, 0, ( intptr_t )filter );
	if ( save ) {
		UpdateIPBans();
	}
}

void AddIP( gentity_t *admin, const char *str, int time, const char *reason ) {
	AddIPInternal( admin, str, time, reason, qtrue );
}

/*
=================
G_ProcessIPBans
=================
*/
void G_ProcessIPBans( void ) {
	char		*s;
	fileHandle_t fh;
	int			 filelen;
	char		*buff;
	qboolean	 firstline, keeptempbans;

	filelen = trap_FS_FOpenFile( Q3F_ADMIN_BANFILE, &fh, FS_READ );
	if ( filelen > 0 ) {
		// Read entries from the file.
		buff = G_Alloc( filelen + 1 );
		trap_FS_Read( buff, filelen, fh );
		trap_FS_FCloseFile( fh );
		buff[filelen] = '\0';
	} else {
		if ( filelen >= 0 ) {
			trap_FS_FCloseFile( fh );
		}
		buff = NULL;
	}

	if ( buff ) {
		firstline	 = qtrue;
		keeptempbans = qtrue;

		for ( s = buff; *s; ) {
			char *line = s;
			char *p, *ipstr, *timestr, *reason;
			int	  len, endtime, remaining, realtime;

			while ( *s && *s != '\n' ) {
				s++;
			}
			if ( *s == '\n' ) {
				*s++ = '\0';
			}

			len = strlen( line );
			while ( len > 0 && ( line[len - 1] == '\r' || line[len - 1] == ' ' || line[len - 1] == '\t' ) ) {
				line[--len] = '\0';
			}
			if ( !*line ) {
				continue;
			}

			if ( firstline ) {
				// Look at the timestamp - if it's higher than current, we
				// lose temp bans since they'll be invalid now.
				keeptempbans = ( Q_atoi( line ) <= level.time );
				firstline	 = qfalse;
				continue;
			}

			ipstr = line;
			p	  = line;
			while ( *p && *p != ' ' && *p != '\t' ) {
				p++;
			}
			if ( !*p ) {
				continue; // missing endtime field
			}
			*p++ = '\0';
			while ( *p == ' ' || *p == '\t' ) {
				p++;
			}

			timestr = p;
			while ( *p && *p != ' ' && *p != '\t' ) {
				p++;
			}
			if ( *p ) {
				*p++ = '\0';
			}
			while ( *p == ' ' || *p == '\t' ) {
				p++;
			}
			reason = p;
			if ( !*reason ) {
				reason = "No reason";
			}

			endtime = Q_atoi( timestr );
			if ( endtime && !keeptempbans ) {
				continue;
			}
			if ( endtime ) {
				remaining = endtime - level.time;
				if ( remaining <= 0 ) {
					continue;
				}
				realtime = ( remaining + 999 ) / 1000;
				if ( realtime <= 0 ) {
					realtime = 1;
				}
			} else {
				realtime = 0;
			}
			AddIPInternal( NULL, ipstr, realtime, reason, qfalse );
		}
		G_Free( buff );
		UpdateIPBans();
	}
	g_q3f_banCheckTime = G_Q3F_AdminNextExpireBans();
}

/*
**	Admin functions
*/

static gentity_t *G_Q3F_AdminGetClient( const char *arg ) {
	int			num = 0;
	const char *p;
	gentity_t  *ent;

	if ( !arg || !*arg ) {
		return NULL;
	}
	for ( p = arg; *p; p++ ) {
		if ( *p < '0' || *p > '9' || num > 9999 ) {
			return NULL;
		}
		num = num * 10 + ( *p - '0' );
	}
	if ( num < 0 || num >= level.maxclients || num >= MAX_CLIENTS ) {
		return NULL;
	}
	ent = &g_entities[num];
	if ( !ent->client || !ent->inuse || ent->client->pers.connected == CON_DISCONNECTED ) {
		return NULL;
	}
	return ent;
}

static void G_Q3F_AdminJoinArgs( int start, char *out, int outSize ) {
	int	 i, argc = trap_Argc();
	char token[MAX_TOKEN_CHARS];

	if ( !out || outSize <= 0 ) {
		return;
	}
	*out = '\0';
	for ( i = start; i < argc; i++ ) {
		trap_Argv( i, token, sizeof( token ) );
		if ( i > start ) {
			Q_strcat( out, outSize, " " );
		}
		Q_strcat( out, outSize, token );
	}
}

static qboolean G_Q3F_PasswordEquals( const char *supplied, const char *expected ) {
	size_t		  i, len;
	unsigned char diff = 0;

	if ( !supplied || !expected ) {
		return qfalse;
	}
	len = strlen( expected );
	if ( strlen( supplied ) != len ) {
		return qfalse;
	}
	for ( i = 0; i < len; i++ ) {
		diff |= ( unsigned char )( supplied[i] ^ expected[i] );
	}
	return diff == 0;
}

static void G_Q3F_AdminRecordAuthFailure( gentity_t *ent ) {
	if ( !ent || !ent->client ) {
		return;
	}
	if ( ++ent->client->sess.adminAttempts > Q3F_ADMIN_MAXAUTH && g_banRules.value > 0 ) {
		G_Q3F_AdminTempBan( ent, "Repeated authentication attempts", Q3F_ADMIN_TEMPBAN_TIME );
	}
}

static void G_Q3F_AdminStatus( gentity_t *admin ) {
	// Print off a list of clients, so they can easily be kicked.

	gentity_t *player;

	G_Q3F_AdminPrint( admin, "^3 ID %-39s %4s %6s %5s %s\n", "Address", "Ping", "Colour", "Score", "Name" );
	for ( player = g_entities; player < &g_entities[level.maxclients]; player++ ) {
		int			team	 = player->client ? player->client->sess.sessionTeam : Q3F_TEAM_FREE;
		const char *teamName = ( team > Q3F_TEAM_FREE && team < Q3F_TEAM_NUM_TEAMS && g_q3f_teamlist[team].name )
								   ? g_q3f_teamlist[team].name
								   : "spec";

		if ( player->inuse && player->client ) {
			G_Q3F_AdminPrint( admin, "%3d %-39s %4d %6s %5d %s\n", player->s.number, player->client->pers.ipStr,
							  player->client->ps.ping, teamName, player->client->ps.persistant[PERS_SCORE],
							  player->client->pers.netname );
		} else if ( player->client && player->client->pers.connected == CON_CONNECTING ) {
			G_Q3F_AdminPrint( admin, "%3d %-39s %4d %6s %5d %s\n", ( int )( player - g_entities ),
							  player->client->pers.ipStr, player->client->ps.ping, "conn",
							  player->client->ps.persistant[PERS_SCORE], player->client->pers.netname );
		}
	}
	G_Q3F_AdminPrint( admin, "Complete.\n" );
}

static void G_Q3F_AdminClientIPs( gentity_t *admin ) {
	gentity_t *player;
	char	   buffer[1024];

	*buffer = '\0';

	if ( !admin ) {
		return;
	}

	for ( player = g_entities; player < &g_entities[level.maxclients]; player++ ) {
		if ( player->inuse && player->client ) {
			Q_strcat( buffer, sizeof( buffer ), va( "%s ", player->client->pers.ipStr ) );
		} else if ( player->client && player->client->pers.connected == CON_CONNECTING ) {
			Q_strcat( buffer, sizeof( buffer ), va( "%s ", player->client->pers.ipStr ) );
		}
	}

	trap_SendServerCommand( admin->s.number, va( "hud_iplist %s", buffer ) );
}

static void G_Q3F_AdminBannedIPs( gentity_t *admin ) {
	// Display all current IPs.

	g_q3f_extIpFilter_t *filter;
	q3f_data_t			*data;
	intptr_t			 index;
	char				 ipstr[64];
	char				 buffer[1024];

	*buffer = '\0';

	if ( admin && ipFilters ) {
		for ( index = -1; ( data = G_Q3F_ArrayTraverse( ipFilters, &index ) ) != NULL; ) {
			filter = data->d.ptrdata;
			G_Q3F_FormatIPFilter( filter, ipstr, sizeof( ipstr ) );
			Q_strcat( buffer, sizeof( buffer ), ipstr );
			Q_strcat( buffer, sizeof( buffer ), " " );
		}
	}

	if ( admin ) {
		trap_SendServerCommand( admin->s.number, va( "hud_banlist %s", buffer ) );
	}
}

static void G_Q3F_AdminAddIP( gentity_t *admin ) {
	char   str[MAX_TOKEN_CHARS];
	char   reasonword[MAX_STRING_CHARS];
	char   reason[MAX_STRING_CHARS];
	int	   time, curr, maxarg;
	size_t len;

	if ( trap_Argc() < 3 ) {
		G_Q3F_AdminPrint( admin, "Usage: admin addip <ip-mask> [seconds] [reason]\n" );
		return;
	}

	trap_Argv( 2, str, sizeof( str ) );
	trap_Argv( 3, reason, sizeof( reason ) );
	time = Q_atoi( reason );

	if ( trap_Argc() >= 4 && !time ) {
		// Stop them putting in a reason but no time
		G_Q3F_AdminPrint( admin, "Use a seconds of -1 to indicate a permanent ban.\n" );
		return;
	}

	for ( curr = 4, maxarg = trap_Argc(), *reason = 0; curr < maxarg; curr++ ) {
		// Odd bug, \admin addips ipaddr time "string with spaces" doesn't work (as of 1.16n)

		trap_Argv( curr, reasonword, sizeof( reasonword ) );
		Q_strcat( reason, sizeof( reason ), reasonword );
		if ( maxarg - curr > 1 ) {
			Q_strcat( reason, sizeof( reason ), " " );
		}
	}

	len = strlen( reason );
	if ( len > 0 && reason[len - 1] == ' ' ) {
		reason[len - 1] = '\0';
	}

	AddIP( admin, str, time, reason );
	G_Q3F_AdminCheckBannedPlayers();
	g_q3f_banCheckTime = G_Q3F_AdminNextExpireBans();
}

static void G_Q3F_AdminRemoveIP( gentity_t *admin ) {
	// ipFilter_t	f;
	g_q3f_extIpFilter_t f, *filter;
	q3f_data_t		   *data;
	intptr_t			i;
	char				str[MAX_TOKEN_CHARS];

	if ( trap_Argc() < 3 ) {
		G_Q3F_AdminPrint( admin, "Usage: admin removeip <ip-mask>\n" );
		return;
	}

	trap_Argv( 2, str, sizeof( str ) );

	// Golliwog: Changed for admin stuff
	if ( !ipFilters ) {
		G_Q3F_AdminPrint( admin, "No bans present.\n" );
		return;
	}
	if ( !StringToFilter( admin, str, &f ) ) {
		return;
	}
	for ( i = -1; ( data = G_Q3F_ArrayTraverse( ipFilters, &i ) ) != NULL; ) {
		filter = data->d.ptrdata;
		if ( G_Q3F_IPFilterEquals( filter, &f ) ) {
			G_Q3F_FreeIPFilter( filter );
			G_Q3F_ArrayDel( ipFilters, i );
			if ( !ipFilters->used ) {
				G_Q3F_ArrayDestroy( ipFilters );
				ipFilters = NULL;
			}
			G_Q3F_AdminPrint( admin, "Removed.\n" );
			UpdateIPBans();
			g_q3f_banCheckTime = G_Q3F_AdminNextExpireBans();
			return;
		}
	}
	// Golliwog.

	G_Q3F_AdminPrint( admin, "Didn't find %s.\n", str );
}

static void G_Q3F_AdminListIPs( gentity_t *admin ) {
	// Display all current IPs.

	g_q3f_extIpFilter_t *filter;
	q3f_data_t			*data;
	intptr_t			 index;
	int					 time;
	char				 ipstr[64];
	char				 timestr[32];

	if ( !ipFilters ) {
		G_Q3F_AdminPrint( admin, "There are no bans set.\n" );
		return;
	}
	G_Q3F_AdminPrint( admin, "Ban                                     Time left  Reason\n" );

	for ( index = -1; ( data = G_Q3F_ArrayTraverse( ipFilters, &index ) ) != NULL; ) {
		filter	   = data->d.ptrdata;
		timestr[0] = '\0';
		if ( filter->endtime && filter->endtime > level.time ) {
			time = ( filter->endtime - level.time ) / 1000;
			if ( time > 100 ) {
				Com_sprintf( timestr, sizeof( timestr ), "%0.1f mins", ( ( float )time ) / 60 );
			} else {
				Com_sprintf( timestr, sizeof( timestr ), "%d secs", time );
			}
		}

		G_Q3F_FormatIPFilter( filter, ipstr, sizeof( ipstr ) );
		G_Q3F_AdminPrint( admin, "%-39s %10s %s\n", ipstr, timestr, filter->reason ? filter->reason : "" );
	}
	G_Q3F_AdminPrint( admin, "Complete.\n" );
}

static void G_Q3F_AdminMatchPassword( gentity_t *admin ) {
	// Setup a match admin, with no control over other
	// admins, but capable of temporarily doing most
	// admin duties.
	int		 i;
	char	 matchpass[64];
	qboolean setok;

	if ( admin && admin->client->sess.adminLevel < ADMIN_FULL ) {
		G_Q3F_AdminPrint( admin, "You do not have authority to set match admin passwords.\n" );
		return;
	}

	setok = qfalse;
	if ( trap_Argc() >= 3 ) {
		trap_Argv( 2, matchpass, sizeof( matchpass ) );

		if ( *g_adminPassword.string && G_Q3F_PasswordEquals( matchpass, g_adminPassword.string ) ) {
			G_Q3F_AdminPrint( admin, "Match password cannot be the same as full admin password.\n" );
			return;
		}
		if ( *matchpass ) {
			setok = qtrue;
		}
	}
	if ( !setok ) {
		G_Q3F_AdminPrint( admin, "Usage: admin matchpassword <matchpassword>\n" );
		return;
	}

	/* Check if this is a changed password, if so remove current match admins */
	if ( strcmp( g_matchPassword.string, matchpass ) ) {
		for ( i = 0; i < MAX_CLIENTS; i++ ) {
			if ( level.clients[i].sess.adminLevel == ADMIN_MATCH ) {
				level.clients[i].sess.adminLevel = ADMIN_NONE;
				if ( level.clients[i].pers.connected != CON_DISCONNECTED ) {
					trap_SendServerCommand( i, "hud_auth_admin 0" );
				}
			}
		}
	}

	trap_Cvar_Set( "g_matchPassword", matchpass );
	trap_Cvar_Update( &g_matchPassword );
	G_Q3F_AdminPrint( admin, "New match password set.\n" );
}

static void G_Q3F_AdminMatch( gentity_t *admin ) {
	// Match admin functions - start and stop

	char cmdbuff[16];
	int	 i, mode;

	if ( trap_Argc() < 3 ) {
		cmdbuff[0] = 0;
	} else {
		trap_Argv( 2, cmdbuff, sizeof( cmdbuff ) );
	}

	if ( !Q_stricmp( cmdbuff, "warmup" ) ) {
		if ( trap_Argc() > 3 ) {
			trap_Argv( 3, cmdbuff, sizeof( cmdbuff ) );
			trap_Cvar_Set( "g_warmup", va( "%i", Q_atoi( cmdbuff ) ) );
			trap_Cvar_Update( &g_warmup );
		}
		G_Q3F_AdminPrint( admin, "Warmup set at %i seconds.\n", g_warmup.integer );
		return;
	} else if ( !Q_stricmp( cmdbuff, "forceready" ) ) {
		if ( g_matchState.integer != MATCH_STATE_READYUP ) {
			G_Q3F_AdminPrint( admin, "Not waiting for players to ready up.\n" );
			return;
		} else {
			for ( i = 0; i < MAX_CLIENTS; i++ ) {
				if ( level.clients[i].pers.connected < CON_CONNECTED ) {
					continue;
				}
				if ( Q3F_IsSpectator( &level.clients[i] ) ) {
					continue;
				}
				level.clients[i].pers.isReady = qtrue;
			}
		}
	} else if ( !Q_stricmp( cmdbuff, "start" ) ) {
		if ( g_matchState.integer ) {
			G_Q3F_AdminPrint( admin, "A match is already in progress.\n" );
			return;
		}
		// Start a match in warmup mode.
		G_SetMatchState( MATCH_STATE_PREPARE );
		mode = 0;
		for ( i = 3; i < trap_Argc(); i++ ) {
			trap_Argv( i, cmdbuff, sizeof( cmdbuff ) );
			if ( !Q_stricmp( cmdbuff, "matchmode" ) ) {
				mode |= MATCH_MODE_ACTIVE;
			} else if ( !Q_stricmp( cmdbuff, "noreadyup" ) ) {
				mode |= MATCH_MODE_NOREADYUP;
			}
		}
		trap_Cvar_Set( "g_matchMode", va( "%i", mode ) );
		trap_Cvar_Update( &g_matchMode );
		G_Q3F_RestartMap();
		return;
	} else if ( !Q_stricmp( cmdbuff, "end" ) ) {
		if ( !g_matchState.integer ) {
			G_Q3F_AdminPrint( admin, "There is no match running.\n" );
			return;
		}
		trap_Cvar_Set( "g_matchMode", "0" );
		trap_Cvar_Update( &g_matchMode );
		// Stop the match
		level.ceaseFire = qfalse;
		trap_SetConfigstring( CS_FORTS_CEASEFIRE, "0" );
		LogExit( "Admin match end." );
		trap_SendServerCommand( -1, "print \"Match Ended.\n\"" );
	} else {
		G_Q3F_AdminPrint( admin, "Usage: admin match <start|end|warmup|forceready>.\n" );
	}
}

static void G_Q3F_AdminCeaseFire( gentity_t *admin ) {
	// Start/stop the ceasefire

	char cmdbuff[8];

	if ( trap_Argc() < 3 ) {
		cmdbuff[0] = 0;
	} else {
		trap_Argv( 2, cmdbuff, sizeof( cmdbuff ) );
	}

	if ( !Q_stricmp( cmdbuff, "on" ) || ( !*cmdbuff && !level.ceaseFire ) ) {
		// Enable ceasefire

		if ( !level.ceaseFire ) {
			trap_SetConfigstring( CS_FORTS_CEASEFIRE, "1" );
			level.ceaseFire = qtrue;
			G_Q3F_AdminPrint( admin, "Ceasefire activated.\n" );
			trap_SendServerCommand( -1, "print \"Ceasefire on\n\"" );
		} else {
			G_Q3F_AdminPrint( admin, "Ceasefire is already active.\n" );
		}
	} else if ( !Q_stricmp( cmdbuff, "off" ) || ( !*cmdbuff && level.ceaseFire ) ) {
		if ( level.ceaseFire ) {
			level.ceaseFire = qfalse;
			trap_SetConfigstring( CS_FORTS_CEASEFIRE, "0" );
			G_Q3F_AdminPrint( admin, "Ceasefire deactivated.\n" );
			trap_SendServerCommand( -1, "print \"Ceasefire off\n\"" );
		} else {
			G_Q3F_AdminPrint( admin, "Ceasefire is not active.\n" );
		}
	} else {
		G_Q3F_AdminPrint( admin, "Usage: admin ceasefire <on|off>.\n" );
	}
}

static void G_Q3F_AdminMap( gentity_t *admin ) {
	// Restart or change the map

	char		 mapname[128], filename[128];
	fileHandle_t fh;

	trap_Argv( 2, mapname, sizeof( mapname ) );

	if ( !*mapname ) {
		// Just display the map name, then exit

		G_Q3F_AdminPrint( admin, "Current map is '%s'.\n", level.rawmapname );
		G_Q3F_AdminPrint( admin, "Current GameIndex is %d\n", g_gameindex.integer );
	} else if ( !Q_stricmp( mapname, "restart" ) ) {
		// Restart the current map (cue horrible crashes)
		G_Q3F_RestartMap();
	} else if ( !Q_stricmp( mapname, "vote" ) ) {
		// Call for a map vote (ends current game immediately)
		if ( g_mapVote.integer ) {
			LogExit( "Mapvote called." );
			G_Q3F_MapSelectInit();
		} else {
			G_Q3F_AdminPrint( admin, "Map voting is disabled.\n" );
		}
	} else {
		// Set to this map

		Com_sprintf( filename, sizeof( filename ), "maps/%s.bsp", mapname );
		if ( trap_FS_FOpenFile( filename, &fh, FS_READ ) >= 0 ) {
			trap_FS_FCloseFile( fh );
			trap_SendConsoleCommand( EXEC_APPEND, va( "map %s\n", mapname ) );
		} else {
			G_Q3F_AdminPrint( admin, "Map '%s' is unavailable.\n", mapname );
		}
	}
}

static void G_Q3F_AdminTimelimit( gentity_t *admin ) {
	// View timelimit or change the timelimit

	char num[8];
	int	 index;

	trap_Argv( 2, num, 8 );

	if ( !*num ) {
		G_Q3F_AdminPrint( admin, "Current Timelimit is %d\n", g_timelimit.integer );
		return;
	}

	index = Q_atoi( num );
	if ( index < 0 ) {
		index = 0;
	}
	if ( index > 999 ) {
		index = 999;
	}
	if ( num[0] == '+' ) {
		int newtimelimit = ( ( level.time - level.startTime ) / 60000 ) + index; // elapsed minutes +
		trap_Cvar_Set( "timelimit", va( "%i", newtimelimit ) );
	} else {
		trap_Cvar_Set( "timelimit", va( "%i", index ) );
	}
	trap_Cvar_Update( &g_timelimit );
	G_Q3F_AdminPrint( admin, "Time limit set at %i minutes.\n", g_timelimit.integer );
}

static void G_Q3F_AdminCapturelimit( gentity_t *admin ) {
	// View capturelimit or change the capturelimit

	char num[8];
	int	 index;

	trap_Argv( 2, num, 8 );

	if ( !*num ) {
		G_Q3F_AdminPrint( admin, "Current Capturelimit is %d\n", g_capturelimit.integer );
		return;
	}

	index = Q_atoi( num );
	if ( index < 0 ) {
		index = 0;
	}
	if ( index > INT_MAX - 1 ) {
		index = INT_MAX - 1;
	}
	if ( num[0] == '+' ) {
		int newcapturelimit = g_capturelimit.integer + index; // elapsed minutes +
		trap_Cvar_Set( "capturelimit", va( "%i", newcapturelimit ) );
	} else {
		trap_Cvar_Set( "capturelimit", va( "%i", index ) );
	}
	trap_Cvar_Update( &g_capturelimit );
	G_Q3F_AdminPrint( admin, "Capture limit set at %i.\n", g_capturelimit.integer );
}

static void G_Q3F_AdminGameIndex( gentity_t *admin ) {
	// Restart or change the map

	char num[8];
	int	 index;

	trap_Argv( 2, num, 8 );

	if ( !*num ) {
		G_Q3F_AdminPrint( admin, "Current GameIndex is %d\n", g_gameindex.integer );
		return;
	}

	index = Q_atoi( num );

	if ( index <= 0 ) {
		G_Q3F_AdminPrint( admin, "Usage: admin gameindex <index>\n" );
		return;
	}

	trap_Cvar_Set( "g_gameindex", va( "%i", index ) );
	trap_Cvar_Update( &g_gameindex );
	trap_Cvar_Set( "g_antilag", va( "%i", index ) );
}

static void G_ETF_AdminVote( gentity_t *admin ) {
	// admin overrides vote
	char param[8];

	trap_Argv( 2, param, 8 );

	if ( !*param ) {
		G_Q3F_AdminPrint( admin, "Usage: admin vote yes/no\n" );
		return;
	}

	if ( !Q_stricmp( "yes", param ) ) {
		if ( !level.voteTime ) {
			G_Q3F_AdminPrint( admin, "No vote is in progress.\n" );
			return;
		}
		trap_SendServerCommand( -1, "print \"Admin passed the vote.\n\"" );
		level.voteExecuteTime = level.time + 3000;
	} else if ( !Q_stricmp( "no", param ) ) {
		if ( !level.voteTime && !level.voteExecuteTime ) {
			G_Q3F_AdminPrint( admin, "No vote is in progress.\n" );
			return;
		}
		trap_SendServerCommand( -1, "print \"Admin canceled the vote.\n\"" );
		level.voteExecuteTime = 0;
	} else {
		G_Q3F_AdminPrint( admin, "Usage: admin vote yes/no\n" );
		return;
	}

	level.voteTime = 0;
	trap_SetConfigstring( CS_VOTE_TIME, "" );
}

static void G_ETF_AdminPunish( gentity_t *admin ) {
	// kick player to spectator for x minutes
	char	   minutes[16];
	char	   player[16];
	int		   mins = 1;
	int		   clientNum;
	gentity_t *ent;

	trap_Argv( 2, player, sizeof( player ) );
	trap_Argv( 3, minutes, sizeof( minutes ) );

	if ( !*player ) {
		G_Q3F_AdminPrint( admin, "Usage: admin punish <playerid> [minutes (defaults to 1)]\n" );
		return;
	}

	ent = G_Q3F_AdminGetClient( player );
	if ( !ent ) {
		G_Q3F_AdminPrint( admin, "Invalid player index\n" );
		return;
	}

	if ( *minutes ) {
		mins = Q_atoi( minutes );
		if ( mins <= 0 ) {
			mins = 1;
		} else if ( mins > 1440 ) {
			mins = 1440;
		}
	}

	if ( ent->client->pers.localClient && !( ent->r.svFlags & SVF_BOT ) ) {
		G_Q3F_AdminPrint( admin, "Cannot punish host player\n" );
		return;
	}
	if ( ent->client->sess.adminLevel >= ADMIN_MATCH && ( !admin || admin->client->sess.adminLevel < ADMIN_FULL ) ) {
		G_Q3F_AdminPrint( admin, "Cannot punish an admin\n" );
		return;
	}

	clientNum = ent - g_entities;

	// RR2DO2: if in flyby, reset the flyby
	if ( ent->client->inFlyBy ) {
		trap_SendServerCommand( clientNum, "flyby" );
	}

	if ( SetTeam( ent, "spectator" ) ) {
		ent->client->switchTeamTime = level.time + 5000;
	}

	ent->client->ps.persistant[PERS_FLAGS] |= PF_JOINEDTEAM;
	ent->client->punishTime = level.time + ( 60 * 1000 * mins );
	trap_SendServerCommand( clientNum, va( "punished %d", mins ) );
	G_Q3F_AdminPrint( admin, "Punished %s for %d minute%s.\n", ent->client->pers.netname, mins, mins == 1 ? "" : "s" );
}

static void G_ETF_AdminMute( gentity_t *admin ) {
	// mute player
	char	   player[16];
	gentity_t *ent;

	trap_Argv( 2, player, sizeof( player ) );

	if ( !*player ) {
		G_Q3F_AdminPrint( admin, "Usage: admin mute playerid\n" );
		return;
	}

	ent = G_Q3F_AdminGetClient( player );
	if ( !ent ) {
		G_Q3F_AdminPrint( admin, "Invalid player index\n" );
		return;
	}

	if ( ent->client->sess.adminLevel != ADMIN_NONE ) {
		G_Q3F_AdminPrint( admin, "Cannot mute an admin\n" );
		return;
	}

	if ( ent->client->sess.muted ) {
		G_Q3F_AdminPrint( admin, "Player is already muted\n" );
		return;
	}

	G_Q3F_MuteClient( ent, qtrue );
	trap_SendServerCommand( ent - g_entities, "cp \"You've been muted!\n\"" );
	trap_SendServerCommand( -1, va( "print \"%s^7 has been muted!\n\"", ent->client->pers.netname ) );
}

static void G_ETF_AdminUnMute( gentity_t *admin ) {
	// mute player
	char	   player[16];
	gentity_t *ent;

	trap_Argv( 2, player, sizeof( player ) );

	if ( !*player ) {
		G_Q3F_AdminPrint( admin, "Usage: admin unmute playerid\n" );
		return;
	}

	ent = G_Q3F_AdminGetClient( player );
	if ( !ent ) {
		G_Q3F_AdminPrint( admin, "Invalid player index\n" );
		return;
	}

	if ( ent->client->sess.adminLevel != ADMIN_NONE && ( !admin || admin->client->sess.adminLevel < ADMIN_FULL ) ) {
		G_Q3F_AdminPrint( admin, "Cannot unmute an admin\n" );
		return;
	}

	if ( !ent->client->sess.muted ) {
		G_Q3F_AdminPrint( admin, "Player is not muted\n" );
		return;
	}

	G_Q3F_MuteClient( ent, qfalse );
	trap_SendServerCommand( ent - g_entities, "cp \"You've been unmuted!\n\"" );
	trap_SendServerCommand( -1, va( "print \"%s^7 has been unmuted!\n\"", ent->client->pers.netname ) );
}

static void G_ETF_AdminWarn( gentity_t *admin ) {
	char	   text[MAX_STRING_CHARS];
	char	   clean[256];
	char	   player[16];
	gentity_t *ent;

	trap_Argv( 2, player, sizeof( player ) );

	if ( !*player ) {
		G_Q3F_AdminPrint( admin, "Usage: admin warn playerid \"text\"\n" );
		return;
	}

	ent = G_Q3F_AdminGetClient( player );
	if ( !ent ) {
		G_Q3F_AdminPrint( admin, "Invalid player index\n" );
		return;
	}

	G_Q3F_AdminJoinArgs( 3, text, sizeof( text ) );
	if ( !*text ) {
		G_Q3F_AdminPrint( admin, "Usage: admin warn playerid \"text\"\n" );
		return;
	}

	G_Q3F_CleanText( text, clean, sizeof( clean ) );
	trap_SendServerCommand( ent - g_entities, va( "cp \"^1Warning from admin!\n^3%s\"", clean ) );
}

static void G_ETF_AdminTeamName( gentity_t *admin ) {
	char		teamselect[128];
	char		teamname[MAX_CVAR_VALUE_STRING];
	char		rawteamname[MAX_CVAR_VALUE_STRING];
	int			team		= Q3F_TEAM_FREE;
	const char *cvarStr		= NULL;
	vmCvar_t   *cv			= NULL;
	const char *displayTeam = NULL;

	trap_Argv( 2, teamselect, sizeof( teamselect ) );
	G_Q3F_AdminJoinArgs( 3, rawteamname, sizeof( rawteamname ) );
	G_Q3F_CleanText( rawteamname, teamname, sizeof( teamname ) );

	if ( !*teamselect ) {
		G_Q3F_AdminPrint( admin, "Usage: admin teamname color \"team name\"\n" );
		return;
	}

	if ( teamselect[0] >= '1' && teamselect[0] <= '4' && teamselect[1] == '\0' ) {
		team = Q_atoi( teamselect );
	} else {
		team = G_Q3F_GetTeamNum( teamselect );
	}

	if ( team <= Q3F_TEAM_FREE || team >= Q3F_TEAM_SPECTATOR ) {
		G_Q3F_AdminPrint( admin, "Invalid team string\n" );
		return;
	}

	if ( !( g_q3f_allowedteams & ( 1 << team ) ) ) {
		G_Q3F_AdminPrint( admin, "Team not enabled\n" );
		return;
	}

	switch ( team ) {
		case Q3F_TEAM_RED:
			cvarStr		= "g_etf_redteam";
			displayTeam = "Red";
			cv			= &g_redteam;
			break;
		case Q3F_TEAM_BLUE:
			cvarStr		= "g_etf_blueteam";
			displayTeam = "Blue";
			cv			= &g_blueteam;
			break;
		case Q3F_TEAM_YELLOW:
			cvarStr		= "g_etf_yellowteam";
			displayTeam = "Yellow";
			cv			= &g_yellowteam;
			break;
		case Q3F_TEAM_GREEN:
			cvarStr		= "g_etf_greenteam";
			displayTeam = "Green";
			cv			= &g_greenteam;
			break;
		default:
			break; // Won't reach
	}

	if ( cv == NULL || cvarStr == NULL || cvarStr[0] == '\0' || displayTeam == NULL || displayTeam[0] == '\0' ) {
		return;
	}

	if ( teamname[0] == '\0' ) {
		G_Q3F_AdminPrint( admin, "Current %s team name is '%s^7'\n", displayTeam, cv->string );
		return;
	}

	trap_Cvar_Set( cvarStr, teamname );
	trap_Cvar_Update( cv );
	G_Q3F_AdminPrint( admin, "%s team name set to '%s^7'.\n", displayTeam, teamname );
	trap_SendServerCommand( -1, va( "print \"%s team name has been changed to '%s^7'\n\"", displayTeam, teamname ) );
}

static void G_ETF_AdminBot( gentity_t *admin ) {
#ifdef BUILD_BOTS
	Bot_Interface_ConsoleCommand( 0 );
	return;
#endif

#ifdef DREVIL_BOT_SUPPORT
	Bot_Interface_ConsoleCommand();
	return;
#endif
	G_Q3F_AdminPrint( admin, "Bot support disabled in this build\n" );
}

/*
**	The functions called from g_cmds.c
*/

void G_Q3F_RCONPasswordCommand( gentity_t *ent ) {
	char password[MAX_STRING_CHARS];
	char buff[MAX_STRING_CHARS];

	if ( !( ent->r.svFlags & SVF_BOT ) && !strcmp( ent->client->pers.ipStr, "localhost" ) &&
		 trap_Cvar_VariableIntegerValue( "cl_running" ) > 0 ) {
		ent->client->sess.adminLevel	= ADMIN_FULL;
		ent->client->sess.adminAttempts = 0;
		trap_SendServerCommand( ent->s.number, "hud_auth_rcon 1" );
		trap_SendServerCommand( ent->s.number, "hud_auth_admin 1" );
		return;
	}

	trap_Cvar_VariableStringBuffer( "rconpassword", buff, sizeof( buff ) );
	trap_Argv( 1, password, sizeof( password ) );

	if ( *buff && G_Q3F_PasswordEquals( password, buff ) ) {
		ent->client->sess.adminLevel	= ADMIN_FULL;
		ent->client->sess.adminAttempts = 0;
		trap_SendServerCommand( ent->s.number, "hud_auth_rcon 1" );
		trap_SendServerCommand( ent->s.number, "hud_auth_admin 1" );
	} else {
		trap_SendServerCommand( ent->s.number, "hud_auth_rcon 0" );
		if ( *buff ) {
			G_Q3F_AdminRecordAuthFailure( ent );
		}
	}
}

void G_Q3F_AdminPasswordCommand( gentity_t *admin ) {
	// User wants to authenticate as an admin

	char password[MAX_STRING_CHARS];

	if ( trap_Argc() < 2 ) {
		G_Q3F_AdminPrint( admin, "Usage: adminpassword <password>\n" );
		return;
	}
	trap_Argv( 1, password, sizeof( password ) );

	if ( *g_adminPassword.string && G_Q3F_PasswordEquals( password, g_adminPassword.string ) ) {
		admin->client->sess.adminLevel	  = ADMIN_FULL;
		admin->client->sess.adminAttempts = 0;
		G_Q3F_AdminPrint( admin, "Admin password accepted.\n" );
		trap_SendServerCommand( admin->s.number, "hud_auth_admin 1" );
	} else if ( *g_matchPassword.string && G_Q3F_PasswordEquals( password, g_matchPassword.string ) ) {
		if ( admin->client->sess.adminLevel < ADMIN_MATCH ) {
			admin->client->sess.adminLevel = ADMIN_MATCH;
		}
		admin->client->sess.adminAttempts = 0;
		G_Q3F_AdminPrint( admin, "Match admin password accepted.\n" );
		trap_SendServerCommand( admin->s.number, "hud_auth_admin 1" );
	} else {
		G_Q3F_AdminPrint( admin, "Wrong password / password not set.\n" );
		trap_SendServerCommand( admin->s.number, "hud_auth_admin 0" );
		if ( *g_adminPassword.string || *g_matchPassword.string ) {
			G_Q3F_AdminRecordAuthFailure( admin );
		}
		return;
	}
}

static const g_q3f_adminCmd_t adminCmds[] = { { "addip", G_Q3F_AdminAddIP, ADMIN_FULL },
											  { "bot", G_ETF_AdminBot, ADMIN_FULL },
											  { "capturelimit", G_Q3F_AdminCapturelimit, ADMIN_MATCH },
											  { "ceasefire", G_Q3F_AdminCeaseFire, ADMIN_MATCH },
											  { "gameindex", G_Q3F_AdminGameIndex, ADMIN_MATCH },
											  { "listips", G_Q3F_AdminListIPs, ADMIN_MATCH },
											  { "map", G_Q3F_AdminMap, ADMIN_MATCH },
											  { "match", G_Q3F_AdminMatch, ADMIN_MATCH },
											  { "matchpassword", G_Q3F_AdminMatchPassword, ADMIN_FULL },
											  { "mute", G_ETF_AdminMute, ADMIN_MATCH },
											  { "punish", G_ETF_AdminPunish, ADMIN_MATCH },
											  { "removeip", G_Q3F_AdminRemoveIP, ADMIN_FULL },
											  { "status", G_Q3F_AdminStatus, ADMIN_MATCH },
											  { "teamname", G_ETF_AdminTeamName, ADMIN_MATCH },
											  { "timelimit", G_Q3F_AdminTimelimit, ADMIN_MATCH },
											  { "unmute", G_ETF_AdminUnMute, ADMIN_MATCH },
											  { "vote", G_ETF_AdminVote, ADMIN_MATCH },
											  { "warn", G_ETF_AdminWarn, ADMIN_MATCH } };

#define numAdminCmds	( int )ARRAY_LEN( adminCmds )
#define numUsageColumns 3
#define numUsageRows	( numAdminCmds / numUsageColumns ) + ( ( numAdminCmds % numUsageColumns ) ? 1 : 0 )

void G_Q3F_AdminCommand( gentity_t *admin ) {
	// User wants to do an admin command
	int	 i;
	char command[64];

	if ( admin && !( admin->client->sess.adminLevel >= ADMIN_MATCH ) ) {
		G_Q3F_AdminPrint( admin, "Please identify yourself with adminpassword first.\n" );
		return;
	}

	trap_Argv( 1, command, sizeof( command ) );
	for ( i = 0; i < numAdminCmds; i++ ) {
		if ( !Q_stricmp( command, adminCmds[i].cmdName ) ) {
			if ( admin && admin->client->sess.adminLevel < adminCmds[i].minLevel ) {
				G_Q3F_AdminPrint( admin, "You do not have authority to use '%s'.\n", adminCmds[i].cmdName );
				return;
			}
			adminCmds[i].func( admin );
			return;
		}
	}

	G_Q3F_AdminPrint( admin, "Usage: admin <command> <arguments>\n" );
	G_Q3F_AdminPrint( admin, "Available command list:\n" );
	for ( i = 0; i < numUsageRows; i++ ) {
		if ( i + numUsageRows * 2 + 1 <= numAdminCmds ) {
			G_Q3F_AdminPrint( admin, "%-16s%-16s%-16s\n", adminCmds[i].cmdName, adminCmds[i + numUsageRows].cmdName,
							  adminCmds[i + numUsageRows * 2].cmdName );
		} else if ( i + numUsageRows + 1 <= numAdminCmds ) {
			G_Q3F_AdminPrint( admin, "%-16s%-16s\n", adminCmds[i].cmdName, adminCmds[i + numUsageRows].cmdName );
		} else {
			G_Q3F_AdminPrint( admin, "%-16s\n", adminCmds[i].cmdName );
		}
	}
}

void G_Q3F_AdminCommand_ClientOnly( gentity_t *admin ) {
	char command[64];

	if ( !admin ) {
		return;
	}

	if ( !( admin->client->sess.adminLevel >= ADMIN_MATCH ) ) {
		G_Q3F_AdminPrint( admin, "Please identify yourself with adminpassword first.\n" );
		return;
	}

	trap_Argv( 1, command, sizeof( command ) );

	if ( !Q_stricmp( "iplist", command ) ) {
		G_Q3F_AdminClientIPs( admin );
	} else if ( !Q_stricmp( "banlist", command ) ) {
		G_Q3F_AdminBannedIPs( admin );
	}
}

/*
** Automated tempbanning for in-game activities
*/

void G_Q3F_AdminCheckBannedPlayers( void ) {
	// Check all players, kick them if they're banned

	gentity_t *player;
	char	  *reason = NULL;
	char	   banbuff[MAX_STRING_CHARS];

	for ( player = g_entities; player < &g_entities[MAX_CLIENTS]; player++ ) {
		if ( !player->client || player->client->pers.localClient || ( player->r.svFlags & SVF_BOT ) ) {
			continue;
		}
		if ( !player->inuse && player->client->pers.connected != CON_CONNECTING ) {
			continue;
		}
		if ( G_FilterPacket( player->client->pers.ipStr, &reason ) ) {
			Q_strncpyz( banbuff, "Banned: ", sizeof( banbuff ) );
			Q_strcat( banbuff, sizeof( banbuff ), reason ? reason : "Banned" );
			G_Q3F_DropClient( player, banbuff );
		}
	}
}

void G_Q3F_AdminTempBan( gentity_t *player, const char *reason, int time ) {
	// Kick a player.
	char clean[256];

	if ( !g_filterBan.integer || !player || !player->client || ( player->r.svFlags & SVF_BOT ) ||
		 player->client->pers.localClient || player->client->pers.connected == CON_DISCONNECTED ) {
		return;
	}

	G_Q3F_CleanText( reason ? reason : "No reason", clean, sizeof( clean ) );
	trap_SendServerCommand( player->s.number, va( "print \"Temp ban: %s\"", clean[0] ? clean : "No reason" ) );

	AddIP( NULL, player->client->pers.ipStr, time, clean );
	G_Q3F_AdminCheckBannedPlayers();
	g_q3f_banCheckTime = G_Q3F_AdminNextExpireBans();
}

/*
**	Maintenance routines
*/

int G_Q3F_AdminNextExpireBans( void ) {
	// Expire any 'past' bans, return the next expiry time.

	g_q3f_extIpFilter_t *filter;
	q3f_data_t			*data;
	intptr_t			 index;
	int					 nexttime = 0;
	qboolean			 removed  = qfalse;

	if ( !ipFilters ) {
		return 0;
	}

	// Delete one at a time and restart the scan; G_Q3F_ArrayDel can compact the array.
	for ( ;; ) {
		qboolean found = qfalse;
		nexttime	   = 0;

		for ( index = -1; ( data = G_Q3F_ArrayTraverse( ipFilters, &index ) ) != NULL; ) {
			filter = data->d.ptrdata;
			if ( !filter->endtime ) {
				continue;
			}
			if ( filter->endtime <= level.time ) {
				G_Q3F_FreeIPFilter( filter );
				G_Q3F_ArrayDel( ipFilters, index );
				found	= qtrue;
				removed = qtrue;
				break;
			}
			if ( !nexttime || filter->endtime < nexttime ) {
				nexttime = filter->endtime;
			}
		}

		if ( !found ) {
			break;
		}
		if ( !ipFilters->used ) {
			G_Q3F_ArrayDestroy( ipFilters );
			ipFilters = NULL;
			break;
		}
	}

	if ( removed ) {
		UpdateIPBans();
	}
	return nexttime;
}

void G_Q3F_ShoutcastLoginCommand( gentity_t *player ) {
	// User wants to authenticate as a shoutcaster

	char password[MAX_STRING_CHARS];

	if ( trap_Argc() < 2 ) {
		G_Q3F_AdminPrint( player, "Usage: sclogin <password>\n" );
		return;
	}
	trap_Argv( 1, password, sizeof( password ) );

	if ( *g_shoutcastPassword.string && G_Q3F_PasswordEquals( password, g_shoutcastPassword.string ) ) {
		player->client->sess.shoutcaster   = qtrue;
		player->client->sess.adminAttempts = 0;
		G_Q3F_AdminPrint( player, "Shoutcast password accepted.\n" );
		trap_SendServerCommand( player->s.number, "hud_auth_shoutcast 1" );
	} else {
		G_Q3F_AdminPrint( player, "Wrong password / password not set.\n" );
		trap_SendServerCommand( player->s.number, "hud_auth_shoutcast 0" );
		if ( *g_shoutcastPassword.string ) {
			G_Q3F_AdminRecordAuthFailure( player );
		}
		return;
	}
}
