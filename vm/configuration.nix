{
  lib,
  config,
  pkgs,
  ...
}:
with lib; {
  boot.kernelPackages = pkgs.linuxPackages_5_15;
  # boot.extraModulePackages = with config.boot.kernelPackages; [fakexanic];
  # boot.kernelModules = ["fakexanic"];

  # VM specs.
  virtualisation.vmVariant.virtualisation = {
    cores = 8;
    memorySize = 8192;
  };

  # Minimal build.
  documentation.enable = mkDefault false;
  documentation.nixos.enable = mkDefault false;
  programs.command-not-found.enable = mkDefault false;
  fonts.fontconfig.enable = mkDefault false;
  programs.ssh.setXAuthLocation = false;
  security.pam.services.su.forwardXAuth = mkForce false;

  # Output more stuff to the tty.
  boot.kernelParams = ["console=ttyS0"];

  # Enable SSH.
  services.openssh.enable = true;
  services.openssh.settings = {
    PermitRootLogin = "yes";
    PermitEmptyPasswords = "yes";
  };
  security.pam.services.sshd.allowNullPassword = true;
  users.extraUsers.root.hashedPassword = "";
  users.mutableUsers = false;

  system.stateVersion = "21.03";

  environment.systemPackages = with pkgs; [
    gdb
    tshark
    ethtool
    dig
    vim
    htop
    tcpdump
    exanic-tools
  ];

  networking.firewall.enable = false;
}
