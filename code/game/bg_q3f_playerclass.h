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
**	q3f_playerclass.h
**
**	Definitions for player classes
**
*/

#ifndef __BG_Q3F_PLAYERCLASS_H__
#define __BG_Q3F_PLAYERCLASS_H__

#include "../api/et/q_shared.h"

// FALCON: START : Q3F Armour modifiers
#define Q3F_ARMOUR_NONE 0
// #define Q3F_ARMOUR_GREEN	30	ETF 1.0
#define Q3F_ARMOUR_GREEN  40
#define Q3F_ARMOUR_YELLOW 60
#define Q3F_ARMOUR_RED	  80
// FALCON: END

#define Q3F_NUM_WEAPONSLOTS	   10
#define Q3F_NUM_WEAPONMAPSLOTS 4
typedef struct bg_q3f_playerclass_s {
	// Text fields - title, description, 'command' (i.e. "become this class") strings.
	const char *title, *description, *commandstring;
	const char *sound[2], *commandsynonyms;

	// Class maximums
	int maxhealth, maxspeed, maxarmour;

	// Weapons
	int weaponslot[Q3F_NUM_WEAPONSLOTS];

	int defweapon;
	// Grenades
	int gren1type, gren2type;
	int gren1init, gren2init;
	int gren1max, gren2max;

	// Max Ammo
	int maxammo_shells, maxammo_nails, maxammo_rockets, maxammo_cells, maxammo_medikit, maxammo_charge;

	// Initial Ammo
	int initammo_shells, initammo_nails, initammo_rockets, initammo_cells, initammo_medikit,
		initammo_charge; // RR2DO2: ugh... LCC

	// Initial armour quantity
	int initarmour;

	// Initial/maximum armour type and class
	int maxarmourtype, initarmourtype, maxarmourclass, initarmourclass;

	// Mass (for knockback)
	int mass;

	// Agent 'masquerade' weapons, for trang/ssg/nailgun
	// int agentweap1, agentweap2, agentweap3;

	// Weapon remap table used by agent disguises
	int weaponmap[Q3F_NUM_WEAPONMAPSLOTS];

	vec3_t mins;
	vec3_t maxs;

} bg_q3f_playerclass_t;

enum {
	Q3F_CLASS_NULL = 0, // This is a dummy ID (so we know if they have no class)

	Q3F_CLASS_RECON, // Our list of classes
	Q3F_CLASS_SNIPER,
	Q3F_CLASS_SOLDIER,
	Q3F_CLASS_GRENADIER,
	Q3F_CLASS_PARAMEDIC,
	Q3F_CLASS_MINIGUNNER,
	Q3F_CLASS_FLAMETROOPER,
	Q3F_CLASS_AGENT,
	Q3F_CLASS_ENGINEER,
	Q3F_CLASS_CIVILIAN,

	Q3F_CLASS_MAX // A placeholder for the number of classes
};

extern bg_q3f_playerclass_t *bg_q3f_classlist[]; // Array of pointers to class structures

bg_q3f_playerclass_t *BG_Q3F_GetClass( const playerState_t *ps ); // Get a pointer to a class structure
int					  BG_Q3F_GetClassNum( const char *classname );
int BG_Q3F_GetWeaponSlotFromWeaponNum( const playerState_t *ps, int num );				   // Reverse Weaponslot lookup
int BG_Q3F_GetRemappedWeaponFromWeaponNum( int classNum, int otherClassNum, int weapNum ); // Weapon map lookup

/*
 * Agent disguise/invisibility state.
 *
 * The old ET_Q3F_AGENTDATA entity has been replaced by state stored directly
 * on the player.  Remote clients receive the full state through the player
 * entity; the owning client receives a compact form through playerState_t
 * fields that ETF does not otherwise use.
 *
 * entityState_t mapping:
 *   eFlags                                Q3F_AGENT_* visual phase bits
 *   nextWeapon                            disguised class
 *   teamNum                               disguised team
 *   effect1Time                           disguise start time
 *   effect2Time                           disguise morph end time
 *   effect3Time                           invisibility start time
 *   dmgFlags (Q3F_AGENT_DMG_*)            previous class/team + disguising type
 *
 * playerState_t compact mapping (the owner's copy):
 *   eFlags                                Q3F_AGENT_* visual phase bits
 *   nextWeapon                            class (low nibble) + previous class
 *   teamNum                               team (bits 0-2), previous team (bits
 *                                         3-5), disguising_t (bits 6-7)
 *   classWeaponTime                       disguise remaining ms (low 16) +
 *                                         invisibility remaining ms (high 16)
 *
 * Absolute level.time does not fit in the 8-bit fields.  The 32-bit
 * classWeaponTime field is unused by ETF and is transmitted by ET, ETe, and
 * ET:Legacy, so it carries exact millisecond countdowns.
 */
typedef struct bg_q3f_agentstate_s {
	int mode;			// Q3F_AGENT_DISGUISE/DISGUISEEND/INVIS/INVISEND
	int classNum;		// Class being disguised as
	int teamNum;		// Team being disguised as
	int startTime;		// Disguise start (ms)
	int morphEndTime;	// Disguise morph end (ms)
	int invisStartTime; // Invisibility start (ms)
	int previousClass;	// Previous disguise class (disguise-to-disguise)
	int previousTeam;	// Previous disguise team (disguise-to-disguise)
	int disguising;		// disguising_t of the current morph
} bg_q3f_agentstate_t;

int		 BG_Q3F_AgentModeFromFlags( int flags );
int		 BG_Q3F_AgentFlagsFromMode( int mode );
void	 BG_Q3F_ReadAgentStateEntity( const entityState_t *es, bg_q3f_agentstate_t *state );
void	 BG_Q3F_WriteAgentStateEntity( entityState_t *es, const bg_q3f_agentstate_t *state );
void	 BG_Q3F_PackAgentStatePlayer( playerState_t *ps, const bg_q3f_agentstate_t *state, int now );
qboolean BG_Q3F_UnpackAgentStatePlayer( const playerState_t *ps, int now, bg_q3f_agentstate_t *state );
void	 BG_Q3F_ClearAgentState( playerState_t *ps, entityState_t *es );

#endif // __BG_Q3F_PLAYERCLASS_H
