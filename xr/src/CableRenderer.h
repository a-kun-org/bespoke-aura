// Patch cables in 3D: each cable is a cubic bezier between its two ends on the wall that bulges towards the user and
// hangs down, drawn as a ribbon that faces the eye, with a round plug at each end. Added to the Overlay's triangles.
#pragma once

#include <vector>

#include "Overlay.h"
#include "Wall.h"
#include "XRSeams.h"

namespace xr
{
   class CableRenderer
   {
   public:
      //cables in canvas coordinates (from the engine), eye: where the ribbons turn to
      void Build(Overlay& overlay, const std::vector<BespokeXR::CableInfo>& cables, const Wall& wall, const Vec3& eye) const;
   };
}
