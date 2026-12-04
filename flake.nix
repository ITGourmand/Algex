{
  description = "Environnement cpp Multi-Plateforme";
  inputs = {
    nixpkgs.url = "github:nixos/nixpkgs/nixos-unstable";
    flake-utils.url = "github:numtide/flake-utils";
  };
  outputs = { self, nixpkgs, flake-utils }:
    flake-utils.lib.eachDefaultSystem (system:
      let
        pkgs = nixpkgs.legacyPackages.${system};
        mingwPkgs = pkgs.pkgsCross.mingwW64;
        python = pkgs.python3.withPackages (pythonPackages: [ pythonPackages.nanobind pythonPackages.pytest ]);
      in {
        devShells.default = pkgs.mkShell ({
          packages = [
            pkgs.gnumake pkgs.cmake pkgs.gdb
            mingwPkgs.stdenv.cc mingwPkgs.buildPackages.binutils
            python
            pkgs.emscripten pkgs.nodejs
          ] ++ pkgs.lib.optionals (system == "x86_64-linux") [ pkgs.wine64Packages.minimal ];
        } // pkgs.lib.optionalAttrs pkgs.stdenv.hostPlatform.isLinux {
          ALGEX_STATIC_LIBC_DIR = "${pkgs.glibc.static}/lib";
        });
      });
}
