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
**
**	cg_atmospheric.c
**
**	Add atmospheric effects (e.g. rain, snow etc.) to view.
**
**	Current supported effects are rain and snow.
**
*/

#include "cg_local.h"

#define MAX_ATMOSPHERIC_HEIGHT MAX_MAP_SIZE	 // maximum world height
#define MIN_ATMOSPHERIC_HEIGHT -MAX_MAP_SIZE // minimum world height

#define MAX_ATMOSPHERIC_PARTICLES	4000 // maximum # of particles
#define MAX_ATMOSPHERIC_DISTANCE	1000 // maximum distance from refdef origin that particles are visible
#define MAX_ATMOSPHERIC_DISTANCE_SQ ( MAX_ATMOSPHERIC_DISTANCE * MAX_ATMOSPHERIC_DISTANCE )

#define ATMOSPHERIC_RAIN_SPEED	( 1.1f * DEFAULT_GRAVITY )
#define ATMOSPHERIC_RAIN_HEIGHT 150

#define ATMOSPHERIC_SNOW_SPEED	( 0.1f * DEFAULT_GRAVITY )
#define ATMOSPHERIC_SNOW_HEIGHT 3

typedef enum { ATM_NONE = 0, ATM_RAIN, ATM_SNOW } atmFXType_t;

typedef struct plane_s {
	vec3_t normal;
	float  dist;
} plane_t;

static plane_t frustum[4];

typedef struct cg_atmosphericParticle_s {
	vec3_t pos, delta, deltaNormalized;
	float  height, weight, groundHeight;
	byte   colour[3];
	byte   active;
} cg_atmosphericParticle_t;

typedef struct cg_atmosphericEffect_s {
	cg_atmosphericParticle_t particles[MAX_ATMOSPHERIC_PARTICLES];
	int						 lastRainTime, numDrops;
	int						 gustStartTime, gustEndTime;
	int						 baseStartTime, baseEndTime;
	int						 gustMinTime, gustMaxTime;
	int						 changeMinTime, changeMaxTime;
	int						 baseMinTime, baseMaxTime;
	float					 baseWeight, gustWeight;
	int						 baseHeightOffset;
	atmFXType_t				 type;
	qhandle_t				 shader;
	polyBuffer_t			*polyBuffer;
	vec3_t					 baseVec, gustVec;

	int dropsActive, oldDropsActive;
} cg_atmosphericEffect_t;

static cg_atmosphericEffect_t cg_atmFx;

static ID_INLINE float CG_AtmDotProduct( const vec3_t a, const vec3_t b ) {
	return a[0] * b[0] + a[1] * b[1] + a[2] * b[2];
}

static ID_INLINE void CG_AtmVectorMA( const vec3_t base, float scale, const vec3_t dir, vec3_t out ) {
	out[0] = base[0] + scale * dir[0];
	out[1] = base[1] + scale * dir[1];
	out[2] = base[2] + scale * dir[2];
}

static ID_INLINE void CG_AtmNormalizeFast( vec3_t v ) {
	const float ilength = Q_rsqrt( CG_AtmDotProduct( v, v ) );

	v[0] *= ilength;
	v[1] *= ilength;
	v[2] *= ilength;
}

static ID_INLINE qboolean CG_AtmCullPoint( const vec3_t pt ) {
	int i;

	for ( i = 0; i < 4; i++ ) {
		const plane_t *frust = &frustum[i];

		if ( ( CG_AtmDotProduct( pt, frust->normal ) - frust->dist ) < 0 ) {
			return qtrue;
		}
	}

	return qfalse;
}

static ID_INLINE void CG_AtmStreakRight( const vec3_t forward, vec3_t right ) {
	const float *axis1 = cg.refdef.viewaxis[1];
	const float *axis2 = cg.refdef.viewaxis[2];
	const float	 line0 = CG_AtmDotProduct( forward, axis1 );
	const float	 line1 = CG_AtmDotProduct( forward, axis2 );
	float		 len;

	right[0] = axis1[0] * line1 - axis2[0] * line0;
	right[1] = axis1[1] * line1 - axis2[1] * line0;
	right[2] = axis1[2] * line1 - axis2[2] * line0;

	len = sqrtf( CG_AtmDotProduct( right, right ) );
	if ( len ) {
		const float ilength = 1.0f / len;

		right[0] *= ilength;
		right[1] *= ilength;
		right[2] *= ilength;
	}
}

static ID_INLINE void CG_AtmWriteVertex( polyBuffer_t *pPolyBuffer, int index, const vec3_t xyz, float s, float t,
										 byte r, byte g, byte b, byte a ) {
	pPolyBuffer->xyz[index][0] = xyz[0];
	pPolyBuffer->xyz[index][1] = xyz[1];
	pPolyBuffer->xyz[index][2] = xyz[2];

	pPolyBuffer->st[index][0] = s;
	pPolyBuffer->st[index][1] = t;

	pPolyBuffer->color[index][0] = r;
	pPolyBuffer->color[index][1] = g;
	pPolyBuffer->color[index][2] = b;
	pPolyBuffer->color[index][3] = a;
}

static polyBuffer_t *CG_AtmAllocTriangle( int *firstVertex ) {
	polyBuffer_t *pPolyBuffer = cg_atmFx.polyBuffer;

	if ( !pPolyBuffer || pPolyBuffer->numVerts + 3 >= MAX_PB_VERTS ||
		 pPolyBuffer->numIndicies + 3 >= MAX_PB_INDICIES ) {
		pPolyBuffer = CG_PB_FindFreePolyBuffer( cg_atmFx.shader, 3, 3 );
		if ( !pPolyBuffer ) {
			return NULL;
		}
		cg_atmFx.polyBuffer = pPolyBuffer;
	}

	*firstVertex = pPolyBuffer->numVerts;

	pPolyBuffer->indicies[pPolyBuffer->numIndicies]		= pPolyBuffer->numVerts;
	pPolyBuffer->indicies[pPolyBuffer->numIndicies + 1] = pPolyBuffer->numVerts + 1;
	pPolyBuffer->indicies[pPolyBuffer->numIndicies + 2] = pPolyBuffer->numVerts + 2;
	pPolyBuffer->numIndicies += 3;
	pPolyBuffer->numVerts += 3;

	return pPolyBuffer;
}

/*
**	CG_AtmosphericKludge
*/

static qboolean kludgeChecked, kludgeResult;
static qboolean CG_AtmosphericKludge( void ) {
	// Activate rain for specified kludge maps that don't
	// have it specified for them.

	if ( kludgeChecked ) {
		return ( kludgeResult );
	}
	kludgeChecked = qtrue;
	kludgeResult  = qfalse;

	if ( !Q_stricmp( cgs.mapname, "maps/etf_2night3.bsp" ) ) {
		CG_EffectParse( "T=RAIN,D=800 800" );
		return ( kludgeResult = qtrue );
	} else if ( !Q_stricmp( cgs.mapname, "maps/etf_castles.bsp" ) ) {
		CG_EffectParse( "T=SNOW,BV=30 30,GV=60 20,D=800 800" );
		return ( kludgeResult = qtrue );
	}

	/*if( !Q_stricmp( cgs.mapname, "maps/trainyard.bsp" ) )
	{
		//CG_EffectParse( "T=RAIN,B=5 10,C=0.5 2,G=0.5 2,BV=30 100,GV=20 80,W=1 2,D=1000 1000" );
		CG_EffectParse( "T=RAIN,B=5 10,C=0.5,G=0.5 2,BV=50 50,GV=200 200,W=1 2,D=1000" );
		return( kludgeResult = qtrue );
	}*/
	/*	if( !Q_stricmp( cgs.mapname, "maps/mp_railgun.bsp" ) )
		{
			//CG_EffectParse( "T=RAIN,B=5 10,C=0.5 2,G=0.5 2,BV=30 100,GV=20 80,W=1 2,D=1000 1000" );
	//		CG_EffectParse( "T=SNOW,B=5 10,C=0.5,G=0.3 2,BV=50 50,GV=30 80,W=1 2,D=5000" );

			// snow storm, quite horizontally
			//CG_EffectParse( "T=SNOW,B=20 30,C=0.8,G=0.5 8,BV=100 100,GV=70 150,W=3 5,D=5000" );

			// mild snow storm, quite vertically - likely go for this
			//CG_EffectParse( "T=SNOW,B=5 10,C=0.5,G=0.3 2,BV=20 30,GV=25 40,W=3 5,D=5000" );
			CG_EffectParse( "T=SNOW,B=5 10,C=0.5,G=0.3 2,BV=20 30,GV=25 40,W=3 5,D=2000" );

			// cpu-cheap press event effect
			//CG_EffectParse( "T=SNOW,B=5 10,C=0.5,G=0.3 2,BV=20 30,GV=25 40,W=3 5,D=500" );
	//		CG_EffectParse( "T=SNOW,B=5 10,C=0.5,G=0.3 2,BV=20 30,GV=25 40,W=3 5,D=750" );
			return( kludgeResult = qtrue );
		}*/

	/*if( !Q_stricmp( cgs.mapname, "maps/mp_goliath.bsp" ) ) {
		//CG_EffectParse( "T=SNOW,B=5 7,C=0.2,G=0.1 5,BV=15 25,GV=25 40,W=3 5,D=400" );
		CG_EffectParse( "T=SNOW,B=5 7,C=0.2,G=0.1 5,BV=15 25,GV=25 40,W=3 5,H=512,D=2000" );
		return( kludgeResult = qtrue );
	}*/
	/*if( !Q_stricmp( cgs.rawmapname, "sp_bruck_test006" ) ) {
		//T=SNOW,B=5 10,C=0.5,G=0.3 2,BV=20 30,GV=25 40,W=3 5,H=608,D=2000
		CG_EffectParse( "T=SNOW,B=5 10,C=0.5,G=0.3 2,BV=20 30,GV=25 40,W=3 5,H=512,D=2000 4000" );
		//CG_EffectParse( "T=SNOW,B=5 7,C=0.2,G=0.1 5,BV=15 25,GV=25 40,W=3 5,H=512,D=2000" );
		return( kludgeResult = qtrue );
	}*/

	return ( kludgeResult = qfalse );
}

/*
**	Particle generation helpers
*/

static qboolean CG_AtmSpotParticle( cg_atmosphericParticle_t *particle ) {
	float angle, distance;
	float groundHeight, skyHeight;

	angle	 = ETF_random() * 2.0f * M_PI;
	distance = 20.0f + MAX_ATMOSPHERIC_DISTANCE * ETF_random();

	particle->pos[0] = cg.refdef.vieworg[0] + sinf( angle ) * distance;
	particle->pos[1] = cg.refdef.vieworg[1] + cosf( angle ) * distance;

	// ydnar: choose a spawn point randomly between sky and ground
	skyHeight = BG_GetSkyHeightAtPoint( particle->pos );
	if ( skyHeight == MAX_ATMOSPHERIC_HEIGHT ) {
		return qfalse;
	}
	groundHeight = BG_GetSkyGroundHeightAtPoint( particle->pos );
	if ( groundHeight >= skyHeight ) {
		return qfalse;
	}
	particle->pos[2] = groundHeight + ETF_random() * ( skyHeight - groundHeight );

	// make sure it doesn't fall from too far cause it then will go over our heads ('lower the ceiling')
	if ( cg_atmFx.baseHeightOffset > 0 ) {
		if ( particle->pos[2] - cg.refdef.vieworg[2] > cg_atmFx.baseHeightOffset ) {
			particle->pos[2] = cg.refdef.vieworg[2] + cg_atmFx.baseHeightOffset;

			if ( particle->pos[2] < groundHeight ) {
				return qfalse;
			}
		}
	}

	particle->groundHeight = groundHeight;
	return qtrue;
}

/*
**	Raindrop management functions
*/

static qboolean CG_RainParticleGenerate( cg_atmosphericParticle_t *particle, const vec3_t currvec, float currweight,
										 float maxActiveDrops ) {
	// ydnar: rain goes in bursts
	if ( cg_atmFx.oldDropsActive > maxActiveDrops ) {
		return qfalse;
	}

	if ( !CG_AtmSpotParticle( particle ) ) {
		return qfalse;
	}

	particle->active = qtrue;

	particle->colour[0] = ( byte )( 0.6 + 0.2 * ETF_random() * 0xFF );
	particle->colour[1] = ( byte )( 0.6 + 0.2 * ETF_random() * 0xFF );
	particle->colour[2] = ( byte )( 0.6 + 0.2 * ETF_random() * 0xFF );

	particle->delta[0]			 = currvec[0];
	particle->delta[1]			 = currvec[1];
	particle->delta[2]			 = currvec[2] + ETF_crandom() * 100.0f;
	particle->deltaNormalized[0] = particle->delta[0];
	particle->deltaNormalized[1] = particle->delta[1];
	particle->deltaNormalized[2] = particle->delta[2];
	CG_AtmNormalizeFast( particle->deltaNormalized );

	particle->height = ATMOSPHERIC_RAIN_HEIGHT + ETF_crandom() * 100.0f;
	particle->weight = currweight;

	return qtrue;
}

static qboolean CG_RainParticleCheckVisible( cg_atmosphericParticle_t *particle, float moved ) {
	// Check the raindrop is visible and still going.

	float dx, dy, groundHeight;

	if ( !particle->active ) {
		return qfalse;
	}

	CG_AtmVectorMA( particle->pos, moved, particle->delta, particle->pos );

	dx = particle->pos[0] - cg.refdef.vieworg[0];
	dy = particle->pos[1] - cg.refdef.vieworg[1];
	if ( ( dx * dx + dy * dy ) > MAX_ATMOSPHERIC_DISTANCE_SQ ) {
		// ydnar: just nuke this particle, let it respawn
		particle->active = qfalse;
		return qfalse;
	}

	groundHeight		   = BG_GetSkyGroundHeightAtPoint( particle->pos );
	particle->groundHeight = groundHeight;
	if ( particle->pos[2] + particle->height < groundHeight ) {
		particle->active = qfalse;
		return qfalse;
	}

	return qtrue;
}

static void CG_RainParticleRender( cg_atmosphericParticle_t *particle ) {
	// Draw a raindrop

	vec3_t		  start, finish, forward, right;
	vec3_t		  v1, v2;
	int			  firstVertex;
	float		  len, dist;
	float		  dx, dy, dz;
	polyBuffer_t *pPolyBuffer;

	if ( !particle->active ) {
		return;
	}

	if ( CG_AtmCullPoint( particle->pos ) ) {
		return;
	}

	start[0] = particle->pos[0];
	start[1] = particle->pos[1];
	start[2] = particle->pos[2];

	dx	 = particle->pos[0] - cg.refdef.vieworg[0];
	dy	 = particle->pos[1] - cg.refdef.vieworg[1];
	dz	 = particle->pos[2] - cg.refdef.vieworg[2];
	dist = dx * dx + dy * dy + dz * dz;

	// Make sure it doesn't clip through surfaces
	len = particle->height;
	if ( start[2] <= particle->groundHeight ) {
		// Stop rain going through surfaces.
		len = particle->height - particle->groundHeight + start[2];
		CG_AtmVectorMA( start, len - particle->height, particle->deltaNormalized, start );
	}

	if ( len <= 0 ) {
		return;
	}

	// fade nearby rain particles
	if ( dist < Square( 128.f ) ) {
		dist = .25f + .75f * ( dist / Square( 128.f ) );
	} else {
		dist = 1.0f;
	}

	forward[0] = particle->deltaNormalized[0];
	forward[1] = particle->deltaNormalized[1];
	forward[2] = particle->deltaNormalized[2];
	CG_AtmVectorMA( start, -len, forward, finish );

	CG_AtmStreakRight( forward, right );

	CG_AtmVectorMA( start, -particle->weight, right, v1 );
	CG_AtmVectorMA( start, particle->weight, right, v2 );

	pPolyBuffer = CG_AtmAllocTriangle( &firstVertex );
	if ( !pPolyBuffer ) {
		return;
	}

	CG_AtmWriteVertex( pPolyBuffer, firstVertex, finish, 0.5f, 0.0f, particle->colour[0], particle->colour[1],
					   particle->colour[2], ( byte )( 100.0f * dist ) );
	CG_AtmWriteVertex( pPolyBuffer, firstVertex + 1, v1, 0.0f, 1.0f, particle->colour[0], particle->colour[1],
					   particle->colour[2], ( byte )( 200.0f * dist ) );
	CG_AtmWriteVertex( pPolyBuffer, firstVertex + 2, v2, 1.0f, 1.0f, particle->colour[0], particle->colour[1],
					   particle->colour[2], ( byte )( 200.0f * dist ) );
}

/*
**	Snow management functions
*/

static qboolean CG_SnowParticleGenerate( cg_atmosphericParticle_t *particle, const vec3_t currvec ) {
	if ( !CG_AtmSpotParticle( particle ) ) {
		return qfalse;
	}

	particle->active = qtrue;

	particle->delta[0]			 = currvec[0];
	particle->delta[1]			 = currvec[1];
	particle->delta[2]			 = currvec[2] + ETF_crandom() * 25.0f;
	particle->deltaNormalized[0] = particle->delta[0];
	particle->deltaNormalized[1] = particle->delta[1];
	particle->deltaNormalized[2] = particle->delta[2];
	CG_AtmNormalizeFast( particle->deltaNormalized );

	particle->height = ATMOSPHERIC_SNOW_HEIGHT + ETF_random() * 2.0f;
	particle->weight = particle->height * 0.5f;

	return qtrue;
}

static qboolean CG_SnowParticleCheckVisible( cg_atmosphericParticle_t *particle, float moved ) {
	// Check the snowflake is visible and still going.

	float dx, dy;

	if ( !particle->active ) {
		return qfalse;
	}

	CG_AtmVectorMA( particle->pos, moved, particle->delta, particle->pos );

	dx = particle->pos[0] - cg.refdef.vieworg[0];
	dy = particle->pos[1] - cg.refdef.vieworg[1];
	if ( ( dx * dx + dy * dy ) > MAX_ATMOSPHERIC_DISTANCE_SQ ) {
		// ydnar: just nuke this particle, let it respawn
		particle->active = qfalse;
		return qfalse;
	}

	if ( particle->pos[2] < BG_GetSkyGroundHeightAtPoint( particle->pos ) ) {
		particle->active = qfalse;
		return qfalse;
	}

	return qtrue;
}

static void CG_SnowParticleRender( cg_atmosphericParticle_t *particle ) {
	// Draw a snowflake

	vec3_t		  start, finish, forward, right;
	vec3_t		  v1, v2;
	int			  firstVertex;
	float		  len, sinTumbling, cosTumbling, particleWidth, dist;
	float		  dx, dy, dz, groundHeight, tumbleScale;
	polyBuffer_t *pPolyBuffer;

	if ( !particle->active ) {
		return;
	}

	if ( CG_AtmCullPoint( particle->pos ) ) {
		return;
	}

	start[0] = particle->pos[0];
	start[1] = particle->pos[1];
	start[2] = particle->pos[2];

	sinTumbling = sinf( particle->pos[2] * 0.03125f * ( 0.5f * particle->weight ) );
	cosTumbling = cosf( ( particle->pos[2] + particle->pos[1] ) * 0.03125f * ( 0.5f * particle->weight ) );
	tumbleScale = 24.0f * ( 1.0f - particle->deltaNormalized[2] );
	start[0] += tumbleScale * sinTumbling;
	start[1] += tumbleScale * cosTumbling;

	// Make sure it doesn't clip through surfaces
	groundHeight = BG_GetSkyGroundHeightAtPoint( start );
	len			 = particle->height;
	if ( start[2] <= groundHeight ) {
		// Stop snow going through surfaces.
		len = particle->height - groundHeight + start[2];
		CG_AtmVectorMA( start, len - particle->height, particle->deltaNormalized, start );
	}

	if ( len <= 0 ) {
		return;
	}

	dx	 = particle->pos[0] - cg.refdef.vieworg[0];
	dy	 = particle->pos[1] - cg.refdef.vieworg[1];
	dz	 = particle->pos[2] - cg.refdef.vieworg[2];
	dist = dx * dx + dy * dy + dz * dz;

	// dist becomes scale
	if ( dist > Square( 500.f ) ) {
		dist = 1.f + ( ( dist - Square( 500.f ) ) * ( 10.f / Square( 2000.f ) ) );
	} else {
		dist = 1.f;
	}

	len *= dist;

	forward[0] = particle->deltaNormalized[0];
	forward[1] = particle->deltaNormalized[1];
	forward[2] = particle->deltaNormalized[2];
	CG_AtmVectorMA( start, -len, forward, finish );

	CG_AtmStreakRight( forward, right );

	particleWidth = dist * particle->weight;

	CG_AtmVectorMA( finish, -particleWidth, right, finish );
	CG_AtmVectorMA( start, -particleWidth, right, v1 );
	CG_AtmVectorMA( start, particleWidth, right, v2 );

	pPolyBuffer = CG_AtmAllocTriangle( &firstVertex );
	if ( !pPolyBuffer ) {
		return;
	}

	CG_AtmWriteVertex( pPolyBuffer, firstVertex, finish, 0.0f, 0.0f, 255, 255, 255, 255 );
	CG_AtmWriteVertex( pPolyBuffer, firstVertex + 1, v1, 0.0f, 1.0f, 255, 255, 255, 255 );
	CG_AtmWriteVertex( pPolyBuffer, firstVertex + 2, v2, 1.0f, 1.0f, 255, 255, 255, 255 );
}

/*
**	Set up gust parameters.
*/

static int CG_EffectRandOffset( int count ) {
	int offset;

	if ( count <= 0 ) {
		return 0;
	}

	offset = ( int )( ETF_random() * count );
	return offset < count ? offset : count - 1;
}

static void CG_EffectGust( void ) {
	// Generate random values for the next gust

	cg_atmFx.baseEndTime =
		cg.time + cg_atmFx.baseMinTime + CG_EffectRandOffset( cg_atmFx.baseMaxTime - cg_atmFx.baseMinTime );
	cg_atmFx.gustStartTime = cg_atmFx.baseEndTime + cg_atmFx.changeMinTime +
							 CG_EffectRandOffset( cg_atmFx.changeMaxTime - cg_atmFx.changeMinTime );
	cg_atmFx.gustEndTime   = cg_atmFx.gustStartTime + cg_atmFx.gustMinTime +
							 CG_EffectRandOffset( cg_atmFx.gustMaxTime - cg_atmFx.gustMinTime );
	cg_atmFx.baseStartTime = cg_atmFx.gustEndTime + cg_atmFx.changeMinTime +
							 CG_EffectRandOffset( cg_atmFx.changeMaxTime - cg_atmFx.changeMinTime );
}

static qboolean CG_EffectGustCurrent( vec3_t curr, float *weight ) {
	// Calculate direction for new drops.

	vec3_t temp;
	float  frac;

	if ( cg.time < cg_atmFx.baseEndTime ) {
		curr[0] = cg_atmFx.baseVec[0];
		curr[1] = cg_atmFx.baseVec[1];
		curr[2] = cg_atmFx.baseVec[2];
		*weight = cg_atmFx.baseWeight;
	} else {
		temp[0] = cg_atmFx.gustVec[0] - cg_atmFx.baseVec[0];
		temp[1] = cg_atmFx.gustVec[1] - cg_atmFx.baseVec[1];
		temp[2] = cg_atmFx.gustVec[2] - cg_atmFx.baseVec[2];

		if ( cg.time < cg_atmFx.gustStartTime ) {
			int span = cg_atmFx.gustStartTime - cg_atmFx.baseEndTime;

			frac = span > 0 ? ( float )( cg.time - cg_atmFx.baseEndTime ) / ( float )span : 1.0f;
			CG_AtmVectorMA( cg_atmFx.baseVec, frac, temp, curr );
			*weight = cg_atmFx.baseWeight + ( cg_atmFx.gustWeight - cg_atmFx.baseWeight ) * frac;
		} else if ( cg.time < cg_atmFx.gustEndTime ) {
			curr[0] = cg_atmFx.gustVec[0];
			curr[1] = cg_atmFx.gustVec[1];
			curr[2] = cg_atmFx.gustVec[2];
			*weight = cg_atmFx.gustWeight;
		} else {
			int span;

			if ( cg.time >= cg_atmFx.baseStartTime ) {
				return qtrue;
			}

			span = cg_atmFx.baseStartTime - cg_atmFx.gustEndTime;
			frac = span > 0 ? 1.0f - ( float )( cg.time - cg_atmFx.gustEndTime ) / ( float )span : 0.0f;
			CG_AtmVectorMA( cg_atmFx.baseVec, frac, temp, curr );
			*weight = cg_atmFx.baseWeight + ( cg_atmFx.gustWeight - cg_atmFx.baseWeight ) * frac;
		}
	}
	return qfalse;
}

static void CG_EP_ParseFloats( const char *floatstr, float *f1, float *f2 ) {
	// Parse the float or floats

	const char *middleptr = strchr( floatstr, ' ' );

	if ( middleptr ) {
		*f1 = Q_atof( floatstr );
		*f2 = Q_atof( middleptr + 1 );
	} else {
		*f1 = *f2 = Q_atof( floatstr );
	}
}

void CG_EffectParse( const char *effectstr ) {
	// Split the string into it's component parts.

	float		bmin, bmax, cmin, cmax, gmin, gmax, bdrop, gdrop /*, wsplash, lsplash*/;
	int			count, bheight;
	char	   *startptr, *eqptr, *endptr;
	char		workbuff[128];
	atmFXType_t atmFXType = ATM_NONE;

	if ( CG_AtmosphericKludge() ) {
		return;
	}

	// Set up some default values
	cg_atmFx.baseVec[0] = cg_atmFx.baseVec[1] = 0;
	cg_atmFx.gustVec[0] = cg_atmFx.gustVec[1] = 100;
	bmin									  = 5;
	bmax									  = 10;
	cmin									  = 1;
	cmax									  = 1;
	gmin									  = 0;
	gmax									  = 2;
	bdrop = gdrop		= 300;
	cg_atmFx.baseWeight = 0.7f;
	cg_atmFx.gustWeight = 1.5f;
	bheight				= 0;

	// Parse the parameter string
	Q_strncpyz( workbuff, effectstr, sizeof( workbuff ) );
	for ( startptr = workbuff; *startptr; ) {
		for ( eqptr = startptr; *eqptr && *eqptr != '=' && *eqptr != ','; eqptr++ )
			;
		if ( !*eqptr ) {
			break; // No more string
		}
		if ( *eqptr == ',' ) {
			startptr = eqptr + 1; // Bad argument, continue
			continue;
		}
		*eqptr++ = '\0';
		for ( endptr = eqptr; *endptr && *endptr != ','; endptr++ )
			;
		if ( *endptr ) {
			*endptr++ = '\0';
		}

		if ( atmFXType == ATM_NONE ) {
			if ( Q_stricmp( startptr, "T" ) ) {
				cg_atmFx.numDrops = 0;
				CG_Printf( BOX_PRINT_MODE_CHAT, "Atmospheric effect must start with a type.\n" );
				return;
			}
			if ( !Q_stricmp( eqptr, "RAIN" ) ) {
				atmFXType			= ATM_RAIN;
				cg_atmFx.baseVec[2] = cg_atmFx.gustVec[2] = -ATMOSPHERIC_RAIN_SPEED;
			} else if ( !Q_stricmp( eqptr, "SNOW" ) ) {
				atmFXType			= ATM_SNOW;
				cg_atmFx.baseVec[2] = cg_atmFx.gustVec[2] = -ATMOSPHERIC_SNOW_SPEED;
			} else {
				cg_atmFx.numDrops = 0;
				CG_Printf( BOX_PRINT_MODE_CHAT, "Only effect type 'rain' and 'snow' are supported.\n" );
				return;
			}
		} else {
			if ( !Q_stricmp( startptr, "B" ) ) {
				CG_EP_ParseFloats( eqptr, &bmin, &bmax );
			} else if ( !Q_stricmp( startptr, "C" ) ) {
				CG_EP_ParseFloats( eqptr, &cmin, &cmax );
			} else if ( !Q_stricmp( startptr, "G" ) ) {
				CG_EP_ParseFloats( eqptr, &gmin, &gmax );
			} else if ( !Q_stricmp( startptr, "BV" ) ) {
				CG_EP_ParseFloats( eqptr, &cg_atmFx.baseVec[0], &cg_atmFx.baseVec[1] );
			} else if ( !Q_stricmp( startptr, "GV" ) ) {
				CG_EP_ParseFloats( eqptr, &cg_atmFx.gustVec[0], &cg_atmFx.gustVec[1] );
			} else if ( !Q_stricmp( startptr, "W" ) ) {
				CG_EP_ParseFloats( eqptr, &cg_atmFx.baseWeight, &cg_atmFx.gustWeight );
			} else if ( !Q_stricmp( startptr, "D" ) ) {
				CG_EP_ParseFloats( eqptr, &bdrop, &gdrop );
			} else if ( !Q_stricmp( startptr, "H" ) ) {
				bheight = Q_atoi( eqptr );
			} else {
				Com_Printf( "Unknown effect key '%s'.\n", startptr );
			}
		}
		startptr = endptr;
	}

	if ( atmFXType == ATM_NONE || !BG_LoadTraceMap( cgs.rawmapname, cg.mapcoordsMins, cg.mapcoordsMaxs ) ) {
		// No effects
		cg_atmFx.numDrops = -1;
		cg_atmFx.type	  = ATM_NONE;
		return;
	}

	cg_atmFx.baseHeightOffset = bheight;
	if ( cg_atmFx.baseHeightOffset < 0 ) {
		cg_atmFx.baseHeightOffset = 0;
	}
	cg_atmFx.baseMinTime   = 1000 * bmin;
	cg_atmFx.baseMaxTime   = 1000 * bmax;
	cg_atmFx.changeMinTime = 1000 * cmin;
	cg_atmFx.changeMaxTime = 1000 * cmax;
	cg_atmFx.gustMinTime   = 1000 * gmin;
	cg_atmFx.gustMaxTime   = 1000 * gmax;

	{
		int baseDrops = ( int )bdrop;
		int gustDrops = ( int )gdrop;

		cg_atmFx.numDrops = ( baseDrops > gustDrops ) ? baseDrops : gustDrops;
		if ( cg_atmFx.numDrops > MAX_ATMOSPHERIC_PARTICLES ) {
			cg_atmFx.numDrops = MAX_ATMOSPHERIC_PARTICLES;
		}
	}

	// Load graphics
	cg_atmFx.type	= atmFXType;
	cg_atmFx.shader = 0;
	if ( atmFXType == ATM_RAIN ) {
		cg_atmFx.shader = trap_R_RegisterShader( "gfx/misc/raindrop" );
	} else if ( atmFXType == ATM_SNOW ) {
		cg_atmFx.shader = trap_R_RegisterShader( "gfx/misc/snow" );
	}

	if ( !cg_atmFx.shader ) {
		cg_atmFx.numDrops = 0;
		return;
	}

	// Reset the particle pool so a new effect does not reuse stale particles
	cg_atmFx.lastRainTime = cg.time;
	cg_atmFx.polyBuffer	  = NULL;
	cg_atmFx.dropsActive = cg_atmFx.oldDropsActive = 0;
	for ( count = 0; count < cg_atmFx.numDrops; count++ ) {
		cg_atmFx.particles[count].active = qfalse;
	}

	CG_EffectGust();
}

/*
** Main render loop
*/

void CG_AddAtmosphericEffects( void ) {
	// Add atmospheric effects (e.g. rain, snow etc.) to view

	int						  curr, max;
	cg_atmosphericParticle_t *particle;
	vec3_t					  currvec;
	float					  currweight;
	float					  moved, maxActiveDrops;

	if ( cg_atmFx.numDrops <= 0 || !cg_atmFx.shader || cg_atmosphericEffects.value <= 0 ) {
		cg_atmFx.lastRainTime = cg.time;
		return;
	}

	max = cg_atmosphericEffects.value < 1 ? ( int )( cg_atmosphericEffects.value * cg_atmFx.numDrops )
										  : cg_atmFx.numDrops;
	if ( max <= 0 ) {
		cg_atmFx.lastRainTime = cg.time;
		return;
	}

	if ( CG_EffectGustCurrent( currvec, &currweight ) ) {
		CG_EffectGust(); // Recalculate gust parameters
	}

	// ydnar: allow parametric management of drop count for swelling/waning precip
	cg_atmFx.oldDropsActive = cg_atmFx.dropsActive;
	cg_atmFx.dropsActive	= 0;
	cg_atmFx.polyBuffer		= NULL;

	moved = ( cg.time - cg_atmFx.lastRainTime ) * 0.001f;

	if ( cg_atmFx.type == ATM_RAIN ) {
		// every 10 seconds allow max raindrops
		maxActiveDrops = 0.50f * cg_atmFx.numDrops + 0.001f * cg_atmFx.numDrops * ( 10000 - ( cg.time % 10000 ) );
	} else {
		maxActiveDrops = 0.0f;
	}

	for ( curr = 0; curr < max; curr++ ) {
		particle = &cg_atmFx.particles[curr];

		if ( cg_atmFx.type == ATM_RAIN ) {
			if ( particle->active ) {
				CG_RainParticleCheckVisible( particle, moved );
			}
			if ( !particle->active ) {
				if ( !CG_RainParticleGenerate( particle, currvec, currweight, maxActiveDrops ) ) {
					continue;
				}
			}
			CG_RainParticleRender( particle );
		} else {
			if ( particle->active ) {
				CG_SnowParticleCheckVisible( particle, moved );
			}
			if ( !particle->active ) {
				if ( !CG_SnowParticleGenerate( particle, currvec ) ) {
					continue;
				}
			}
			CG_SnowParticleRender( particle );
		}

		cg_atmFx.dropsActive++;
	}

	cg_atmFx.lastRainTime = cg.time;
}

#ifdef API_ET
// Keeger copied from cg_view.c in ETMain

/*
**  Frustum code
*/

//
//	CG_SetupFrustum
//
void CG_SetupFrustum( void ) {
	int	  i;
	float xs, xc;
	float ang;

	ang = cg.refdef.fov_x / 180 * M_PI * 0.5f;
	xs	= sinf( ang );
	xc	= cosf( ang );

	for ( i = 0; i < 3; i++ ) {
		frustum[0].normal[i] = cg.refdef.viewaxis[0][i] * xs + cg.refdef.viewaxis[1][i] * xc;
		frustum[1].normal[i] = cg.refdef.viewaxis[0][i] * xs - cg.refdef.viewaxis[1][i] * xc;
	}

	ang = cg.refdef.fov_y / 180 * M_PI * 0.5f;
	xs	= sinf( ang );
	xc	= cosf( ang );

	for ( i = 0; i < 3; i++ ) {
		frustum[2].normal[i] = cg.refdef.viewaxis[0][i] * xs + cg.refdef.viewaxis[2][i] * xc;
		frustum[3].normal[i] = cg.refdef.viewaxis[0][i] * xs - cg.refdef.viewaxis[2][i] * xc;
	}

	for ( i = 0; i < 4; i++ ) {
		frustum[i].dist = CG_AtmDotProduct( cg.refdef.vieworg, frustum[i].normal );
	}
}

//
//	CG_CullPoint - returns true if culled
//
qboolean CG_CullPoint( const vec3_t pt ) { return CG_AtmCullPoint( pt ); }

qboolean CG_CullPointAndRadius( const vec3_t pt, vec_t radius ) {
	int i;

	// check against frustum planes
	for ( i = 0; i < 4; i++ ) {
		const plane_t *frust = &frustum[i];

		if ( ( CG_AtmDotProduct( pt, frust->normal ) - frust->dist ) < -radius ) {
			return ( qtrue );
		}
	}

	return ( qfalse );
}
#endif
