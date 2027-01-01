// Adapted for Mullion from DXVK e4fd172b, src/d3d8. See docs/licenses/dxvk.txt.
#pragma once

#include "d3d8_include.hpp"
#include "d3d8_options.hpp"

namespace mullion {

  struct D3D9VertexShaderCode {
    d3d9::D3DVERTEXELEMENT9 declaration[MAXD3DDECLLENGTH + 1];
    std::vector<DWORD> function;
  };

  struct D3D8VertexShaderInfo {
    Com<d3d9::IDirect3DVertexDeclaration9>  pVertexDecl;
    Com<d3d9::IDirect3DVertexShader9>       pVertexShader;
    std::vector<DWORD>                      declaration;
    std::vector<DWORD>                      function;
  };

  struct D3D8PixelShaderInfo {
    Com<d3d9::IDirect3DPixelShader9> pPixelShader;
    DWORD version;
  };

  HRESULT TranslatePixelShader10(const DWORD* function, std::vector<DWORD>& tokens);

  bool ValidateVertexFunction(const DWORD* function, const DWORD* declaration, const D3DCAPS8* caps);

  HRESULT TranslateVertexShader8(
    const DWORD*          pDeclaration,
    const DWORD*          pFunction,
    const D3D8Options&    options,
    D3D9VertexShaderCode& pTranslatedVS);

}
