{
  stdenv,
  lib,
  fetchFromGitHub,
  pkg-config,
  libnl,
}:
stdenv.mkDerivation rec {
  name = "exanic-tools-${version}";
  version = "2.7.4";

  src = fetchFromGitHub {
    owner = "exablaze-oss";
    repo = "exanic-software";
    rev = "v${version}";
    sha256 = "sha256-K/b0YmoKBsJUD5+efwy03HmyHYoKm2EUcgwFd4tYU6E=";
  };

  nativeBuildInputs = [pkg-config];
  buildInputs = [libnl];

  buildFlags = ["bin"];
  installTargets = ["install-bin"];
  installFlags = ["PREFIX=$(out)"];

  enableParallelBuilding = true;

  meta = with lib; {
    description = "ExaNIC drivers, utilities and development libraries";
    homepage = "https://github.com/exablaze-oss/exanic-software";
    platforms = platforms.linux;
    license = licenses.gpl2;
  };
}
