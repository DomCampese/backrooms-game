#pragma once
// Bounced light: the light the tubes put on the floor and walls, reflected
// back into the room. Real rooms are lit mostly by it: it is why a lit room's
// ceiling is bright, why light spills round a doorway into the next room, and
// why a room whose tubes are dead is dark. The game used to stand a flat
// ambient in for it, the same everywhere, and every room looked flat.
//
// buildBounce works it out on the CPU over the occupancy grid's cells round
// the player, each time the grid is rebuilt: the direct light on each cell's
// floor from the fittings it can see (the same 2D wall march the shader's
// shadows use), reflected by the level's surfaces, then spread cell to cell
// through open edges only, so it leaks through doorways and stops at walls.
// The world shader samples the result (texture3, uBounce) in place of most of
// the flat ambient; lightAtCPU samples the same numbers for sprites.
#include "../core/vec.h"
#include "levels.h"

struct World;

// BOUNCE_ALBEDO, BOUNCE_AMB_KEEP and BOUNCE_RANGE are in levels.h, where
// lightAtCPU reads them.

// Fill `out` (n * n * 4 bytes, row k = cell originK + k) for the current
// storey. `occ` is the occupancy snapshot World::buildOccupancy just wrote for
// the same origin and size.
void buildBounce(World &w, const unsigned char *occ, int n, int originI, int originK, unsigned char *out);
