{
  description = "my project description";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    # nixpkgs.follows = "nixpkgs";

    utils.url = "github:numtide/flake-utils";
  };

  outputs = { self, nixpkgs, ... }@inputs: inputs.utils.lib.eachSystem [
    "x86_64-linux"
  ] (system: let

      pkgs = import nixpkgs {
        inherit system;
        overlays = [];
      };

      linux = pkgs.linux_5_15;

      exanic-tools = (pkgs.callPackage ./pkgs/exanic-tools/default.nix {
      }).overrideDerivation (oldAttrs: {patches = oldAttrs.patches or [] ++ [./pkgs/exanic-tools/disable_pci_driver_checking.patch];});
  in {
    packages = {
      default = pkgs.callPackage ./default.nix {
        exanic-tools = exanic-tools;
        linux = linux;
      };
      fakexanic-tools = exanic-tools;
    };

    apps.testVm = let 
      nixos = nixpkgs.lib.nixosSystem {
        pkgs = pkgs;
        system = system;
        modules =
          [
            ./vm/configuration.nix
            ({ pkgs, ... }: {
              environment.systemPackages = [ exanic-tools ];
            })
          ];
      };
    in {
      type = "app";
      program =  toString (pkgs.writers.writeBash "testVm" ''
        # /tmp/shared
        if [ -z "$SHARED_DIR" ]; then
          export SHARED_DIR="$PWD"
        fi

        export QEMU_OPTS="-nographic -cpu host $QEMU_OPTS"


        if [ -z "$QEMU_NET_OPTS" ]; then
          export QEMU_NET_OPTS="hostfwd=tcp::13370-:22"
        fi
        exec ${nixos.config.system.build.vm}/bin/run-nixos-vm "$@"
      '');
    };
  });
}