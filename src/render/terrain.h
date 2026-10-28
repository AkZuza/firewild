#pragma once

#include "render/mesh.h"
#include "sim/grid.h"

namespace fw {

// Build a solid ground mesh from the grid's heightfield: one vertex per cell,
// coloured by elevation and slope (lakebed / sand / grass / rock), with smooth
// normals from height differences. Matches the tree offset mapping exactly so
// trees sit on the ground.
MeshData make_terrain(const Grid& g, float spacing);

// A single flat quad at the water level spanning the whole field, drawn
// translucent so the lakebed shows through. Colour carries alpha in .foliage
// unused; the water tint/alpha is applied by the shader via a uniform.
MeshData make_water(const Grid& g, float spacing);

} // namespace fw
