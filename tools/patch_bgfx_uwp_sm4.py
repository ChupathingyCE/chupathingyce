#!/usr/bin/env python3
"""Recompile bgfx's embedded clear shaders (vs_clear, fs_clear0..7) to SM 4.0 (vs_4_0 / ps_4_0)
so D3D_FEATURE_LEVEL_10_1 on Xbox One UWP accepts them instead of rejecting SM 5.0 (SHEX) bytecode."""

import os
import re
import shutil
import struct
import subprocess
import sys
import tempfile
from pathlib import Path


def find_fxc() -> str:
    sdk_dir = os.environ.get("WindowsSdkDir", "")
    sdk_ver = os.environ.get("WindowsSDKVersion", "")
    if sdk_dir and sdk_ver:
        cand = Path(sdk_dir) / "bin" / sdk_ver / "x64" / "fxc.exe"
        if cand.is_file():
            return str(cand)
    found = shutil.which("fxc.exe") or shutil.which("fxc")
    if found:
        return found
    raise FileNotFoundError(f"fxc.exe not found (WindowsSdkDir={sdk_dir!r}, WindowsSDKVersion={sdk_ver!r})")


def compile_hlsl(fxc: str, profile: str, source: str, workdir: Path, name: str) -> bytes:
    hlsl_path = workdir / f"{name}.hlsl"
    dxbc_path = workdir / f"{name}.dxbc"
    hlsl_path.write_text(source, encoding="utf-8")
    cmd = [fxc, "/nologo", "/T", profile, "/E", "main", "/O3", "/Fo", str(dxbc_path), str(hlsl_path)]
    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.returncode != 0:
        raise RuntimeError(f"fxc failed for {name} ({profile}):\n{proc.stdout}\n{proc.stderr}")
    dxbc = dxbc_path.read_bytes()
    if not dxbc.startswith(b"DXBC") or b"SHDR" not in dxbc or b"SHEX" in dxbc:
        raise RuntimeError(f"Expected SM 4.0 (SHDR) DXBC for {name}, got len={len(dxbc)}")
    return dxbc


def format_c_array(name: str, data: bytes) -> str:
    lines = [f"static const uint8_t {name}[{len(data)}] =", "{"]
    for off in range(0, len(data), 16):
        chunk = data[off : off + 16]
        hex_bytes = ", ".join(f"0x{b:02x}" for b in chunk)
        lines.append(f"\t{hex_bytes},")
    lines.append("};")
    return "\n".join(lines)


def patch_bin_header(header_path: Path, array_name: str, new_dxbc: bytes) -> None:
    text = header_path.read_text(encoding="utf-8")
    # Locate the array block in the original text (preserving everything outside it)
    start_m = re.search(rf"static const uint8_t {re.escape(array_name)}\[\d+\]\s*=\s*\{{", text)
    if not start_m:
        raise RuntimeError(f"{array_name} not found in {header_path}")
    end_idx = text.find("};", start_m.end())
    if end_idx < 0:
        raise RuntimeError(f"Closing '}};' not found for {array_name} in {header_path}")
    body_no_comments = re.sub(r"//.*", "", text[start_m.end() : end_idx])
    old_bytes = bytes(int(x, 16) for x in re.findall(r"0x[0-9a-fA-F]+", body_no_comments))

    dxbc_off = old_bytes.find(b"DXBC")
    if dxbc_off < 4:
        raise RuntimeError(f"DXBC magic not found in {array_name} ({header_path})")
    old_sz = struct.unpack_from("<I", old_bytes, dxbc_off - 4)[0]
    header = old_bytes[: dxbc_off - 4]
    trailer = old_bytes[dxbc_off + old_sz :]
    patched = header + struct.pack("<I", len(new_dxbc)) + new_dxbc + trailer

    new_text = text[: start_m.start()] + format_c_array(array_name, patched) + text[end_idx + 2 :]
    header_path.write_text(new_text, encoding="utf-8")
    print(f"Patched {header_path.name}: {array_name} {len(old_bytes)} -> {len(patched)} bytes (SM 4.0 SHDR)")


def main() -> int:
    bgfx_src = Path("build/bgfx/bgfx/src")
    if not bgfx_src.is_dir():
        raise FileNotFoundError(f"{bgfx_src} not found; run configure.py first")

    fxc = find_fxc()
    print(f"Using fxc: {fxc}")

    vs_debugfont_hlsl = """\
cbuffer DebugFontCB : register(b0) { float4x4 u_modelViewProj; };
struct VSIn {
    float3 a_position : POSITION;
    float4 a_color0 : COLOR0;
    float4 a_color1 : COLOR1;
    float2 a_texcoord0 : TEXCOORD0;
};
struct VSOut {
    float4 pos : SV_POSITION;
    float4 v_color0 : COLOR0;
    float4 v_color1 : COLOR1;
    float2 v_texcoord0 : TEXCOORD0;
};
VSOut main(VSIn i) {
    VSOut o;
    o.pos = mul(u_modelViewProj, float4(i.a_position, 1.0));
    o.v_color0 = i.a_color0;
    o.v_color1 = i.a_color1;
    o.v_texcoord0 = i.a_texcoord0;
    return o;
}
"""

    fs_debugfont_hlsl = """\
Texture2D s_texColor : register(t0);
SamplerState s_texColorSampler : register(s0);
struct PSIn {
    float4 pos : SV_POSITION;
    float4 v_color0 : COLOR0;
    float4 v_color1 : COLOR1;
    float2 v_texcoord0 : TEXCOORD0;
};
float4 main(PSIn i) : SV_Target0 {
    float4 color = lerp(i.v_color1, i.v_color0, s_texColor.Sample(s_texColorSampler, i.v_texcoord0).xxxx);
    if (color.w < 1.0 / 255.0) discard;
    return color;
}
"""

    vs_clear_hlsl = """\
cbuffer ClearCB : register(b0) { float4 bgfx_clear_depth; };
float4 main(float3 a_position : POSITION) : SV_POSITION {
    return float4(a_position.xy, bgfx_clear_depth.x, 1.0);
}
"""

    with tempfile.TemporaryDirectory(prefix="bgfx_sm4_") as tmp:
        workdir = Path(tmp)
        vs_df_dxbc = compile_hlsl(fxc, "vs_4_0", vs_debugfont_hlsl, workdir, "vs_debugfont")
        patch_bin_header(bgfx_src / "vs_debugfont.bin.h", "vs_debugfont_dxbc", vs_df_dxbc)
        fs_df_dxbc = compile_hlsl(fxc, "ps_4_0", fs_debugfont_hlsl, workdir, "fs_debugfont")
        patch_bin_header(bgfx_src / "fs_debugfont.bin.h", "fs_debugfont_dxbc", fs_df_dxbc)

        vs_dxbc = compile_hlsl(fxc, "vs_4_0", vs_clear_hlsl, workdir, "vs_clear")
        patch_bin_header(bgfx_src / "vs_clear.bin.h", "vs_clear_dxbc", vs_dxbc)

        for n in range(8):
            fields = "\n".join(f"    float4 rt{i} : SV_Target{i};" for i in range(n + 1))
            assigns = "\n".join(f"    o.rt{i} = bgfx_clear_color[{i}];" for i in range(n + 1))
            fs_hlsl = f"""\
cbuffer ClearCB : register(b0) {{ float4 bgfx_clear_color[8]; }};
struct PSOut {{
{fields}
}};
PSOut main() {{
    PSOut o;
{assigns}
    return o;
}}
"""
            fs_dxbc = compile_hlsl(fxc, "ps_4_0", fs_hlsl, workdir, f"fs_clear{n}")
            patch_bin_header(bgfx_src / f"fs_clear{n}.bin.h", f"fs_clear{n}_dxbc", fs_dxbc)

        vs_resolve_hlsl = """\
float4 main(uint id : SV_VertexID) : SV_POSITION {
    return float4(id == 1 ? 3.0 : -1.0, id == 2 ? 3.0 : -1.0, 0.0, 1.0);
}
"""
        fs_resolve_hlsl = """\
Texture2DMS<float4> bgfx_texDepthMs : register(t0);
float main(float4 pos : SV_POSITION) : SV_Depth {
    return bgfx_texDepthMs.Load(int2(pos.xy), 0).x;
}
"""
        fs_resolve_array_hlsl = """\
Texture2DMSArray<float4> bgfx_texDepthMs : register(t0);
float main(float4 pos : SV_POSITION) : SV_Depth {
    return bgfx_texDepthMs.Load(int3(pos.xy, 0), 0).x;
}
"""
        vs_rd_dxbc = compile_hlsl(fxc, "vs_4_1", vs_resolve_hlsl, workdir, "vs_resolve_depth")
        patch_bin_header(bgfx_src / "vs_resolve_depth.bin.h", "vs_resolve_depth_dxbc", vs_rd_dxbc)
        fs_rd_dxbc = compile_hlsl(fxc, "ps_4_1", fs_resolve_hlsl, workdir, "fs_resolve_depth")
        patch_bin_header(bgfx_src / "fs_resolve_depth.bin.h", "fs_resolve_depth_dxbc", fs_rd_dxbc)
        fs_rda_dxbc = compile_hlsl(fxc, "ps_4_1", fs_resolve_array_hlsl, workdir, "fs_resolve_depth_array")
        patch_bin_header(bgfx_src / "fs_resolve_depth_array.bin.h", "fs_resolve_depth_array_dxbc", fs_rda_dxbc)

    return 0


if __name__ == "__main__":
    sys.exit(main())
