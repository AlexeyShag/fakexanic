{ lib
, cmake
, exanic-tools
, gcc
, linux
}: 
gcc.stdenv.mkDerivation rec {
  pname = "fakexanic";
  version = "0.1.0";
  
  src = ./.;

  nativeBuildInputs = [exanic-tools];
  buildInputs = [exanic-tools];

  makeFlags = [
    "EXTRA_CFLAGS=-I${exanic-tools}/include"
    "KDIR=${linux.dev}/lib/modules/${linux.modDirVersion}/build"
  ];
  buildFlags = ["modules"];
  installTargets = ["install-modules"];
  installFlags = ["INSTALL_MOD_PATH=\${out}"];

  LINUX_VERSION ="${linux.modDirVersion}";
  LINUX_SRC="${linux.dev}";
}