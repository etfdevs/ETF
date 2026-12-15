/*
===========================================================================

Wolfenstein: Enemy Territory GPL Source Code
Copyright (C) 1999-2010 id Software LLC, a ZeniMax Media company.

Enemy Territory Fortress
Copyright (C) 2000-2006 Quake III Fortress (Q3F) Development Team / Splash Damage Ltd.
Copyright (C) 2005-2026 Enemy Territory Fortress Development Team

OpenJK
Copyright (C) 2000 - 2013, Raven Software, Inc.
Copyright (C) 2001 - 2013, Activision, Inc.
Copyright (C) 2013 - 2015, OpenJK contributors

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

#include "q_string.h"

#include <assert.h>
#include <ctype.h>
#include <errno.h>
#include <math.h>
#include <stdio.h>
#include <stdarg.h>
#include <stdlib.h>
#include <string.h>

#include "q_color.h"

const byte locase[256] = {
	0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12,
	0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25,
	0x26, 0x27, 0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38,
	0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x3e, 0x3f, 0x40, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x6b,
	0x6c, 0x6d, 0x6e, 0x6f, 0x70, 0x71, 0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x5b, 0x5c, 0x5d, 0x5e,
	0x5f, 0x60, 0x61, 0x62, 0x63, 0x64, 0x65, 0x66, 0x67, 0x68, 0x69, 0x6a, 0x6b, 0x6c, 0x6d, 0x6e, 0x6f, 0x70, 0x71,
	0x72, 0x73, 0x74, 0x75, 0x76, 0x77, 0x78, 0x79, 0x7a, 0x7b, 0x7c, 0x7d, 0x7e, 0x7f, 0x80, 0x81, 0x82, 0x83, 0x84,
	0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x8b, 0x8c, 0x8d, 0x8e, 0x8f, 0x90, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97,
	0x98, 0x99, 0x9a, 0x9b, 0x9c, 0x9d, 0x9e, 0x9f, 0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa,
	0xab, 0xac, 0xad, 0xae, 0xaf, 0xb0, 0xb1, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xbb, 0xbc, 0xbd,
	0xbe, 0xbf, 0xc0, 0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xcb, 0xcc, 0xcd, 0xce, 0xcf, 0xd0,
	0xd1, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xdb, 0xdc, 0xdd, 0xde, 0xdf, 0xe0, 0xe1, 0xe2, 0xe3,
	0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xeb, 0xec, 0xed, 0xee, 0xef, 0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6,
	0xf7, 0xf8, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff };

const byte upcase[256] = {
	0x00, 0x01, 0x02, 0x03, 0x04, 0x05, 0x06, 0x07, 0x08, 0x09, 0x0a, 0x0b, 0x0c, 0x0d, 0x0e, 0x0f, 0x10, 0x11, 0x12,
	0x13, 0x14, 0x15, 0x16, 0x17, 0x18, 0x19, 0x1a, 0x1b, 0x1c, 0x1d, 0x1e, 0x1f, 0x20, 0x21, 0x22, 0x23, 0x24, 0x25,
	0x26, 0x27, 0x28, 0x29, 0x2a, 0x2b, 0x2c, 0x2d, 0x2e, 0x2f, 0x30, 0x31, 0x32, 0x33, 0x34, 0x35, 0x36, 0x37, 0x38,
	0x39, 0x3a, 0x3b, 0x3c, 0x3d, 0x3e, 0x3f, 0x40, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x4b,
	0x4c, 0x4d, 0x4e, 0x4f, 0x50, 0x51, 0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x5b, 0x5c, 0x5d, 0x5e,
	0x5f, 0x60, 0x41, 0x42, 0x43, 0x44, 0x45, 0x46, 0x47, 0x48, 0x49, 0x4a, 0x4b, 0x4c, 0x4d, 0x4e, 0x4f, 0x50, 0x51,
	0x52, 0x53, 0x54, 0x55, 0x56, 0x57, 0x58, 0x59, 0x5a, 0x7b, 0x7c, 0x7d, 0x7e, 0x7f, 0x80, 0x81, 0x82, 0x83, 0x84,
	0x85, 0x86, 0x87, 0x88, 0x89, 0x8a, 0x8b, 0x8c, 0x8d, 0x8e, 0x8f, 0x90, 0x91, 0x92, 0x93, 0x94, 0x95, 0x96, 0x97,
	0x98, 0x99, 0x9a, 0x9b, 0x9c, 0x9d, 0x9e, 0x9f, 0xa0, 0xa1, 0xa2, 0xa3, 0xa4, 0xa5, 0xa6, 0xa7, 0xa8, 0xa9, 0xaa,
	0xab, 0xac, 0xad, 0xae, 0xaf, 0xb0, 0xb1, 0xb2, 0xb3, 0xb4, 0xb5, 0xb6, 0xb7, 0xb8, 0xb9, 0xba, 0xbb, 0xbc, 0xbd,
	0xbe, 0xbf, 0xc0, 0xc1, 0xc2, 0xc3, 0xc4, 0xc5, 0xc6, 0xc7, 0xc8, 0xc9, 0xca, 0xcb, 0xcc, 0xcd, 0xce, 0xcf, 0xd0,
	0xd1, 0xd2, 0xd3, 0xd4, 0xd5, 0xd6, 0xd7, 0xd8, 0xd9, 0xda, 0xdb, 0xdc, 0xdd, 0xde, 0xdf, 0xe0, 0xe1, 0xe2, 0xe3,
	0xe4, 0xe5, 0xe6, 0xe7, 0xe8, 0xe9, 0xea, 0xeb, 0xec, 0xed, 0xee, 0xef, 0xf0, 0xf1, 0xf2, 0xf3, 0xf4, 0xf5, 0xf6,
	0xf7, 0xf8, 0xf9, 0xfa, 0xfb, 0xfc, 0xfd, 0xfe, 0xff,
};

int Q_isprint( int c ) {
	if ( c >= 0x20 && c <= 0x7E ) {
		return ( 1 );
	}
	return ( 0 );
}

int Q_isprintext( int c ) {
	if ( c >= 0x20 && c <= 0x7E ) {
		return ( 1 );
	}
	if ( c >= 0x80 && c <= 0xFE ) {
		return ( 1 );
	}
	return ( 0 );
}

int Q_isgraph( int c ) {
	if ( c >= 0x21 && c <= 0x7E ) {
		return ( 1 );
	}
	if ( c >= 0x80 && c <= 0xFE ) {
		return ( 1 );
	}
	return ( 0 );
}

int Q_islower( int c ) {
	if ( c >= 'a' && c <= 'z' ) {
		return ( 1 );
	}
	return ( 0 );
}

int Q_isupper( int c ) {
	if ( c >= 'A' && c <= 'Z' ) {
		return ( 1 );
	}
	return ( 0 );
}

int Q_isalpha( int c ) {
	if ( ( c >= 'a' && c <= 'z' ) || ( c >= 'A' && c <= 'Z' ) ) {
		return ( 1 );
	}
	return ( 0 );
}

int Q_isnumeric( int c ) {
	if ( c >= '0' && c <= '9' ) {
		return ( 1 );
	}
	return ( 0 );
}

int Q_isalphanumeric( int c ) {
	if ( Q_isalpha( c ) || Q_isnumeric( c ) ) {
		return ( 1 );
	}
	return ( 0 );
}

int Q_isforfilename( int c ) {
	if ( ( Q_isalphanumeric( c ) || c == '_' ) && c != ' ' ) { // space not allowed in filename
		return ( 1 );
	}
	return ( 0 );
}

qboolean Q_isanumber( const char *s ) {
	char  *p;
	double ret;

	if ( *s == '\0' ) {
		return qfalse;
	}

	ret = strtod( s, &p );

	if ( ret == HUGE_VAL || errno == ERANGE ) {
		return qfalse;
	}

	return ( qboolean )( *p == '\0' );
}

qboolean Q_isintegral( float f ) { return ( qboolean )( ( int )f == f ); }

#ifdef _WIN32
#define QDECL				  __cdecl
#define NORETURN			  __declspec( noreturn )
#define FORMAT_PRINTF( x, y ) /* nothing */
#elif defined( __GNUC__ ) || defined( __clang__ )
#define QDECL
#define NORETURN			  __attribute__( ( noreturn ) )
#define FORMAT_PRINTF( x, y ) __attribute__( ( format( printf, x, y ) ) )
#else
#define QDECL
#define NORETURN /* nothing */
#endif

void NORETURN trap_Error( const char *fmt );

static void FORMAT_PRINTF( 1, 2 ) NORETURN QDECL Lib_Error( const char *error, ... ) {
	va_list argptr;
	char	text[8192];

	va_start( argptr, error );
	Q_vsnprintf( text, sizeof( text ), error, argptr );
	va_end( argptr );

	trap_Error( text );
}

/*
=============
Q_strncpyz

Safe strncpy that ensures a trailing zero
=============
*/
void Q_strncpyz_fn( char *dest, const char *src, const int destsize, const char *func, const char *file,
					const int line ) {
	if ( !dest ) {
		Lib_Error( "Q_strncpyz: NULL dest (%s, %s:%i)", func, file, line );
	}
	if ( !src ) {
		Lib_Error( "Q_strncpyz: NULL src (%s, %s:%i)", func, file, line );
	}
	if ( destsize < 1 ) {
		Lib_Error( "Q_strncpyz: destsize < 1 (%s, %s:%i)", func, file, line );
	}

	strncpy( dest, src, ( size_t )destsize - 1 );
	dest[destsize - 1] = '\0';
}

int Q_stricmpn( const char *s1, const char *s2, int n ) {
	unsigned char c1, c2;

	if ( s1 == NULL ) {
		if ( s2 == NULL ) {
			return 0;
		} else {
			return -1;
		}
	} else if ( s2 == NULL ) {
		return 1;
	}

	do {
		c1 = *s1++;
		c2 = *s2++;

		if ( !n-- ) {
			return 0; // strings are equal until end point
		}

		if ( c1 != c2 ) {
			if ( c1 <= 'Z' && c1 >= 'A' ) {
				c1 += ( 'a' - 'A' );
			}

			if ( c2 <= 'Z' && c2 >= 'A' ) {
				c2 += ( 'a' - 'A' );
			}

			if ( c1 != c2 ) {
				return c1 < c2 ? -1 : 1;
			}
		}
	} while ( c1 != '\0' );

	return 0; // strings are equal
}

int Q_strncmp( const char *s1, const char *s2, int n ) {
	unsigned char c1, c2;

	if ( s1 == NULL ) {
		if ( s2 == NULL ) {
			return 0;
		} else {
			return -1;
		}
	} else if ( s2 == NULL ) {
		return 1;
	}

	do {
		c1 = *s1++;
		c2 = *s2++;

		if ( !n-- ) {
			return 0; // strings are equal until end point
		}

		if ( c1 != c2 ) {
			return c1 < c2 ? -1 : 1;
		}
	} while ( c1 != '\0' );

	return 0; // strings are equal
}

qboolean Q_streq( const char *s1, const char *s2 ) {
	unsigned char c1, c2;

	do {
		c1 = *s1++;
		c2 = *s2++;
		if ( c1 != c2 ) {
			return qfalse;
		}
	} while ( c1 != '\0' );

	return qtrue;
}

int Q_strcmp( const char *s1, const char *s2 ) {
	unsigned char c1, c2;

	if ( s1 == NULL ) {
		if ( s2 == NULL ) {
			return 0;
		} else {
			return -1;
		}
	} else if ( s2 == NULL ) {
		return 1;
	}

	do {
		c1 = *s1++;
		c2 = *s2++;

		if ( c1 != c2 ) {
			return c1 < c2 ? -1 : 1;
		}
	} while ( c1 != '\0' );

	return 0; // strings are equal
}

int Q_stricmp( const char *s1, const char *s2 ) {
	unsigned char c1, c2;

	if ( s1 == NULL ) {
		if ( s2 == NULL ) {
			return 0;
		} else {
			return -1;
		}
	} else if ( s2 == NULL ) {
		return 1;
	}

	do {
		c1 = *s1++;
		c2 = *s2++;

		if ( c1 != c2 ) {
			if ( c1 <= 'Z' && c1 >= 'A' ) {
				c1 += ( 'a' - 'A' );
			}

			if ( c2 <= 'Z' && c2 >= 'A' ) {
				c2 += ( 'a' - 'A' );
			}

			if ( c1 != c2 ) {
				return c1 < c2 ? -1 : 1;
			}
		}
	} while ( c1 != '\0' );

	return 0;
}

char *Q_strlwr( char *s1 ) {
	char *s;

	s = s1;
	while ( *s ) {
		*s = locase[( byte )*s];
		s++;
	}
	return s1;
}

char *Q_strupr( char *s1 ) {
	char *s;

	s = s1;
	while ( *s ) {
		*s = upcase[( byte )*s];
		s++;
	}
	return s1;
}

// never goes past bounds or leaves without a terminating 0
void Q_strcat_fn( char *dest, const int size, const char *src, const char *func, const char *file, const int line ) {
	const int l1 = ( int )strlen( dest );

	if ( l1 >= size ) {
		Lib_Error( "Q_strcat: already overflowed" );
		// return;
	}
	if ( strlen( src ) + 1 >
		 ( size_t )( size - l1 ) ) { // do the error here instead of in Q_strncpyz to get a meaningful msg
		Lib_Error( "Q_strcat: cannot append \"%s\" to \"%s\"", src, dest );
		// return;
	}
	Q_strncpyz_fn( dest + l1, src, size - l1, func, file, line );
}

/*size_t Q_strnlen_fn(const char* str, size_t strsz, const char* func, const char* file, const int line) {
	const char *p;
	if (!str) {
		Lib_Error("Q_strnlen: NULL str (%s, %s:%i)", func, file, line);
		//return 0;
	}

	p = memchr(str, 0, strsz);
	return p ? p - str : strsz;
}*/

char *Q_stradd( char *dst, const char *src ) {
	char c;
	while ( ( c = *src++ ) != '\0' ) {
		*dst++ = c;
	}
	*dst = '\0';
	return dst;
}

/*
 * Find the first occurrence of find in s.
 */
const char *Q_stristr( const char *s, const char *find ) {
	char   c, sc;
	size_t len;

	if ( ( c = *find++ ) != 0 ) {
		if ( c >= 'a' && c <= 'z' ) {
			c -= ( 'a' - 'A' );
		}
		len = strlen( find );
		do {
			do {
				if ( ( sc = *s++ ) == 0 ) {
					return NULL;
				}
				if ( sc >= 'a' && sc <= 'z' ) {
					sc -= ( 'a' - 'A' );
				}
			} while ( sc != c );
		} while ( Q_stricmpn( s, find, len ) != 0 );
		s--;
	}
	return s;
}

qboolean Q_IsColorString( const char *p ) {
	if ( !p ) {
		return qfalse;
	}

	if ( p[0] != Q_COLOR_ESCAPE ) {
		return qfalse;
	}

	// A color code must be a printable ASCII character.  Without this check a
	// trailing '^' followed by a newline (for example from text auto-wrapping)
	// is treated as the color code "^\n", which renders as a stray dark red '^'.
	if ( p[1] == '\0' || ( unsigned char )p[1] < ' ' || ( unsigned char )p[1] > 0x7E ) {
		return qfalse;
	}

	if ( p[1] == Q_COLOR_ESCAPE || p[1] == ';' ) {
		return qfalse;
	}

	return qtrue;
}

int Q_PrintStrlen( const char *string ) {
	int			len;
	const char *p;

	if ( !string ) {
		return 0;
	}

	len = 0;
	p	= string;
	while ( *p ) {
		if ( Q_IsColorString( p ) ) {
			p += 2;
			continue;
		}
		p++;
		len++;
	}

	return len;
}

char *Q_CleanStr( char *string ) {
	char *d;
	char *s;
	int	  c;

	s = string;
	d = string;
	while ( ( c = *s ) != 0 ) {
		if ( Q_IsColorString( s ) ) {
			s++;
		} else if ( c >= 0x20 && c <= 0x7E ) {
			*d++ = c;
		}
		s++;
	}
	*d = '\0';

	return string;
}

// strips whitespaces and bad characters
qboolean Q_isBadDirChar( const char c ) {
	const char badchars[] = { '<', '>', ':', '\"', '/', '\\', '|', '?', '*', ' ', '\0' };
	int		   i;

	for ( i = 0; badchars[i] != '\0'; i++ ) {
		if ( c > '\0' && c < ' ' ) {
			return qtrue;
		} else if ( c == badchars[i] ) {
			return qtrue;
		}
	}

	return qfalse;
}

char *Q_CleanDirName( char *dirname ) {
	char *d;
	char *s;

	s = dirname;
	d = dirname;

	// clear trailing .'s
	while ( *s == '.' ) {
		s++;
	}

	while ( *s != '\0' ) {
		if ( !Q_isBadDirChar( *s ) ) {
			*d++ = *s;
		}
		s++;
	}
	*d = '\0';

	return dirname;
}

/*
==================
Q_StripColor

Strips coloured strings in-place using multiple passes: "fgs^^56fds" -> "fgs^6fds" -> "fgsfds"

This function modifies INPUT (is mutable)

(Also strips ^8 and ^9)
==================
*/
void Q_StripColor( char *text ) {
	qboolean doPass = qtrue;
	char	*read;
	char	*write;

	while ( doPass ) {
		doPass = qfalse;
		read = write = text;
		while ( *read ) {
			if ( Q_IsColorString( read ) ) {
				doPass = qtrue;
				read += 2;
			} else {
				// Avoid writing the same data over itself
				if ( write != read ) {
					*write = *read;
				}
				write++;
				read++;
			}
		}
		if ( write < read ) {
			// Add trailing NUL byte if string has shortened
			*write = '\0';
		}
	}
}

/*
Q_strstrip

Description:	Replace strip[x] in string with repl[x] or remove characters entirely
Mutates:		string
Return:			--

Examples:		Q_strstrip( "Bo\nb is h\rairy!!", "\n\r!", "123" );	// "Bo1b is h2airy33"
Q_strstrip( "Bo\nb is h\rairy!!", "\n\r!", "12" );	// "Bo1b is h2airy"
Q_strstrip( "Bo\nb is h\rairy!!", "\n\r!", NULL );	// "Bob is hairy"
*/

/*void Q_strstrip(char* string, const char* strip, const char* repl)
{
	char		*out=string, *p=string, c;
	const char	*s=strip;
	size_t		replaceLen = repl?strlen( repl ):0;
	ptrdiff_t	offset=0;
	qboolean	recordChar = qtrue;

	while ( (c = *p++) != '\0' )
	{
		recordChar = qtrue;
		for ( s=strip; *s; s++ )
		{
			offset = s-strip;
			if ( c == *s )
			{
				if ( !repl || offset >= replaceLen )
					recordChar = qfalse;
				else
					c = repl[offset];
				break;
			}
		}
		if ( recordChar )
			*out++ = c;
	}
	*out = '\0';
}*/

/*
Q_strchrs

Description:	Find any characters in a string. Think of it as a shorthand strchr loop.
Mutates:		--
Return:			first instance of any characters found
otherwise NULL
*/

const char *Q_strchrs( const char *string, const char *search ) {
	const char *p = string, *s = search;

	while ( *p != '\0' ) {
		for ( s = search; *s; s++ ) {
			if ( *p == *s ) {
				return p;
			}
		}
		p++;
	}

	return NULL;
}

#if defined( _MSC_VER ) && ( _MSC_VER < 1900 )
/*
=============
Q_vsnprintf

Special wrapper function for Microsoft's broken _vsnprintf() function.
MinGW comes with its own snprintf() which is not broken.
=============
*/

int Q_vsnprintf( char *str, size_t size, const char *format, va_list ap ) {
	int retval;

	str[size - 1] = '\0';
	retval		  = _vsnprintf( str, size, format, ap );

	if ( ( unsigned int )retval >= size ) {
		// Microsoft doesn't adhere to the C99 standard of vsnprintf,
		// which states that the return value must be the number of
		// bytes written if the output string had sufficient length.
		//
		// Obviously we cannot determine that value from Microsoft's
		// implementation, so we have no choice but to return size.

		str[size - 1] = '\0';
		return ( int )size;
	}

	return retval;
}
#endif

float Q_atof( const char *str ) {
	const float f = strtof( str, NULL );
	return ( isfinite( f ) ? f : 0 );
}

int Q_atoi( const char *str ) { return ( int )strtol( str, NULL, 10 ); }
