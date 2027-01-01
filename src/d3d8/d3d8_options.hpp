// Adapted for Mullion from DXVK e4fd172b, src/d3d8. See docs/licenses/dxvk.txt.
#pragma once

#include "d3d8_include.hpp"
#include "../util/config/config.hpp"

#include <vector>
#include <utility>

namespace mullion {

  struct D3D8Options {

    void parseVsDecl(const std::string& decl);

    D3D8Options(const Config& config);

    /// Override application vertex shader declarations.
    std::vector<std::pair<D3DVSDE_REGISTER, D3DVSDT_TYPE>> forceVsDecl;

    /// Place all P8 textures in D3DPOOL_SCRATCH.
    bool placeP8InScratch;

    /// Ignore D3DLOCK_DISCARD on everything except D3DUSAGE_DYNAMIC + D3DUSAGE_WRITEONLY buffers,
    /// and mark all D3DUSAGE_WRITEONLY buffers in D3DPOOL_DEFAULT as D3DUSAGE_DYNAMIC.
    bool forceLegacyBuffers;

    /// Force D3DTTFF_PROJECTED for the necessary stages when a depth texture is bound to slot 0.
    bool shadowPerspectiveDivide;

    /// Keep track of live texture objects and validate them during SetTexture calls.
    bool textureUAFGuard;

  };

}
