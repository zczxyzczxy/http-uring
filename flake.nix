{
  description = "IO Uring Developmental Shell";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    flake-utils.url = "github:numtide/flake-utils";
  };

  outputs = { self, nixpkgs, flake-utils }:
    flake-utils.lib.eachDefaultSystem (system:
      let
        pkgs = nixpkgs.legacyPackages.${system};
      in {
        devShells.default = pkgs.mkShell {
          packages = with pkgs; [
            gcc
            liburing
          ];

          # Ensure the linker can find liburing at build time
          shellHook = ''
            export C_INCLUDE_PATH="${pkgs.liburing.dev}/include:$C_INCLUDE_PATH"
            export LIBRARY_PATH="${pkgs.liburing}/lib:$LIBRARY_PATH"
            export LD_LIBRARY_PATH="${pkgs.liburing}/lib:$LD_LIBRARY_PATH"
          '';
        };
      });
}
