# moppe on Xbox: the game in the SDL host, drawn by the NHAL renderer
# through Direct3D 12, built by nixbox from the repository's CMakeLists.txt
# with MOPPE_XBOX_GAME.
# `xbox` is nixbox.lib.<system>. `bakedWorld`, a finished-world cache baked
# on the host (tools/bake-world), ships in the package so the console starts
# in it instead of generating a world; without one the console generates.
{
  xbox,
  luv-shaderc,
  bakedWorld ? null,
}:
let
  inherit (xbox.pkgs) lib fetchurl runCommand;
  # The same mp-units revision CMakeLists.txt fetches; the Nix sandbox has no
  # network, so FetchContent is pointed at this unpacked copy instead.
  mp-units = runCommand "mp-units-src" { } ''
    mkdir -p $out
    tar -xzf ${
      fetchurl {
        url = "https://github.com/mpusz/mp-units/archive/f9016a280dcd62a040fa96df762241d6c8d9f633.tar.gz";
        sha256 = "84127fb457846c4e8391fb485084326b8b91671bab9b2ce377c52c3bb2dafc71";
      }
    } --strip-components=1 -C $out
  '';
  root = ../../..;
  # Published land (moppe/game/land.hh): without a baked world, the console
  # starts from it instead of running the geology itself.
  lands = import ../../game/lands.nix { pkgs = xbox.pkgs; };
in
xbox.mkXboxApp {
  pname = "moppe-xbox";
  version = "0.1.0";
  identity = "Moppe.game";
  displayName = "moppe";
  description = "Ride a motocross bike through a generated mountain valley";
  backgroundColor = "#0E1116";
  src = lib.fileset.toSource {
    inherit root;
    fileset = lib.fileset.unions [
      (root + "/CMakeLists.txt")
      (root + "/cmake")
      (root + "/moppe")
      (root + "/nxt/src")
      (root + "/atelier/space.hh")
      (root + "/atelier/tree.hh")
      (root + "/atelier/tree.cc")
      (root + "/third_party/box3d")
      (root + "/third_party/nanoarrow")
      (root + "/third_party/core-math")
      (root + "/third_party/zstd")
      (root + "/data")
      (root + "/fonts")
      (root + "/textures")
    ];
  };
  nativeBuildInputs = with xbox.pkgs; [
    cmake
    ninja
    directx-shader-compiler
    luv-shaderc
  ];
  # SDL3 with the fork's C++/WinRT UWP backend runs the app and its window.
  buildInputs = [ xbox.pkgsXbox.SDL3 ];
  cmakeFlags = [
    "-DCMAKE_BUILD_TYPE=RelWithDebInfo"
    "-DBUILD_TESTING=OFF"
    "-DMOPPE_XBOX_GAME=ON"
    "-DFETCHCONTENT_FULLY_DISCONNECTED=ON"
    "-DFETCHCONTENT_SOURCE_DIR_MP-UNITS=${mp-units}"
    "-DMOPPE_LANDS_DIR=${lands}"
  ]
  ++ lib.optional (bakedWorld != null) "-DMOPPE_XBOX_BAKED_WORLD=${bakedWorld}";
}
