"""Exercise the patched staging decision with synthetic renderers, without a GPU."""
from pathlib import Path
import argparse
import subprocess
import tempfile

ROOT = Path(__file__).resolve().parents[1]
FILE = Path("Source/Core/VideoBackends/OGL/OGLTexture.cpp")
PATCH = ROOT / "patches/wii-xclipse-readback.patch"

STUB = r'''
#include <cassert>
#include <string>
enum class StagingTextureType { Readback, Upload, Mutable };
struct { bool bIsES, bSupportsGLBufferStorage, bSupportsImageLoadStore, bSupportsGLSync; } g_ogl_config;
struct { std::string AdapterName; } g_backend_info;
'''
TEST = r'''
int main() {
  using T = StagingTextureType;
  unsigned matches = 0;
  for (auto device : {"ANGLE ((Samsung Xclipse 530) driver)", "ANGLE ((Samsung Xclipse 5300) driver)",
                      "ANGLE ((Samsung Xclipse 940) driver)", "Samsung Xclipse 530", "ANGLE (Adreno)",
                      "Adreno", "Mali", ""}) {
    g_backend_info.AdapterName = device;
    for (int mask = 0; mask < 16; ++mask) {
      g_ogl_config = {bool(mask&8), bool(mask&4), bool(mask&2), bool(mask&1)};
      const bool supported = (mask&7) == 7;
      for (auto type : {T::Readback, T::Upload, T::Mutable}) {
        const bool changed = TEST_TARGET && mask == 15 && type != T::Upload &&
                             std::string(device) == "ANGLE ((Samsung Xclipse 530) driver)";
        assert(UsePersistentStagingBuffers(type) == (supported && !changed));
        matches += changed;
      }
    }
  }
  assert(matches == (TEST_TARGET ? 2u : 0u));
}
'''

def main():
    parser = argparse.ArgumentParser()
    parser.add_argument("compiler", nargs="?", default="c++")
    compiler = parser.parse_args().compiler
    with tempfile.TemporaryDirectory() as temp:
        work = Path(temp)
        target = work / FILE
        target.parent.mkdir(parents=True)
        target.write_bytes(subprocess.check_output(
            ["git", "-C", ROOT / "dolphin", "show", "HEAD:" + FILE.as_posix()]))
        subprocess.run(["git", "apply", PATCH], cwd=work, check=True)
        source = target.read_text(encoding="utf8")
        start = source.index("bool UsePersistentStagingBuffers(")
        end = source.index("\n}", start) + 2
        assert "UsePersistentStagingBuffers()" not in source
        assert source.count("UsePersistentStagingBuffers(m_type)") == 5
        assert source.count("UsePersistentStagingBuffers(type)") == 1
        probe = work / "probe.cpp"
        probe.write_text(STUB + source[start:end] + TEST, encoding="utf8")
        out = work / "test.exe"
        for flags in [[], ["-D__ANDROID__"], ["-D__LIBRETRO__"], ["-D__ANDROID__", "-D__LIBRETRO__"]]:
            subprocess.run([compiler, "-std=c++20", "-Wall", "-Wextra", "-Werror",
                            *flags, "-DTEST_TARGET=" + str(int(len(flags) == 2)),
                            probe, "-o", out], check=True)
            subprocess.run([out], check=True)
    print("PASS: 1536 staging decisions")

if __name__ == "__main__":
    main()
