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

#ifdef CGAMEDLL
#include "../cgame/cg_local.h"
#else
#include "g_local.h"
#endif

/*
**  Map tracemap view generation
*/

#define MAX_WORLD_HEIGHT MAX_MAP_SIZE  // maximum world height
#define MIN_WORLD_HEIGHT -MAX_MAP_SIZE // minimum world height

#define TRACEMAP_SIZE 512 // keeg default was 256, we want more granulity

typedef struct tracemap_s {
	qboolean loaded;
	byte	 pixels[TRACEMAP_SIZE][TRACEMAP_SIZE][4]; // raw BGRA cell data from the TGA
	float	 sky_table[256];						  // scaled sky heights by raw blue value
	float	 skyground_table[256];					  // scaled sky-ground heights by raw green value
	float	 ground_table[256];						  // scaled ground heights by raw red value
	vec2_t	 world_mins, world_maxs;
	int		 groundfloor, groundceil;
} tracemap_t;

static tracemap_t tracemap;

#ifdef CGAMEDLL
typedef struct tracemapGen_s {
	float sky[TRACEMAP_SIZE][TRACEMAP_SIZE];
	float skyground[TRACEMAP_SIZE][TRACEMAP_SIZE];
	float ground[TRACEMAP_SIZE][TRACEMAP_SIZE];
} tracemapGen_t;
#endif

static vec2_t one_over_mapgrid_factor;

static ID_INLINE int BG_DecodeTracemapIntLE( const byte *data ) {
	uint32_t value = ( uint32_t )data[0] | ( ( uint32_t )data[1] << 8 ) | ( ( uint32_t )data[2] << 16 ) |
					 ( ( uint32_t )data[3] << 24 );
	int		 result;

	memcpy( &result, &value, sizeof( result ) );
	return result;
}

static ID_INLINE qboolean BG_ValidTracemapMetadata( int value ) {
	return value >= MIN_WORLD_HEIGHT && value <= MAX_WORLD_HEIGHT;
}

static ID_INLINE void BG_ClampTracemapGrid( int *x, int *y ) {
	if ( *x < 0 ) {
		*x = 0;
	} else if ( *x > TRACEMAP_SIZE - 1 ) {
		*x = TRACEMAP_SIZE - 1;
	}

	if ( *y < 0 ) {
		*y = 0;
	} else if ( *y > TRACEMAP_SIZE - 1 ) {
		*y = TRACEMAP_SIZE - 1;
	}
}

static ID_INLINE void BG_GetTracemapGrid( const vec3_t pos, int *x, int *y ) {
	float px = pos[0];
	float py = pos[1];
	int	  i, j;

	if ( px < tracemap.world_mins[0] ) {
		px = tracemap.world_mins[0];
	} else if ( px > tracemap.world_maxs[0] ) {
		px = tracemap.world_maxs[0];
	}

	if ( py < tracemap.world_maxs[1] ) {
		py = tracemap.world_maxs[1];
	} else if ( py > tracemap.world_mins[1] ) {
		py = tracemap.world_mins[1];
	}

	i = ( int )Q_ftol( ( px - tracemap.world_mins[0] ) * one_over_mapgrid_factor[0] );
	j = ( int )Q_ftol( ( py - tracemap.world_mins[1] ) * one_over_mapgrid_factor[1] );

	// rain - re-clamp the points, because a rounding error can cause
	// them to go outside the array
	BG_ClampTracemapGrid( &i, &j );

	*x = i;
	*y = j;
}

#ifdef CGAMEDLL
static void BG_WriteTracemapIntLE( fileHandle_t f, int value ) {
	uint32_t u = ( uint32_t )value;
	byte	 bytes[4];

	bytes[0] = ( byte )( u & 0xff );
	bytes[1] = ( byte )( ( u >> 8 ) & 0xff );
	bytes[2] = ( byte )( ( u >> 16 ) & 0xff );
	bytes[3] = ( byte )( ( u >> 24 ) & 0xff );
	trap_FS_Write( bytes, sizeof( bytes ), f );
}

void CG_GenerateTracemap( void ) {
	trace_t		   tr;
	vec3_t		   start, end;
	int			   i, j;
	float		   x_step, y_step;
	int			   topdownmin, topdownmax;
	int			   skygroundmin, skygroundmax;
	int			   min, max;
	float		   scalefactor;
	fileHandle_t   f;
	byte		   data;
	int			   lastDraw	  = 0;
	int			   tracecount = 0;
	int			   ms;
	char		   lwrmapname[MAX_QPATH];
	tracemapGen_t *gen;

	if ( !developer.integer ) {
		CG_Printf( BOX_PRINT_MODE_CHAT, "Can only generate a tracemap in developer mode.\n" );
		return;
	}

	if ( !cg.mapcoordsValid ) {
		CG_Printf( BOX_PRINT_MODE_CHAT, "Need valid mapcoords in the worldspawn to be able to generate a tracemap.\n" );
		return;
	}

	if ( !( cg.mapcoordsMaxs[0] > cg.mapcoordsMins[0] ) || !( cg.mapcoordsMins[1] > cg.mapcoordsMaxs[1] ) ||
		 ( cg.mapcoordsMaxs[0] - cg.mapcoordsMins[0] ) != ( cg.mapcoordsMins[1] - cg.mapcoordsMaxs[1] ) ) {
		CG_Printf( BOX_PRINT_MODE_CHAT, "Mapcoords need to be square and non-empty.\n" );
		return;
	}

	gen = ( tracemapGen_t * )malloc( sizeof( *gen ) );
	if ( !gen ) {
		CG_Printf( BOX_PRINT_MODE_CHAT, "Unable to allocate tracemap generation buffer.\n" );
		return;
	}

	// Topdown tracing
	CG_Printf( BOX_PRINT_MODE_CHAT, "Generating level heightmap and level mask...\n" );

	memset( gen, 0, sizeof( *gen ) );
	tracemap.loaded = qfalse;

	topdownmax = MIN_WORLD_HEIGHT;
	topdownmin = MAX_WORLD_HEIGHT;

	// calculate the size of the level
	// ok, i'm lazy. Hijack commandmap extends for now and default to a TRACEMAP_SIZE by TRACEMAP_SIZE datablock
	x_step = ( cg.mapcoordsMaxs[0] - cg.mapcoordsMins[0] ) / ( float )TRACEMAP_SIZE;
	y_step = ( cg.mapcoordsMaxs[1] - cg.mapcoordsMins[1] ) / ( float )TRACEMAP_SIZE;

	for ( i = 0; i < TRACEMAP_SIZE; i++ ) {
		start[0] = end[0] = cg.mapcoordsMins[0] + i * x_step;
		for ( j = 0; j < TRACEMAP_SIZE; j++ ) {
			start[1] = end[1] = cg.mapcoordsMins[1] + j * y_step;
			start[2]		  = MAX_WORLD_HEIGHT;
			end[2]			  = MIN_WORLD_HEIGHT;

			// Find the ceiling
			CG_Trace( &tr, start, NULL, NULL, end, ENTITYNUM_NONE, MASK_SOLID | MASK_WATER );
			start[2] = tr.endpos[2] - 1;
			tracecount++;

			// Find ground
			while ( 1 ) {
				// Perform traces up to the sky, repeating at a higher start height if we start
				// inside a solid.

				if ( start[2] <= MIN_WORLD_HEIGHT ) {
					gen->ground[j][i] = MIN_WORLD_HEIGHT;
					break;
				}
				if ( end[2] <= MIN_WORLD_HEIGHT ) {
					end[2] = MIN_WORLD_HEIGHT + 1;
				}
				CG_Trace( &tr, start, NULL, NULL, end, ENTITYNUM_NONE, ( MASK_SOLID | MASK_WATER ) );
				tracecount++;
				if ( tr.startsolid ) { // Stuck in something, skip over it.
					start[2] -= 64;
				} else if ( tr.fraction == 1 ) { // Didn't hit anything, we're (probably) outside the world
					gen->ground[j][i] = MIN_WORLD_HEIGHT;
					break;
				} else {
					gen->ground[j][i] = tr.endpos[2];
					if ( !( tr.surfaceFlags & SURF_NODRAW ) ) {
						if ( gen->ground[j][i] > topdownmax ) {
							topdownmax = gen->ground[j][i];
						}
						if ( gen->ground[j][i] < topdownmin ) {
							topdownmin = gen->ground[j][i];
						}
					}
					break;
				}
			}

			// bit hacky, get some console output going
			ms = trap_Milliseconds();
			if ( !( ( lastDraw <= ms ) && ( lastDraw > ms - 500 ) ) ) {
				lastDraw = ms;

				Com_Printf( "%i of %i gridpoints calculated (%.2f%%), %i total traces\n", i * TRACEMAP_SIZE + j,
							TRACEMAP_SIZE * TRACEMAP_SIZE,
							( ( i * TRACEMAP_SIZE + j ) / ( float )( TRACEMAP_SIZE * TRACEMAP_SIZE ) ) * 100.f,
							tracecount );
				trap_UpdateScreen();
			}
		}
	}
	Com_Printf( "%i of %i gridpoints calculated (%.2f%%), %i total traces\n", i * TRACEMAP_SIZE,
				TRACEMAP_SIZE * TRACEMAP_SIZE,
				( ( i * TRACEMAP_SIZE ) / ( float )( TRACEMAP_SIZE * TRACEMAP_SIZE ) ) * 100.f, tracecount );
	trap_UpdateScreen();

	// Sky tracing
	CG_Printf( BOX_PRINT_MODE_CHAT, "Generating sky heightmap and sky mask...\n" );

	max = MIN_WORLD_HEIGHT;
	min = MAX_WORLD_HEIGHT;

	for ( i = 0; i < TRACEMAP_SIZE; i++ ) {
		start[0] = end[0] = cg.mapcoordsMins[0] + i * x_step;
		for ( j = 0; j < TRACEMAP_SIZE; j++ ) {
			start[1] = end[1] = cg.mapcoordsMins[1] + j * y_step;
			// start[2] = MIN_WORLD_HEIGHT;
			start[2] = gen->ground[j][i];
			end[2]	 = MAX_WORLD_HEIGHT;

			if ( start[2] == MIN_WORLD_HEIGHT ) {
				// we got a hole here, no need to trace
				gen->sky[j][i] = MAX_WORLD_HEIGHT;
			} else {
				// Find sky
				while ( 1 ) {
					// Perform traces up to the sky, repeating at a higher start height if we start
					// inside a solid.

					if ( start[2] >= MAX_WORLD_HEIGHT ) {
						gen->sky[j][i] = MAX_WORLD_HEIGHT;
						break;
					}
					if ( end[2] >= MAX_WORLD_HEIGHT ) {
						end[2] = MAX_WORLD_HEIGHT - 1;
					}
					CG_Trace( &tr, start, NULL, NULL, end, ENTITYNUM_NONE, MASK_SOLID );
					tracecount++;
					if ( tr.startsolid ) { // Stuck in something, skip over it.
						// can happen, tr.endpos still is valid even if we're starting in a solid but trace out of it
						// hitting the next surface
						if ( tr.surfaceFlags & SURF_SKY ) {
							// are we in a solid?
							if ( !( CG_PointContents( tr.endpos, ENTITYNUM_NONE ) & ( MASK_SOLID | MASK_WATER ) ) ) {
								gen->sky[j][i] = tr.endpos[2];
								if ( gen->sky[j][i] > max ) {
									max = gen->sky[j][i];
								}
								if ( gen->sky[j][i] < min ) {
									min = gen->sky[j][i];
								}
								break;
							} else {
								// skip over it
								start[2] = tr.endpos[2] + 1;
							}
						} else {
							start[2] = tr.endpos[2] + 1;
						}
					} else if ( tr.fraction == 1 ) { // Didn't hit anything, we're (probably) outside the world
						gen->sky[j][i] = MAX_WORLD_HEIGHT;
						break;
					} else if ( tr.surfaceFlags & SURF_SKY ) { // Hit sky, this is where we start.
						gen->sky[j][i] = tr.endpos[2];
						if ( gen->sky[j][i] > max ) {
							max = gen->sky[j][i];
						}
						if ( gen->sky[j][i] < min ) {
							min = gen->sky[j][i];
						}
						break;
					} else {
						// hit something else, skip over it
						start[2] = tr.endpos[2] + 64;
					}
				}
			}

			// bit hacky, get some console output going
			ms = trap_Milliseconds();
			if ( !( ( lastDraw <= ms ) && ( lastDraw > ms - 500 ) ) ) {
				lastDraw = ms;

				Com_Printf( "%i of %i gridpoints calculated (%.2f%%), %i total traces\n", i * TRACEMAP_SIZE + j,
							TRACEMAP_SIZE * TRACEMAP_SIZE,
							( ( i * TRACEMAP_SIZE + j ) / ( float )( TRACEMAP_SIZE * TRACEMAP_SIZE ) ) * 100.f,
							tracecount );
				trap_UpdateScreen();
			}
		}
	}
	Com_Printf( "%i of %i gridpoints calculated (%.2f%%), %i total traces\n", i * TRACEMAP_SIZE,
				TRACEMAP_SIZE * TRACEMAP_SIZE,
				( ( i * TRACEMAP_SIZE ) / ( float )( TRACEMAP_SIZE * TRACEMAP_SIZE ) ) * 100.f, tracecount );
	trap_UpdateScreen();

	// More groundtrace, find ceilings for areas where we don't have ground
	CG_Printf( BOX_PRINT_MODE_CHAT, "Generating sky groundmap...\n" );

	skygroundmin = MAX_WORLD_HEIGHT;
	skygroundmax = MIN_WORLD_HEIGHT;

	for ( i = 0; i < TRACEMAP_SIZE; i++ ) {
		start[0] = end[0] = cg.mapcoordsMins[0] + i * x_step;
		for ( j = 0; j < TRACEMAP_SIZE; j++ ) {
			start[1] = end[1] = cg.mapcoordsMins[1] + j * y_step;
			start[2]		  = MAX_WORLD_HEIGHT;
			end[2]			  = MIN_WORLD_HEIGHT;

			if ( gen->sky[j][i] == MAX_WORLD_HEIGHT && gen->ground[j][i] != MIN_WORLD_HEIGHT ) {
				// Find the ceiling
				CG_Trace( &tr, start, NULL, NULL, end, ENTITYNUM_NONE, MASK_SOLID | MASK_WATER );
				tracecount++;
				if ( tr.fraction == 1 ) { // Didn't hit anything, we're (probably) outside the world
					gen->skyground[j][i] = MIN_WORLD_HEIGHT;
				} else {
					gen->skyground[j][i] = tr.endpos[2];
				}
			} else {
				gen->skyground[j][i] = gen->ground[j][i];
			}

			if ( gen->skyground[j][i] != MIN_WORLD_HEIGHT ) {
				if ( gen->skyground[j][i] > skygroundmax ) {
					skygroundmax = gen->skyground[j][i];
				}
				if ( gen->skyground[j][i] < skygroundmin ) {
					skygroundmin = gen->skyground[j][i];
				}
			}

			// bit hacky, get some console output going
			ms = trap_Milliseconds();
			if ( !( ( lastDraw <= ms ) && ( lastDraw > ms - 500 ) ) ) {
				lastDraw = ms;

				Com_Printf( "%i of %i gridpoints calculated (%.2f%%), %i total traces\n", i * TRACEMAP_SIZE + j,
							TRACEMAP_SIZE * TRACEMAP_SIZE,
							( ( i * TRACEMAP_SIZE + j ) / ( float )( TRACEMAP_SIZE * TRACEMAP_SIZE ) ) * 100.f,
							tracecount );
				trap_UpdateScreen();
			}
		}
	}
	Com_Printf( "%i of %i gridpoints calculated (%.2f%%), %i total traces\n", i * TRACEMAP_SIZE,
				TRACEMAP_SIZE * TRACEMAP_SIZE,
				( ( i * TRACEMAP_SIZE ) / ( float )( TRACEMAP_SIZE * TRACEMAP_SIZE ) ) * 100.f, tracecount );
	trap_UpdateScreen();

	// R: topdown mask
	// G: there is sky here yes/no mask
	// B: sky mask
	// A: there is map here yes/no mask

	// scale everything to a colour 256 range

	// min is 0
	// max is 255
	// rain - etmain REALLY expects 1 to 255, so I'm changing this to
	// generate that instead, so that etpro tracemaps can be used with
	// etmain
	if ( topdownmax == topdownmin ) {
		scalefactor = 1.f;
	} else {
		scalefactor = 254.f / ( topdownmax - topdownmin );
	}
	for ( i = 0; i < TRACEMAP_SIZE; i++ ) {
		for ( j = 0; j < TRACEMAP_SIZE; j++ ) {
			if ( gen->ground[i][j] >= topdownmin ) {
				gen->ground[i][j] = 1.0 + ( gen->ground[i][j] - topdownmin ) * scalefactor;
			}

			// rain - hard clamp because *min and *max are rounded :(
			if ( gen->ground[i][j] < 1.0 ) {
				gen->ground[i][j] = 1.0;
			} else if ( gen->ground[i][j] > 255.0 ) {
				gen->ground[i][j] = 255.0;
			}
		}
	}

	// min is 0
	// max is 255
	// rain - this is d&l, min=1 max=255
	if ( skygroundmax == skygroundmin ) {
		scalefactor = 1.f;
	} else {
		scalefactor = 254.f / ( skygroundmax - skygroundmin );
	}
	for ( i = 0; i < TRACEMAP_SIZE; i++ ) {
		for ( j = 0; j < TRACEMAP_SIZE; j++ ) {
			if ( gen->skyground[i][j] >= skygroundmin ) {
				gen->skyground[i][j] = 1.0 + ( gen->skyground[i][j] - skygroundmin ) * scalefactor;
			}

			// rain - hard clamp because *min and *max are rounded :(
			if ( gen->skyground[i][j] < 1.0 ) {
				gen->skyground[i][j] = 1.0;
			} else if ( gen->skyground[i][j] > 255.0 ) {
				gen->skyground[i][j] = 255.0;
			}
		}
	}

	// no sky is 0
	// min is 1
	// max is 255
	if ( max - min == 0 ) {
		scalefactor = 1.f;
	} else {
		scalefactor = 254.f / ( max - min );
	}
	for ( i = 0; i < TRACEMAP_SIZE; i++ ) {
		for ( j = 0; j < TRACEMAP_SIZE; j++ ) {
			if ( gen->sky[i][j] == MAX_WORLD_HEIGHT ) {
				gen->sky[i][j] = 0.f;
			} else {
				gen->sky[i][j] = 1.f + ( gen->sky[i][j] - min ) * scalefactor;
			}

			// rain - hard clamp because *min and *max are rounded :(
			if ( gen->sky[i][j] < 0.0 ) {
				gen->sky[i][j] = 0.0;
			} else if ( gen->sky[i][j] > 255.0 ) {
				gen->sky[i][j] = 255.0;
			}
		}
	}

	Q_strncpyz( lwrmapname, cgs.rawmapname, sizeof( lwrmapname ) );
	Q_strlwr( lwrmapname );

	// write tga
	if ( trap_FS_FOpenFile( va( "maps/%s_tracemap.tga", lwrmapname ), &f, FS_WRITE ) < 0 ) {
		CG_Printf( BOX_PRINT_MODE_CHAT, "Could not open tracemap file for writing.\n" );
		free( gen );
		return;
	}

	// header
	data = 0;
	trap_FS_Write( &data, sizeof( data ), f ); // 0
	data = 0;
	trap_FS_Write( &data, sizeof( data ), f ); // 1
	data = 2;
	trap_FS_Write( &data, sizeof( data ), f ); // 2 : uncompressed type
	data = 0;
	trap_FS_Write( &data, sizeof( data ), f ); // 3
	data = 0;
	trap_FS_Write( &data, sizeof( data ), f ); // 4
	data = 0;
	trap_FS_Write( &data, sizeof( data ), f ); // 5
	data = 0;
	trap_FS_Write( &data, sizeof( data ), f ); // 6
	data = 0;
	trap_FS_Write( &data, sizeof( data ), f ); // 7
	data = 0;
	trap_FS_Write( &data, sizeof( data ), f ); // 8
	data = 0;
	trap_FS_Write( &data, sizeof( data ), f ); // 9
	data = 0;
	trap_FS_Write( &data, sizeof( data ), f ); // 10
	data = 0;
	trap_FS_Write( &data, sizeof( data ), f ); // 11
	data = TRACEMAP_SIZE & 255;
	trap_FS_Write( &data, sizeof( data ), f ); // 12 : width
	data = TRACEMAP_SIZE >> 8;
	trap_FS_Write( &data, sizeof( data ), f ); // 13 : width
	data = TRACEMAP_SIZE & 255;
	trap_FS_Write( &data, sizeof( data ), f ); // 14 : height
	data = TRACEMAP_SIZE >> 8;
	trap_FS_Write( &data, sizeof( data ), f ); // 15 : height
	data = 32;
	trap_FS_Write( &data, sizeof( data ), f ); // 16 : pixel size
	data = 0;
	trap_FS_Write( &data, sizeof( data ), f ); // 17

	// R: topdown mask
	// G: there is sky here yes/no mask
	// B: sky mask
	// A: there is map here yes/no mask
	for ( i = 0; i < TRACEMAP_SIZE; i++ ) {
		for ( j = 0; j < TRACEMAP_SIZE; j++ ) {
			if ( i == 0 && j < 6 ) {
				// abuse first six pixels for our extended data
				switch ( j ) {
					case 0:
						BG_WriteTracemapIntLE( f, topdownmin );
						break;
					case 1:
						BG_WriteTracemapIntLE( f, topdownmax );
						break;
					case 2:
						BG_WriteTracemapIntLE( f, skygroundmin );
						break;
					case 3:
						BG_WriteTracemapIntLE( f, skygroundmax );
						break;
					case 4:
						BG_WriteTracemapIntLE( f, min );
						break;
					case 5:
						BG_WriteTracemapIntLE( f, max );
						break;
				}
				continue;
			}

			data = gen->sky[TRACEMAP_SIZE - 1 - i][j];
			trap_FS_Write( &data, sizeof( data ), f ); // b
			if ( gen->skyground[TRACEMAP_SIZE - 1 - i][j] == MIN_WORLD_HEIGHT ) {
				data = 0;
				trap_FS_Write( &data, sizeof( data ), f ); // g
			} else {
				data = gen->skyground[TRACEMAP_SIZE - 1 - i][j];
				trap_FS_Write( &data, sizeof( data ), f ); // g
			}
			if ( gen->ground[TRACEMAP_SIZE - 1 - i][j] == MIN_WORLD_HEIGHT ) {
				data = 0;
				trap_FS_Write( &data, sizeof( data ), f ); // r
				data = 0;
				trap_FS_Write( &data, sizeof( data ), f ); // a
			} else {
				data = gen->ground[TRACEMAP_SIZE - 1 - i][j];
				trap_FS_Write( &data, sizeof( data ), f ); // r
				data = 255;
				trap_FS_Write( &data, sizeof( data ), f ); // a
			}
		}
	}

	// footer
	i = 0;
	trap_FS_Write( &i, sizeof( i ), f ); // extension area offset, 4 bytes
	i = 0;
	trap_FS_Write( &i, sizeof( i ), f ); // developer directory offset, 4 bytes
	trap_FS_Write( "TRUEVISION-XFILE.\0", 18, f );

	trap_FS_FCloseFile( f );
	free( gen );
}
#endif // CGAMEDLL

qboolean BG_LoadTraceMap( const char *rawmapname, vec2_t world_mins, vec2_t world_maxs ) {
	byte		 header[18];
	byte		 datablock[TRACEMAP_SIZE][4];
	fileHandle_t f;
	int			 fileSize;
	int			 i;
	int			 sky_min, sky_max;
	int			 ground_min, ground_max;
	int			 skyground_min, skyground_max;
	float		 scalefactor;
	float		 spanX, spanY;
	char		 lwrmapname[MAX_QPATH];

	tracemap.loaded = qfalse;

	spanX = world_maxs[0] - world_mins[0];
	spanY = world_maxs[1] - world_mins[1];
	if ( !( spanX > 0.0f ) || !( spanX < 1.0e9f ) || !( spanY < 0.0f ) || !( spanY > -1.0e9f ) ) {
		return qfalse;
	}

	Q_strncpyz( lwrmapname, rawmapname, sizeof( lwrmapname ) );
	Q_strlwr( lwrmapname );

	fileSize = trap_FS_FOpenFile( va( "maps/%s_tracemap.tga", lwrmapname ), &f, FS_READ );
	if ( fileSize < ( int )( sizeof( header ) + sizeof( datablock ) * TRACEMAP_SIZE ) ) {
		if ( fileSize >= 0 ) {
			trap_FS_FCloseFile( f );
		}
		return qfalse;
	}

	trap_FS_Read( header, sizeof( header ), f );
	if ( header[0] != 0 || header[1] != 0 || header[2] != 2 || ( header[12] | ( header[13] << 8 ) ) != TRACEMAP_SIZE ||
		 ( header[14] | ( header[15] << 8 ) ) != TRACEMAP_SIZE || header[16] != 32 ) {
		trap_FS_FCloseFile( f );
		return qfalse;
	}

	ground_min = ground_max = MIN_WORLD_HEIGHT;
	skyground_min = skyground_max = MAX_WORLD_HEIGHT;
	sky_min = sky_max = MAX_WORLD_HEIGHT;

	for ( i = 0; i < TRACEMAP_SIZE; i++ ) {
		trap_FS_Read( datablock, sizeof( datablock ), f );
		memcpy( tracemap.pixels[TRACEMAP_SIZE - 1 - i], datablock, sizeof( datablock ) );

		if ( i == 0 ) {
			// abuse first six pixels for our extended data
			ground_min	  = BG_DecodeTracemapIntLE( datablock[0] );
			ground_max	  = BG_DecodeTracemapIntLE( datablock[1] );
			skyground_min = BG_DecodeTracemapIntLE( datablock[2] );
			skyground_max = BG_DecodeTracemapIntLE( datablock[3] );
			sky_min		  = BG_DecodeTracemapIntLE( datablock[4] );
			sky_max		  = BG_DecodeTracemapIntLE( datablock[5] );

			// The metadata cells are sentinels: no sky, no sky ground and no ground.
			memset( tracemap.pixels[TRACEMAP_SIZE - 1], 0, 6 * 4 );
		}
	}

	trap_FS_FCloseFile( f );

	if ( !BG_ValidTracemapMetadata( ground_min ) || !BG_ValidTracemapMetadata( ground_max ) ||
		 !BG_ValidTracemapMetadata( skyground_min ) || !BG_ValidTracemapMetadata( skyground_max ) ||
		 !BG_ValidTracemapMetadata( sky_min ) || !BG_ValidTracemapMetadata( sky_max ) ) {
		return qfalse;
	}

	// Ground
	if ( ground_max == ground_min ) {
		scalefactor = 1.f;
	} else {
		scalefactor = 254.f / ( ground_max - ground_min );
	}
	for ( i = 0; i < 256; i++ ) {
		tracemap.ground_table[i] = ground_min + ( ( float )i / scalefactor );
	}

	// SkyGround
	if ( skyground_max == skyground_min ) {
		scalefactor = 1.f;
	} else {
		scalefactor = 254.f / ( skyground_max - skyground_min );
	}
	for ( i = 0; i < 256; i++ ) {
		tracemap.skyground_table[i] = skyground_min + ( ( float )i / scalefactor );
	}

	// Sky
	if ( sky_max == sky_min ) {
		scalefactor = 1.f;
	} else {
		scalefactor = 254.f / ( sky_max - sky_min );
	}
	for ( i = 0; i < 256; i++ ) {
		tracemap.sky_table[i] = sky_min + ( ( float )i / scalefactor );
	}

	tracemap.world_mins[0] = world_mins[0];
	tracemap.world_mins[1] = world_mins[1];
	tracemap.world_maxs[0] = world_maxs[0];
	tracemap.world_maxs[1] = world_maxs[1];

	one_over_mapgrid_factor[0] = 1.f / ( ( tracemap.world_maxs[0] - tracemap.world_mins[0] ) / ( float )TRACEMAP_SIZE );
	one_over_mapgrid_factor[1] = 1.f / ( ( tracemap.world_maxs[1] - tracemap.world_mins[1] ) / ( float )TRACEMAP_SIZE );

	tracemap.groundfloor = ground_min;
	tracemap.groundceil	 = ground_max;

	tracemap.loaded = qtrue;
	return qtrue;
}

float BG_GetSkyHeightAtPoint( vec3_t pos ) {
	int	 i, j;
	byte raw;

	if ( !tracemap.loaded ) {
		return MAX_WORLD_HEIGHT;
	}

	BG_GetTracemapGrid( pos, &i, &j );

	raw = tracemap.pixels[j][i][0];
	if ( raw == 0 ) {
		return MAX_WORLD_HEIGHT;
	}
	return tracemap.sky_table[raw];
}

float BG_GetSkyGroundHeightAtPoint( vec3_t pos ) {
	int			i, j;
	const byte *pixel;

	if ( !tracemap.loaded ) {
		return MAX_WORLD_HEIGHT;
	}

	BG_GetTracemapGrid( pos, &i, &j );

	pixel = tracemap.pixels[j][i];
	if ( pixel[3] == 0 ) {
		return MAX_WORLD_HEIGHT;
	}
	return tracemap.skyground_table[pixel[1]];
}

float BG_GetGroundHeightAtPoint( vec3_t pos ) {
	int			i, j;
	const byte *pixel;

	if ( !tracemap.loaded ) {
		return MIN_WORLD_HEIGHT;
	}

	BG_GetTracemapGrid( pos, &i, &j );

	pixel = tracemap.pixels[j][i];
	if ( pixel[3] == 0 ) {
		return MIN_WORLD_HEIGHT;
	}
	return tracemap.ground_table[pixel[2]];
}

int BG_GetTracemapGroundFloor( void ) {
	if ( !tracemap.loaded ) {
		return MIN_WORLD_HEIGHT;
	}
	return tracemap.groundfloor;
}

int BG_GetTracemapGroundCeil( void ) {
	if ( !tracemap.loaded ) {
		return MAX_WORLD_HEIGHT;
	}
	return tracemap.groundceil;
}
