{
  description = "XPd — Wayland compositor styled like Windows XP";

  inputs.nixpkgs.url = "github:NixOS/nixpkgs/nixos-unstable";

  outputs = { self, nixpkgs }: let
    systems = [ "x86_64-linux" "aarch64-linux" ];
    forAll = f: nixpkgs.lib.genAttrs systems (s: f nixpkgs.legacyPackages.${s});
  in {
    packages = forAll (pkgs: {
      default = self.packages.${pkgs.system}.xpd;
      xpd = pkgs.callPackage ({ stdenv, meson, ninja, pkg-config
        , wlroots, wayland, wayland-protocols, xkbcommon, pixman
        , cairo, gtk3, gtk-layer-shell }: stdenv.mkDerivation {
          pname = "xpd"; version = "0.1.0";
          src = ./.;
          nativeBuildInputs = [ meson ninja pkg-config ];
          buildInputs = [ wlroots wayland wayland-protocols xkbcommon
                          pixman cairo gtk3 gtk-layer-shell ];
        }) {};
    });

    nixosModules.default = { config, pkgs, lib, ... }: {
      options.services.xpd = {
        enable = lib.mkEnableOption "XPd — Wayland-композитор в стиле Windows XP";
        defaultSession = lib.mkOption {
          type = lib.types.bool; default = true;
          description = "Сделать XPd сессией по умолчанию";
        };
      };
      config = lib.mkIf config.services.xpd.enable {
        environment.systemPackages = [ self.packages.${pkgs.system}.xpd ];
        services.displayManager.sessionPackages =
          [ self.packages.${pkgs.system}.xpd ];
        services.displayManager.defaultSession =
          lib.mkIf config.services.xpd.defaultSession "xpd";
        # Рекомендуемый шрифт и курсоры для луналука-стиля
        fonts.packages = [ pkgs.tahoma-sasuuke ]; # или полифилл Tahoma
        programs.xwayland.enable = true; # старые X11-приложения тоже как в XP
      };
    };
  };
}
