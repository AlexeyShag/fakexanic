{
  lib,
  cmake,
  exanic-tools,
  stdenv,
  kernel,
  version ? "dirty"
}:
stdenv.mkDerivation {
  pname = "fakexanic";
  inherit version;

  src = ./.;

  nativeBuildInputs = [exanic-tools];
  buildInputs = [exanic-tools];

  makeFlags = [
    "EXTRA_CFLAGS=-I${exanic-tools}/include"
    "KDIR=${kernel.dev}/lib/modules/${kernel.modDirVersion}/build"
    ''FAKEXANIC_VERSION="${version}"''
  ];
  buildFlags = ["modules"];
  installTargets = ["install-modules"];
  installFlags = ["INSTALL_MOD_PATH=\${out}"];

  LINUX_VERSION = kernel.modDirVersion;
  LINUX_SRC = kernel.dev;
}
