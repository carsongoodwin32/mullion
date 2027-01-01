// Adapted for Mullion from DXVK e4fd172b, src/d3d8. See docs/licenses/dxvk.txt.
#include "d3d8_shader.hpp"

#define VSD_SHIFT_MASK(token, field) ((token & field ## MASK) >> field ## SHIFT)
#define VSD_ENCODE(token, field) ((token << field ## _SHIFT) & field ## _MASK)

// Magic number from D3DVSD_SKIP(...)
#define VSD_SKIP_FLAG 0x10000000

// This bit is set on all parameter (non-instruction) tokens.
#define VS_BIT_PARAM 0x80000000

namespace mullion {

  static constexpr uint32_t D3D8_NUM_VERTEX_INPUT_REGISTERS = 17;

  /**
   * Standard mapping of vertex input registers v0-v16 to D3D9 usages and usage indices
   * (See D3DVSDE_REGISTER values in d3d8types.h or DirectX 8 docs for vertex shader input registers vN)
   *
   * \cite https://learn.microsoft.com/en-us/windows/win32/direct3d9/mapping-between-a-directx-9-declaration-and-directx-8
  */
  static constexpr BYTE D3D8_VERTEX_INPUT_REGISTERS[D3D8_NUM_VERTEX_INPUT_REGISTERS][2] = {
    {d3d9::D3DDECLUSAGE_POSITION, 0},     // dcl_position     v0
    {d3d9::D3DDECLUSAGE_BLENDWEIGHT, 0},  // dcl_blendweight  v1
    {d3d9::D3DDECLUSAGE_BLENDINDICES, 0}, // dcl_blendindices v2
    {d3d9::D3DDECLUSAGE_NORMAL, 0},       // dcl_normal       v3
    {d3d9::D3DDECLUSAGE_PSIZE, 0},        // dcl_psize        v4
    {d3d9::D3DDECLUSAGE_COLOR, 0},        // dcl_color        v5 ; diffuse
    {d3d9::D3DDECLUSAGE_COLOR, 1},        // dcl_color1       v6 ; specular
    {d3d9::D3DDECLUSAGE_TEXCOORD, 0},     // dcl_texcoord0    v7
    {d3d9::D3DDECLUSAGE_TEXCOORD, 1},     // dcl_texcoord1    v8
    {d3d9::D3DDECLUSAGE_TEXCOORD, 2},     // dcl_texcoord2    v9
    {d3d9::D3DDECLUSAGE_TEXCOORD, 3},     // dcl_texcoord3    v10
    {d3d9::D3DDECLUSAGE_TEXCOORD, 4},     // dcl_texcoord4    v11
    {d3d9::D3DDECLUSAGE_TEXCOORD, 5},     // dcl_texcoord5    v12
    {d3d9::D3DDECLUSAGE_TEXCOORD, 6},     // dcl_texcoord6    v13
    {d3d9::D3DDECLUSAGE_TEXCOORD, 7},     // dcl_texcoord7    v14
    {d3d9::D3DDECLUSAGE_POSITION, 1},     // dcl_position1    v15 ; position 2
    {d3d9::D3DDECLUSAGE_NORMAL, 1},       // dcl_normal1      v16 ; normal 2
  };

  // D3DVSDT_FLOAT1 through D3DVSDT_SHORT4 map directly to D3D9 declaration types.
  static constexpr BYTE D3D8_DECL_TYPE_SIZES[] = {4, 8, 12, 16, 4, 4, 4, 8};

  /**
   * Encode a D3D9 instruction token.
   *
   * \cite https://learn.microsoft.com/en-us/windows-hardware/drivers/display/instruction-token
   */
  constexpr DWORD encodeInstruction(d3d9::D3DSHADER_INSTRUCTION_OPCODE_TYPE opcode) {
    DWORD token   = 0u;
    token        |= opcode & 0xFFFF; // bits 0:15
    return token;
  }

  /**
   * Encode a destination register.
   *
   * \cite https://learn.microsoft.com/en-us/windows-hardware/drivers/display/destination-parameter-token
   */
  constexpr DWORD encodeDestRegister(d3d9::D3DSHADER_PARAM_REGISTER_TYPE type, UINT reg) {
    static_assert(D3DSP_REGNUM_MASK == 0x7FF); // Ensure we've imported the D3D9 value
    DWORD token = 0u;
    token |= reg & D3DSP_REGNUM_MASK;                              // bits 0:10   num
    token |= (type << D3DSP_REGTYPE_SHIFT)  & D3DSP_REGTYPE_MASK;  // bits 28:30  type[0:2]
    token |= (type << D3DSP_REGTYPE_SHIFT2) & D3DSP_REGTYPE_MASK2; // bits 11:12  type[3:4]
    // UINT addrMode : 1;                                          // bit  13     hasRelative
    token |= 0xF << 16;                                            // bits 16:19  write mask
    // UINT resultModifier : 3;                                    // bits 20:23
    // UINT resultShift : 3;                                       // bits 24:27
    token |= 1u << 31;                                             // bit  31     always 1
    return token;
  }

  /**
   * Encode a vertex declaration usage.
   *
   * \cite https://learn.microsoft.com/en-us/windows-hardware/drivers/display/dcl-instruction
   */
  constexpr DWORD encodeDeclaration(d3d9::D3DDECLUSAGE usage, DWORD index) {
    DWORD token = 0u;
    token |= VSD_ENCODE(usage, D3DSP_DCL_USAGE);      // bits 0:4   usage
    token |= VSD_ENCODE(index, D3DSP_DCL_USAGEINDEX); // bits 16:19 usageIndex
    token |= 1u << 31;                                // bit 31     always 1
    return token;
  }

  static HRESULT TranslateDeclaration(
      const DWORD* declaration,
      bool fixedFunction,
      const D3D8Options* options,
      d3d9::D3DVERTEXELEMENT9* elements,
      DWORD& shaderInputRegisters,
      std::vector<DWORD>& defs) {
    using d3d9::D3DDECLTYPE_UNUSED; // Used by D3DDECL_END().

    UINT elementIdx = 0;
    WORD stream = 0;
    UINT offset = 0;

    auto addVertexElement = [&] (DWORD reg, DWORD type) {
      if (reg >= D3D8_NUM_VERTEX_INPUT_REGISTERS || type >= std::size(D3D8_DECL_TYPE_SIZES)
       || elementIdx >= MAXD3DDECLLENGTH || offset > UINT16_MAX)
        return false;

      auto& element = elements[elementIdx++];
      element.Stream     = stream;
      element.Offset     = WORD(offset);
      element.Method     = d3d9::D3DDECLMETHOD_DEFAULT;
      element.Type       = BYTE(type);
      element.Usage      = D3D8_VERTEX_INPUT_REGISTERS[reg][0];
      element.UsageIndex = D3D8_VERTEX_INPUT_REGISTERS[reg][1];
      offset += D3D8_DECL_TYPE_SIZES[type];
      shaderInputRegisters |= 1u << reg;
      return true;
    };

    if (options && !options->forceVsDecl.empty()) {
      for (auto [reg, type] : options->forceVsDecl) {
        if (!addVertexElement(reg, type))
          return D3DERR_INVALIDCALL;
      }
      elements[elementIdx] = D3DDECL_END();
      return D3D_OK;
    }

    while (*declaration != D3DVSD_END()) {
      DWORD token = *declaration++;
      switch (VSD_SHIFT_MASK(token, D3DVSD_TOKENTYPE)) {
        case D3DVSD_TOKEN_NOP:
          break;
        case D3DVSD_TOKEN_STREAM:
          if (token & D3DVSD_STREAMTESSMASK)
            return D3DERR_INVALIDCALL;
          stream = WORD(VSD_SHIFT_MASK(token, D3DVSD_STREAMNUMBER));
          offset = 0;
          break;
        case D3DVSD_TOKEN_STREAMDATA: {
          if (token & VSD_SKIP_FLAG) {
            offset += VSD_SHIFT_MASK(token, D3DVSD_SKIPCOUNT) * sizeof(DWORD);
            if (offset > UINT16_MAX)
              return D3DERR_INVALIDCALL;
            break;
          }

          DWORD type = VSD_SHIFT_MASK(token, D3DVSD_DATATYPE);
          DWORD reg = VSD_SHIFT_MASK(token, D3DVSD_VERTEXREG);
          if (fixedFunction && reg == D3DVSDE_NORMAL && type != D3DVSDT_FLOAT3)
            return D3DERR_INVALIDCALL;
          if (!addVertexElement(reg, type))
            return D3DERR_INVALIDCALL;
          break;
        }
        case D3DVSD_TOKEN_CONSTMEM: {
          DWORD count = VSD_SHIFT_MASK(token, D3DVSD_CONSTCOUNT);
          DWORD addr = VSD_SHIFT_MASK(token, D3DVSD_CONSTADDRESS);
          for (DWORD i = 0; i < count; i++) {
            defs.push_back(encodeInstruction(d3d9::D3DSIO_DEF));
            defs.push_back(encodeDestRegister(d3d9::D3DSPR_CONST, addr + i));
            defs.insert(defs.end(), declaration, declaration + 4);
            declaration += 4;
          }
          break;
        }
        case D3DVSD_TOKEN_EXT:
          declaration += VSD_SHIFT_MASK(token, D3DVSD_EXTCOUNT);
          break;
        default:
          return D3DERR_INVALIDCALL;
      }
    }

    elements[elementIdx] = D3DDECL_END();
    return D3D_OK;
  }

  HRESULT TranslatePixelShader10(const DWORD* function, std::vector<DWORD>& tokens) {
    // ps_1_0 uses a subset of ps_1_1. Only the version token changes. Skip
    // comments and DEF literals, which can contain the END token as data.
    // Match the D3D9 reader's limit for a stream with no explicit length.
    constexpr UINT maxTokens = 1u << 16;
    for (UINT i = 1; i < maxTokens; ) {
      const DWORD token = function[i++];
      if (token == D3DPS_END()) {
        tokens.assign(function, function + i);
        tokens[0] = D3DPS_VERSION(1, 1);
        return D3D_OK;
      }
      if (token & VS_BIT_PARAM)
        continue;
      const DWORD opcode = token & D3DSI_OPCODE_MASK;
      if (opcode == D3DSIO_COMMENT)
        i += (token & D3DSI_COMMENTSIZE_MASK) >> D3DSI_COMMENTSIZE_SHIFT;
      else if (opcode == D3DSIO_DEF)
        i += 5;
    }
    return D3DERR_INVALIDCALL;
  }

  static HRESULT CopyVertexFunction(const DWORD* pFunction, DWORD shaderInputRegisters,
                                    UINT maxConstants, std::vector<DWORD>& tokens) {
    // Copy shader tokens from input,
    // skip first token (we already copied it)
    UINT i = 1;
    DWORD token;
    do {
      token = pFunction[i++];

      // Instructions
      if ((token & VS_BIT_PARAM) == 0) {
        const DWORD opcode = token & D3DSI_OPCODE_MASK;

        // Literal constants and comment payloads are not register operands.
        if (opcode == D3DSIO_DEF || opcode == D3DSIO_COMMENT) {
          UINT count = opcode == D3DSIO_DEF ? 5 : (token & D3DSI_COMMENTSIZE_MASK) >> D3DSI_COMMENTSIZE_SHIFT;
          tokens.insert(tokens.end(), pFunction + i - 1, pFunction + i + count);
          i += count;
          continue;
        }

        // Swizzle fixup for opcodes that require explicit use of a replicate swizzle.
        if (opcode == D3DSIO_RSQ  || opcode == D3DSIO_RCP
         || opcode == D3DSIO_EXP  || opcode == D3DSIO_LOG
         || opcode == D3DSIO_EXPP || opcode == D3DSIO_LOGP) {
          tokens.push_back(token);          // instr
          tokens.push_back(pFunction[i++]); // dest
          token = pFunction[i++];           // src0

          // If no swizzling is done, then use the w-component.
          // See d8vk#43 for more information as this may need to change in some cases.
          if (((token & D3DVS_NOSWIZZLE) == D3DVS_NOSWIZZLE)) {
            token &= ~D3DVS_SWIZZLE_MASK;
            token |= (D3DVS_X_W | D3DVS_Y_W | D3DVS_Z_W | D3DVS_W_W);
          }
        }
      }

      // D3D9 permits missing vertex inputs. D3D8 requires a declaration for
      // every input the program reads, even if the draw never consumes it.
      if (token & VS_BIT_PARAM) {
        DWORD reg = token & D3DSP_REGNUM_MASK;
        DWORD type = token & D3DSP_REGTYPE_MASK;
        if (type == D3DSPR_INPUT &&
            (reg >= D3D8_NUM_VERTEX_INPUT_REGISTERS || !(shaderInputRegisters & (1u << reg))))
          return D3DERR_INVALIDCALL;
        if (type == D3DSPR_CONST && reg >= maxConstants)
          return D3DERR_INVALIDCALL;
      }
      tokens.push_back(token);
    } while (token != D3DVS_END());

    return D3D_OK;
  }

  HRESULT TranslateVertexShader8(
      const DWORD*          pDeclaration,
      const DWORD*          pFunction,
      const D3D8Options&    options,
      D3D9VertexShaderCode& pTranslatedVS) {
    std::vector<DWORD> defs;
    DWORD shaderInputRegisters = 0;
    HRESULT res = TranslateDeclaration(pDeclaration, !pFunction, &options,
                                       pTranslatedVS.declaration, shaderInputRegisters, defs);
    if (FAILED(res) || !pFunction)
      return res;

    std::vector<DWORD>& tokens = pTranslatedVS.function;

    // D3D9 accepts the VS 1.0 instruction set as VS 1.1. The handle keeps
    // the caller's original version for GetVertexShaderFunction.
    tokens.push_back(D3DVS_VERSION(1, 1));

    // Insert dcl instructions
    for (UINT vn = 0; vn < D3D8_NUM_VERTEX_INPUT_REGISTERS; vn++) {
      // If bit N is set then we need to dcl register vN
      if ((shaderInputRegisters & (1 << vn)) != 0) {
        const DWORD usage = D3D8_VERTEX_INPUT_REGISTERS[vn][0];
        const DWORD index = D3D8_VERTEX_INPUT_REGISTERS[vn][1];

        tokens.push_back(encodeInstruction(d3d9::D3DSIO_DCL));                 // dcl opcode
        tokens.push_back(encodeDeclaration(d3d9::D3DDECLUSAGE(usage), index)); // usage token
        tokens.push_back(encodeDestRegister(d3d9::D3DSPR_INPUT, vn));          // dest register num
      }
    }

    // Copy constant defs
    for (DWORD& def : defs)
      tokens.push_back(def);

    return CopyVertexFunction(pFunction, shaderInputRegisters, UINT_MAX, tokens);
  }

  bool ValidateVertexFunction(const DWORD* function, const DWORD* declaration, const D3DCAPS8* caps) {
    DWORD inputs = UINT_MAX;
    std::vector<DWORD> tokens;
    if (declaration) {
      inputs = 0;
      D3D9VertexShaderCode translated;
      if (FAILED(TranslateDeclaration(declaration, false, nullptr, translated.declaration, inputs, tokens)))
        return false;
    }
    return SUCCEEDED(CopyVertexFunction(function, inputs, caps ? caps->MaxVertexShaderConst : UINT_MAX, tokens));
  }

}
