"""Run the Android shader warmup function with a fake graphics backend on a host."""
from pathlib import Path
import argparse
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]

STUBS = r"""
#include <algorithm>
#include <array>
#include <cassert>
#include <chrono>
#include <cstdint>
#include <memory>
#include <string>
#include <string_view>
#include <utility>
#include <vector>

using u8 = uint8_t;
using u16 = uint16_t;
using u32 = uint32_t;
using VertexShaderConstants = int;
using PixelShaderConstants = int;
using GeometryShaderConstants = int;
struct SConfig {
  static SConfig& GetInstance() { static SConfig config; return config; }
  std::string game;
  const std::string& GetGameID() const { return game; }
};
struct { std::string AdapterName; } g_backend_info;
struct FramebufferManager {
  static int GetEFBColorTextureConfig(int w, int h) { assert(w == 4 && h == 4); return 0; }
  static int GetEFBDepthTextureConfig(int w, int h) { assert(w == 4 && h == 4); return 1; }
};
struct Backend {
  int draws{}, allocations{}, fail{};
  bool active{}, bound{};
  std::unique_ptr<int> allocate() {
    ++allocations;
    return fail == allocations ? nullptr : std::make_unique<int>(1);
  }
  auto CreateTexture(int, const char*) { return allocate(); }
  auto CreateFramebuffer(int*, int*) { return allocate(); }
  void BeginUtilityDrawing() { assert(!active); active = true; }
  void UploadUtilityUniforms(const u8*, size_t) { assert(active); }
  void SetFramebuffer(int* target) { assert(active && target); }
  void SetViewportAndScissor(std::array<int, 4>) { assert(active); }
  void SetPipeline(int* program) { bound = program != nullptr; }
  void UploadUtilityVertices(const u8*, u32 stride, int n, const u16*, int count, u32* v, u32* i) {
    assert(active && bound && stride == 32 && count == 3 && n == 3);
    *v = *i = 0;
  }
  void DrawIndexed(u32, int n, u32) { assert(active && bound && n == 3); ++draws; }
  void EndUtilityDrawing() { assert(active && !bound); active = false; }
} backend;
auto* g_gfx = &backend;
auto* g_vertex_manager = &backend;
struct Format { u32 stride; u32 GetVertexStride() const { return stride; } };
struct Key { Format* vertex_format; };
using Cache = std::vector<std::pair<Key, std::pair<std::shared_ptr<int>, bool>>>;
"""

CHECKS = r"""
int main() {
  auto program = std::make_shared<int>(1);
  Format ok{32}, invalid{0}, oversized{257};
  Cache ready(200, {{&ok}, {program, false}});
  auto run = [&](const char* game, const Cache& entries, int expected, int fail = 0) {
    backend = {};
    backend.fail = fail;
    SConfig::GetInstance().game = game;
    WarmCachedPipelines(entries);
    assert(!backend.active && !backend.bound);
    assert(backend.draws == expected);
    if (!expected && !fail) assert(backend.allocations == 0);
  };
  g_backend_info.AdapterName = "Other GPU";
  run("SB4P01", ready, 0);
  run("RMGP01", ready, 0);
  g_backend_info.AdapterName = "Samsung Xclipse 530";
  run("SB4P01", {}, 0);
  run("SB4P01", ready, 160);
  for (auto game : {"RMGP01", "SF8P01", "RMCP01", "R3SP52", "RPBP01",
                    "SNCP8P", "RSBP01", "R3RP8P", "SOJP41", "RSFP99"})
    run(game, ready, 96);
  for (auto game : {"SEMP4Q", "SF8E01", "RMGE01", "SB4E01", "RPBE01",
                    "R3SE52", "RZDE01", "RMGP010", "SB3P08", "RUYP99",
                    ""})
    run(game, ready, 0);
  for (int failed = 1; failed <= 3; ++failed)
    run("RMGP01", ready, 0, failed);
  run("RMGP01", {{{nullptr}, {program, false}}, {{&ok}, {program, true}},
                 {{&invalid}, {program, false}}, {{&oversized}, {program, false}},
                 {{&ok}, {nullptr, false}}, {{&ok}, {program, false}}}, 1);
}
"""


def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("compiler", help="C++20 host compiler (clang++ or g++)")
    args = parser.parse_args()
    patch = (ROOT / "patches/wii-xclipse.patch").read_text(encoding="utf-8")
    code = "\n".join(line[1:] for line in patch.splitlines() if line.startswith("+"))
    if "m_api_type == APIType::OpenGL && g_ActiveConfig.bShaderCache" not in code:
        raise ValueError("OpenGL and shader cache guards required")
    function = code[code.index("static void WarmCachedPipelines"):code.index("\n#endif")]
    with tempfile.TemporaryDirectory() as tmp:
        folder = Path(tmp)
        source = folder / "check.cpp"
        source.write_text(STUBS + function + CHECKS, encoding="utf-8")
        binary = folder / "check.exe"
        subprocess.run([args.compiler, "-std=c++20", "-Wall", "-Werror", str(source),
                        "-o", str(binary)], check=True)
        subprocess.run([str(binary)], check=True)


if __name__ == "__main__":
    main()
