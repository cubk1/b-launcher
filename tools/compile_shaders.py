#!/usr/bin/env python3
"""Offline shader compiler for B Launcher's multi-backend ImGui renderer.

Compiles src/ui/imgui/gfx/shaders/ui_shaders.hlsl into:
  - src/ui/imgui/gfx/generated/ShaderBinDX11.inl  (fxc DXBC vs_4_0 / ps_4_0 + ImGui DX11 shaders)
  - src/ui/imgui/gfx/generated/ShaderBinVK.inl    (dxc -spirv -fvk-invert-y Vulkan 1.0 SPIR-V)
And packs src/ui/imgui/gfx/shaders/ui_shaders.metal (with IconShader coordinates injected) into:
  - src/ui/imgui/gfx/generated/ShaderSrcMTL.inl   (MSL source string compiled at runtime on macOS)

Checked-in outputs require ZERO shader compiler tools during ordinary or CI builds.
"""

import glob
import os
import re
import subprocess
import sys
import tempfile

ROOT = os.path.dirname(os.path.dirname(os.path.abspath(__file__)))
HLSL_PATH = os.path.join(ROOT, "src", "ui", "imgui", "gfx", "shaders", "ui_shaders.hlsl")
METAL_PATH = os.path.join(ROOT, "src", "ui", "imgui", "gfx", "shaders", "ui_shaders.metal")
ICON_INL_PATH = os.path.join(ROOT, "src", "ui", "imgui", "gl", "IconShader.inl")
GEN_DIR = os.path.join(ROOT, "src", "ui", "imgui", "gfx", "generated")

IMGUI_DX11_VS = r"""
cbuffer vertexBuffer : register(b0) {
    float4x4 ProjectionMatrix;
};
struct VS_INPUT {
    float2 pos : POSITION;
    float4 col : COLOR0;
    float2 uv  : TEXCOORD0;
};
struct PS_INPUT {
    float4 pos : SV_POSITION;
    float4 col : COLOR0;
    float2 uv  : TEXCOORD0;
};
PS_INPUT main(VS_INPUT input) {
    PS_INPUT output;
    output.pos = mul(ProjectionMatrix, float4(input.pos.xy, 0.f, 1.f));
    output.col = input.col;
    output.uv  = input.uv;
    return output;
}
"""

IMGUI_DX11_PS = r"""
struct PS_INPUT {
    float4 pos : SV_POSITION;
    float4 col : COLOR0;
    float2 uv  : TEXCOORD0;
};
sampler sampler0 : register(s0);
Texture2D texture0 : register(t0);
float4 main(PS_INPUT input) : SV_Target {
    return input.col * texture0.Sample(sampler0, input.uv);
}
"""

IMGUI_VK_VS = r"""
struct PushConst {
    float2 uScale;
    float2 uTranslate;
};
[[vk::push_constant]] PushConst pc;
struct VSIn {
    [[vk::location(0)]] float2 aPos : POSITION;
    [[vk::location(1)]] float2 aUV  : TEXCOORD0;
    [[vk::location(2)]] float4 aCol : COLOR0;
};
struct VSOut {
    float4 pos : SV_Position;
    [[vk::location(0)]] float4 col : COLOR0;
    [[vk::location(1)]] float2 uv  : TEXCOORD0;
};
VSOut main(VSIn inp) {
    VSOut o;
    o.col = inp.aCol;
    o.uv = inp.aUV;
    o.pos = float4(inp.aPos * pc.uScale + pc.uTranslate, 0.0, 1.0);
    return o;
}
"""

IMGUI_VK_PS = r"""
[[vk::combinedImageSampler]][[vk::binding(0, 0)]] Texture2D sTex : register(t0);
[[vk::combinedImageSampler]][[vk::binding(0, 0)]] SamplerState sSmp : register(s0);
struct PSIn {
    [[vk::location(0)]] float4 col : COLOR0;
    [[vk::location(1)]] float2 uv  : TEXCOORD0;
};
float4 main(PSIn inp) : SV_Target {
    return inp.col * sTex.Sample(sSmp, inp.uv);
}
"""

VS_ENTRIES = [
    ("VS_Quad", "VS_Quad"),
    ("VS_Pos", "VS_Pos"),
    ("VS_RoundTex", "VS_RoundTex"),
    ("VS_Fullscreen", "VS_Fullscreen"),
]

PS_ENTRIES = [
    ("PS_RoundRect", "PS_ROUND_RECT"),
    ("PS_CornerMask", "PS_CORNER_MASK"),
    ("PS_RoundTexture", "PS_ROUND_TEXTURE"),
    ("PS_RoundRing", "PS_ROUND_RING"),
    ("PS_Picker", "PS_PICKER"),
    ("PS_Shadow", "PS_SHADOW"),
    ("PS_Bloom", "PS_BLOOM"),
    ("PS_RoundTex", "PS_ROUND_TEX"),
    ("PS_Check", "PS_CHECK"),
    ("PS_Arc", "PS_ARC"),
    ("PS_Icon", "PS_ICON"),
    ("PS_Shell", "PS_SHELL"),
    ("PS_Paint", "PS_PAINT"),
    ("PS_DualDown", "PS_DUAL_DOWN"),
    ("PS_DualUp", "PS_DUAL_UP"),
    ("PS_Blur", "PS_BLUR"),
]


def find_sdk_tool(name: str, env_var: str = "") -> str:
    if env_var and os.environ.get(env_var):
        return os.environ[env_var]
    candidates = sorted(
        glob.glob(rf"C:\Program Files (x86)\Windows Kits\10\bin\*\x64\{name}.exe"),
        reverse=True,
    )
    if candidates:
        return candidates[0]
    return name


def extract_icon_arrays():
    with open(ICON_INL_PATH, "r", encoding="utf-8") as f:
        text = f.read()

    def parse_vec2_array(name: str):
        m = re.search(rf"const vec2 {name}\[(\d+)\] = vec2\[\d+\]\(([^;]+)\);", text)
        if not m:
            raise RuntimeError(f"Could not extract {name} from {ICON_INL_PATH}")
        count = int(m.group(1))
        pairs = re.findall(r"vec2\(([^,]+),([^)]+)\)", m.group(2))
        if len(pairs) != count:
            raise RuntimeError(f"Count mismatch for {name}: {len(pairs)} != {count}")
        return pairs

    def parse_int_array(name: str):
        m = re.search(rf"const int {name}\[(\d+)\] = int\[\d+\]\(([^)]+)\);", text)
        if not m:
            raise RuntimeError(f"Could not extract {name} from {ICON_INL_PATH}")
        return [int(x.strip()) for x in m.group(2).split(",")]

    claude = parse_vec2_array("CLAUDE")
    claude_ends = parse_int_array("CLAUDE_ENDS")
    codex = parse_vec2_array("CODEX")
    codex_ends = parse_int_array("CODEX_ENDS")
    return claude, claude_ends, codex, codex_ends


def format_icon_block(lang: str, claude, claude_ends, codex, codex_ends) -> str:
    qual = "static const" if lang == "hlsl" else "constant"
    suf = "" if lang == "hlsl" else "f"

    def vec_list(pairs):
        return ", ".join(f"float2({x.strip()}{suf}, {y.strip()}{suf})" for x, y in pairs)

    lines = [
        f"{qual} float2 CLAUDE[{len(claude)}] = {{ {vec_list(claude)} }};",
        f"{qual} int CLAUDE_ENDS[{len(claude_ends)}] = {{ {', '.join(map(str, claude_ends))} }};",
        f"{qual} float2 CODEX[{len(codex)}] = {{ {vec_list(codex)} }};",
        f"{qual} int CODEX_ENDS[{len(codex_ends)}] = {{ {', '.join(map(str, codex_ends))} }};",
    ]
    return "\n".join(lines)


def run_cmd(cmd):
    proc = subprocess.run(cmd, capture_output=True, text=True)
    if proc.returncode != 0:
        sys.stderr.write(f"FAILED: {' '.join(cmd)}\n{proc.stdout}\n{proc.stderr}\n")
        sys.exit(proc.returncode)
    if proc.stderr.strip():
        print(proc.stderr.strip())


def format_u8_array(name: str, data: bytes) -> str:
    out = [f"    inline constexpr unsigned char {name}[] = {{"]
    for i in range(0, len(data), 16):
        chunk = ", ".join(f"0x{b:02x}" for b in data[i : i + 16])
        out.append(f"        {chunk},")
    out.append("    };")
    return "\n".join(out)


def format_u32_array(name: str, data: bytes) -> str:
    if len(data) % 4 != 0:
        raise RuntimeError(f"SPIR-V {name} size {len(data)} not a multiple of 4")
    words = [int.from_bytes(data[i : i + 4], "little") for i in range(0, len(data), 4)]
    out = [f"    inline constexpr uint32_t {name}[] = {{"]
    for i in range(0, len(words), 8):
        chunk = ", ".join(f"0x{w:08x}u" for w in words[i : i + 8])
        out.append(f"        {chunk},")
    out.append("    };")
    return "\n".join(out)


def write_metal_header(metal_src: str) -> None:
    # Split Metal source into <= 8 KB chunks to stay well under MSVC string literal limits (and clean for Clang too)
    mtl_path = os.path.join(GEN_DIR, "ShaderSrcMTL.inl")
    chunks = []
    pos = 0
    while pos < len(metal_src):
        end = min(len(metal_src), pos + 8000)
        if end < len(metal_src):
            nl = metal_src.rfind("\n", pos, end)
            if nl > pos:
                end = nl + 1
        chunks.append(metal_src[pos:end])
        pos = end
    with open(mtl_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("// Generated by tools/compile_shaders.py - DO NOT EDIT BY HAND.\n")
        f.write("#pragma once\n#include <cstddef>\n\nnamespace UiGfx::ShaderSrcMTL {\n\n")
        f.write("    inline constexpr const char* const PARTS[] = {\n")
        for chunk in chunks:
            f.write('R"MSL(' + chunk + ')MSL",\n')
        f.write("    };\n")
        f.write(f"    inline constexpr size_t PART_COUNT = {len(chunks)};\n")
        f.write("\n} // namespace UiGfx::ShaderSrcMTL\n")
    print(f"OK! Metal MSL source: {len(metal_src)} B ({len(chunks)} chunks)")


def main():
    os.makedirs(GEN_DIR, exist_ok=True)
    metal_only = "--metal-only" in sys.argv[1:]
    claude, claude_ends, codex, codex_ends = extract_icon_arrays()
    with open(METAL_PATH, "r", encoding="utf-8") as f:
        metal_src = f.read().replace(
            "// ICON_DATA_PLACEHOLDER",
            format_icon_block("metal", claude, claude_ends, codex, codex_ends),
        )
    if metal_only:
        write_metal_header(metal_src)
        return

    fxc = find_sdk_tool("fxc", "FXC_PATH")
    dxc = find_sdk_tool("dxc", "DXC_PATH")
    print(f"Using fxc: {fxc}")
    print(f"Using dxc: {dxc}")

    with open(HLSL_PATH, "r", encoding="utf-8") as f:
        hlsl_src = f.read().replace(
            "// ICON_DATA_PLACEHOLDER",
            format_icon_block("hlsl", claude, claude_ends, codex, codex_ends),
        )

    dx11_blocks = []
    vk_blocks = []
    dx11_total = 0
    vk_total = 0

    with tempfile.TemporaryDirectory() as tmp:
        expanded_hlsl = os.path.join(tmp, "ui_shaders_expanded.hlsl")
        with open(expanded_hlsl, "w", encoding="utf-8") as f:
            f.write(hlsl_src)

        imgui_vs_src = os.path.join(tmp, "imgui_vs.hlsl")
        imgui_ps_src = os.path.join(tmp, "imgui_ps.hlsl")
        imgui_vk_vs_src = os.path.join(tmp, "imgui_vk_vs.hlsl")
        imgui_vk_ps_src = os.path.join(tmp, "imgui_vk_ps.hlsl")
        with open(imgui_vs_src, "w", encoding="utf-8") as f:
            f.write(IMGUI_DX11_VS)
        with open(imgui_ps_src, "w", encoding="utf-8") as f:
            f.write(IMGUI_DX11_PS)
        with open(imgui_vk_vs_src, "w", encoding="utf-8") as f:
            f.write(IMGUI_VK_VS)
        with open(imgui_vk_ps_src, "w", encoding="utf-8") as f:
            f.write(IMGUI_VK_PS)

        # Compile ImGui DX11 VS/PS
        for cname, src, prof in [
            ("IMGUI_DX11_VS_BC", imgui_vs_src, "vs_4_0"),
            ("IMGUI_DX11_PS_BC", imgui_ps_src, "ps_4_0"),
        ]:
            out_bin = os.path.join(tmp, f"{cname}.dxbc")
            run_cmd([fxc, "/nologo", "/O3", "/T", prof, "/E", "main", "/Fo", out_bin, src])
            data = open(out_bin, "rb").read()
            dx11_total += len(data)
            dx11_blocks.append(format_u8_array(cname, data))

        # Compile ImGui Vulkan subpixel VS/PS (without -fvk-invert-y; matches ImGui_ImplVulkan push constants)
        for cname, src, prof in [
            ("IMGUI_VK_VS_SPV", imgui_vk_vs_src, "vs_6_0"),
            ("IMGUI_VK_PS_SPV", imgui_vk_ps_src, "ps_6_0"),
        ]:
            out_bin = os.path.join(tmp, f"{cname}.spv")
            run_cmd([
                dxc, "-nologo", "-spirv", "-fspv-target-env=vulkan1.0",
                "-O3", "-T", prof, "-E", "main", "-Fo", out_bin, src,
            ])
            vdata = open(out_bin, "rb").read()
            vk_total += len(vdata)
            vk_blocks.append(format_u32_array(cname, vdata))

        # Compile UI Vertex Shaders (DXBC + SPIR-V)
        for cname, entry in VS_ENTRIES:
            dx_bin = os.path.join(tmp, f"{cname}.dxbc")
            run_cmd([fxc, "/nologo", "/O3", "/DSTAGE_VS", "/T", "vs_4_0", "/E", entry, "/Fo", dx_bin, expanded_hlsl])
            ddata = open(dx_bin, "rb").read()
            dx11_total += len(ddata)
            dx11_blocks.append(format_u8_array(f"{cname}_DXBC", ddata))

            vk_bin = os.path.join(tmp, f"{cname}.spv")
            run_cmd([
                dxc, "-nologo", "-spirv", "-fspv-target-env=vulkan1.0", "-fvk-invert-y",
                "-O3", "-DSTAGE_VS", "-T", "vs_6_0", "-E", entry, "-Fo", vk_bin, expanded_hlsl,
            ])
            vdata = open(vk_bin, "rb").read()
            vk_total += len(vdata)
            vk_blocks.append(format_u32_array(f"{cname}_SPV", vdata))

        # Compile UI Pixel Shaders (DXBC + SPIR-V)
        for cname, macro in PS_ENTRIES:
            dx_bin = os.path.join(tmp, f"{cname}.dxbc")
            run_cmd([fxc, "/nologo", "/O3", f"/D{macro}", "/T", "ps_4_0", "/E", "main", "/Fo", dx_bin, expanded_hlsl])
            ddata = open(dx_bin, "rb").read()
            dx11_total += len(ddata)
            dx11_blocks.append(format_u8_array(f"{cname}_DXBC", ddata))

            vk_bin = os.path.join(tmp, f"{cname}.spv")
            run_cmd([
                dxc, "-nologo", "-spirv", "-fspv-target-env=vulkan1.0",
                "-O3", f"-D{macro}", "-T", "ps_6_0", "-E", "main", "-Fo", vk_bin, expanded_hlsl,
            ])
            vdata = open(vk_bin, "rb").read()
            vk_total += len(vdata)
            vk_blocks.append(format_u32_array(f"{cname}_SPV", vdata))

    dx11_path = os.path.join(GEN_DIR, "ShaderBinDX11.inl")
    with open(dx11_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("// Generated by tools/compile_shaders.py - DO NOT EDIT BY HAND.\n")
        f.write("#pragma once\n\nnamespace UiGfx::ShaderBinDX11 {\n\n")
        f.write("\n\n".join(dx11_blocks))
        f.write("\n\n} // namespace UiGfx::ShaderBinDX11\n")

    vk_path = os.path.join(GEN_DIR, "ShaderBinVK.inl")
    with open(vk_path, "w", encoding="utf-8", newline="\n") as f:
        f.write("// Generated by tools/compile_shaders.py - DO NOT EDIT BY HAND.\n")
        f.write("#pragma once\n#include <cstdint>\n\nnamespace UiGfx::ShaderBinVK {\n\n")
        f.write("\n\n".join(vk_blocks))
        f.write("\n\n} // namespace UiGfx::ShaderBinVK\n")

    write_metal_header(metal_src)

    print(f"OK! DX11 DXBC total: {dx11_total} B ({len(dx11_blocks)} shaders)")
    print(f"OK! Vulkan SPIR-V total: {vk_total} B ({len(vk_blocks)} shaders)")


if __name__ == "__main__":
    main()
