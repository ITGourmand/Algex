{
  description = "Algex: C++ for Linux, Windows and macOS, exported to Python and WebAssembly";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs =
    { self, nixpkgs }:
    let
      systems = [
        "x86_64-linux"
        "aarch64-linux"
        "x86_64-darwin"
        "aarch64-darwin"
      ];
      forEachSystem = makeOutputs: nixpkgs.lib.genAttrs systems (system: makeOutputs nixpkgs.legacyPackages.${system});
      version =
        if builtins.pathExists ./VERSION then nixpkgs.lib.removeSuffix "\n" (builtins.readFile ./VERSION) else "0.0.0";
    in
    {
      packages = forEachSystem (pkgs: {
        default = pkgs.stdenv.mkDerivation {
          pname = "algex";
          inherit version;
          src = self;
          enableParallelBuilding = true;
          # Only the programs of this system: "make" builds them, "make test" runs their tests.
          makeFlags = [ "ONLY=${if pkgs.stdenv.hostPlatform.isDarwin then "macos" else "linux"}" ];
          doCheck = true;
          checkTarget = "test";
          installPhase = ''
            runHook preInstall
            install -Dm755 .build/Native/*/bin/Algex -t $out/bin
            install -Dm644 .build/Native/*/bin/libAlgex.a -t $out/lib
            mkdir -p $out/include && cp -r include/Algex $out/include/
            find $out/include -name '*.cpp' -delete
            runHook postInstall
          '';
          meta.mainProgram = "Algex";
        };
      });

      checks = forEachSystem (pkgs: {
        default = self.packages.${pkgs.stdenv.hostPlatform.system}.default;
      });

      devShells = forEachSystem (
        pkgs:
        let
          isLinux = pkgs.stdenv.hostPlatform.isLinux;
          windowsCross = pkgs.pkgsCross.mingwW64;
        in
        {
          default = pkgs.mkShell {
            # For "make STATIC=1".
            STATIC_LIBC_DIR = pkgs.lib.optionalString isLinux "${pkgs.glibc.static}/lib";

            packages = [
              pkgs.gnumake
              pkgs.clang-tools
              (pkgs.python3.withPackages (pythonPackages: [ pythonPackages.nanobind ]))
              pkgs.emscripten
              pkgs.nodejs
            ]
            ++ pkgs.lib.optionals isLinux [
              pkgs.gdb
              windowsCross.stdenv.cc
              windowsCross.buildPackages.binutils
            ]
            ++ pkgs.lib.optionals (pkgs.stdenv.hostPlatform.system == "x86_64-linux") [ pkgs.wine64Packages.minimal ];

            shellHook = ''
              export EM_CACHE="''${XDG_CACHE_HOME:-$HOME/.cache}/emscripten-nix/${pkgs.emscripten.version}"
              if [ ! -d "$EM_CACHE" ]; then
                mkdir -p "$EM_CACHE"
                if [ -d ${pkgs.emscripten}/share/emscripten/cache ]; then
                  cp -r ${pkgs.emscripten}/share/emscripten/cache/. "$EM_CACHE"
                  chmod -R u+w "$EM_CACHE"
                fi
              fi
            '';
          };
        }
      );

      formatter = forEachSystem (pkgs: pkgs.nixfmt);
    };
}
