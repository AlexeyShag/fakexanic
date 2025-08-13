{
  description = "my project description";

  inputs = {
    nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";
    flake-parts.url = "github:hercules-ci/flake-parts";
  };

  outputs = inputs @ {
    self,
    flake-parts,
    nixpkgs,
    ...
  }:
    flake-parts.lib.mkFlake {inherit inputs;} {
      systems = ["x86_64-linux"];

      flake = {
        overlays.default = final: prev: {
          exanic-tools = prev.exanic-tools or final.callPackage ./pkgs/exanic-tools {};

          # This does not also update `linuxPackages_*` — there is currently no way to override it properly.
          linuxPackagesFor = kernel:
            (prev.linuxPackagesFor kernel).extend (final: prev: {
              fakexanic = final.callPackage ./. {
                version = self.rev or "dirty";
              };
            });

          # linuxPackages_6_1 = final.linuxPackagesFor final.linuxKernel.kernels.linux_6_1;
          linuxPackages_6_6 = final.linuxPackagesFor final.linuxKernel.kernels.linux_6_6;
        };
      };

      perSystem = {
        config,
        self',
        inputs',
        pkgs,
        system,
        ...
      }: {
        _module.args.pkgs = import nixpkgs {
          inherit system;
          overlays = [self.overlays.default];
        };

        packages = {
          default = pkgs.linuxPackages_6_6.fakexanic;
          exanic-tools = pkgs.exanic-tools;
        };

        apps.testVm = let
          nixos = inputs.nixpkgs.lib.nixosSystem {
            inherit pkgs system;
            modules = [
              ./vm/configuration.nix
            ];
          };
        in {
          type = "app";
          program = toString (pkgs.writers.writeBash "testVm" ''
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

        formatter = pkgs.alejandra;
      };
    };
}
