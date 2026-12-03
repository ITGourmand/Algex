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
      in {
        devShells.default = pkgs.mkShell {
          packages = [ pkgs.gnumake pkgs.cmake pkgs.gdb mingwPkgs.stdenv.cc mingwPkgs.buildPackages.binutils ];
        };
      });
}
