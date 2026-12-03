/*
===========================================================================
Copyright (C) 2026, OpenJK contributors

This file is part of the OpenJK source code.

OpenJK is free software; you can redistribute it and/or modify it
under the terms of the GNU General Public License version 2 as
published by the Free Software Foundation.

This program is distributed in the hope that it will be useful,
but WITHOUT ANY WARRANTY; without even the implied warranty of
MERCHANTABILITY or FITNESS FOR A PARTICULAR PURPOSE.  See the
GNU General Public License for more details.

You should have received a copy of the GNU General Public License
along with this program; if not, see <http://www.gnu.org/licenses/>.
===========================================================================
*/

// cl_holomap.h -- the Holo Table's map picture (cl_holomap.cpp)

#pragma once

#include "qcommon/q_shared.h"

typedef struct {
	qhandle_t	picture;		// 0 none yet
	int			slice;			// the height it's cut at
	float		originX, originY;	// the picture's top left corner on the map (x, y: y is the map's largest)
	float		span;			// its side, in map units (square)
	float		minZ, maxZ;		// the map's lowest and highest
	qboolean	charting;		// a picture for the slice asked is still being made
	float		progress;		// how far, 0..1
} holoMapView_t;

// the picture of a map (as "mp/ffa3") cut at about that height: qfalse when the map can't be read
// frame: a part of it a table's owner framed (its top left x and y, its side), charted at full sharpness; NULL the whole
qboolean	CL_HoloMap_Want( const char *map, float sliceZ, const float *frame, holoMapView_t *out );
// the same, this game's own charts only (the minimap): nothing offered to C1B3R or asked of it
qboolean	CL_HoloMap_WantLocal( const char *map, float sliceZ, holoMapView_t *out );
void		CL_HoloMap_Frame( void );		// some of the charting
void		CL_HoloMap_Init( void );
void		CL_HoloMap_Shutdown( void );
int			CL_HoloMap_List( char names[][MAX_QPATH], int max );	// the installed maps
