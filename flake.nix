{
  description = "LunaDash 1.0.2a Wayland desktop";

  inputs = {
    nixpkgs.url = "https://channels.nixos.org/nixpkgs-unstable/nixexprs.tar.zst";
    # The other LunaDash repositories at their main branch; `nix flake update` brings them
    # to the newest commit.
    krakenwx = { url = "github:LunaDashWM/KrakenWX"; flake = false; };
    nkwx-zone = { url = "github:LunaDashWM/nkwx-zone"; flake = false; };
    lunadash-shell = { url = "github:LunaDashWM/LunaDash-Shell"; flake = false; };
    slintlu = { url = "github:LunaDashWM/SlintLu"; flake = false; };
  };

  outputs = { self, nixpkgs, krakenwx, nkwx-zone, lunadash-shell, slintlu }:
    let
      systems = [ "x86_64-linux" "aarch64-linux" ];
      forAllSystems = nixpkgs.lib.genAttrs systems;
      shellSource = lunadash-shell;
      # SlintLu runs the shell; the package installs it as libexec/lunadash/slintlu.
      slintluSource = slintlu;
      # KrakenWX, the display-server library, built into the compositor.
      krakenwxSource = krakenwx;
      # nkwx-zone, the placement of dialogs, tool palettes and menus.
      nkwxZoneSource = nkwx-zone;
      packageFor = pkgs: pkgs.callPackage ./nix/package.nix {
        revision = self.rev or self.dirtyRev or "unknown";
        inherit shellSource slintluSource krakenwxSource nkwxZoneSource;
      };
    in {
      overlays.default = final: prev: { lunadash = packageFor final; };
      packages = forAllSystems (system:
        let pkgs = import nixpkgs { inherit system; };
        in rec {
          lunadash = packageFor pkgs;
          default = lunadash;
        });
      nixosModules.default = self.nixosModules.lunadash;
      nixosModules.lunadash = { pkgs, lib, ... }: {
        imports = [ ./nix/module.nix ];
        programs.lunadash.package = lib.mkDefault (packageFor pkgs);
      };
      checks = forAllSystems (system:
        let
          pkgs = import nixpkgs { inherit system; };
          package = self.packages.${system}.lunadash;
        in import ./nix/checks.nix {
          inherit pkgs package system nixpkgs;
          module = self.nixosModules.lunadash;
        });
      devShells = forAllSystems (system:
        let pkgs = import nixpkgs { inherit system; };
        in {
          default = pkgs.mkShell {
            inputsFrom = [ self.packages.${system}.lunadash ];
            packages = [ pkgs.git pkgs.python3 ];
          };
        });
    };
}
