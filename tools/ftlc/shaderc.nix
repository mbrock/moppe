# Compile the C++ shader toolchain with both downloads fixed before the build.
{ pkgs }:
let
  revision = "1fbebf7091aa86828058063164adcd1a00b1d4d8";
  platform = {
    x86_64-linux = {
      target = "x64-linux";
      sha256 = "e80741b5bb7e77bcecc54f1d6fbe25e79a3f8346f81d8655707805db6c42d30d";
      flags = "";
    };
    aarch64-darwin = {
      target = "a64-macos";
      sha256 = "71eab335ec5b3bbb4eaaf2a30d8b0dd761892a4c21e5e1df530fdffff7f7f52a";
      flags = "-DFTL_ARCH_A64 -DFTL_OS_MACOS";
    };
  }.${pkgs.stdenv.hostPlatform.system};
  bootstrap = pkgs.fetchurl {
    url = "https://github.com/rysana-os/ftlc/releases/download/0.5.9/ftlc-${platform.target}";
    inherit (platform) sha256;
  };
  inspector = pkgs.runCommandCC "moppe-inspect-spirv" {
    buildInputs = [ pkgs.spirv-tools pkgs.spirv-cross ]
      ++ pkgs.lib.optional pkgs.stdenv.hostPlatform.isLinux pkgs.mimalloc;
  } ''
    mkdir -p $out/bin
    $CXX -std=c++17 -O2 ${./inspect_spirv.cc} -o $out/bin/moppe-inspect-spirv \
      -lSPIRV-Tools -lspirv-cross-reflect -lspirv-cross-glsl -lspirv-cross-core \
      ${pkgs.lib.optionalString pkgs.stdenv.hostPlatform.isLinux "-lmimalloc"}
  '';
in
pkgs.stdenvNoCC.mkDerivation {
  pname = "ftlc-shaderc";
  version = builtins.substring 0 12 revision;
  src = pkgs.fetchurl {
    name = "ftlc-${revision}.tar.gz";
    url = "https://codeload.github.com/mbrock/ftlc/tar.gz/${revision}";
    sha256 = "08f636094b12ed93ef41c53de765ec5508990139e4989a2094d3c7a0e33b42e3";
  };
  # FTLC emits its own standalone executables, not for stripping or patching.
  dontFixup = true;
  buildPhase = ''
    mkdir -p build/gen
    install -m755 ${bootstrap} build/bootstrap
    flags=(-std=c++23 -Isrc -Ibuild/gen ${platform.flags}
           -DFTLC_LIVE_GPU -I${pkgs.spirv-headers}/include)
    build/bootstrap -std=c++23 -O3 src/tools/mkembed.cpp -o build/mkembed
    build/mkembed src build/gen ${platform.target}
    build/bootstrap "''${flags[@]}" -O0 src/tools/mkimage.cpp -o build/mkimage
    build/mkimage build/gen/libimage.bin build/gen/libimage_embed.cpp
    build/bootstrap "''${flags[@]}" -O3 src/unity.cpp -o build/ftlc
  '';
  installPhase = ''
    install -Dm755 build/ftlc $out/build/ftlc
    install -Dm644 examples/fragment/gpu.hh $out/examples/fragment/gpu.hh
    mkdir -p $out/bin
    ln -s ${pkgs.spirv-tools}/bin/{spirv-val,spirv-dis} $out/bin/
    ln -s ${pkgs.spirv-cross}/bin/spirv-cross $out/bin/
    ln -s ${inspector}/bin/moppe-inspect-spirv $out/bin/
    ln -s ${pkgs.python3}/bin/python3 $out/bin/
  '';
}
