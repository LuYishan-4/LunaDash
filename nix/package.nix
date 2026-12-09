{ lib, stdenv, runCommand, cmake, ninja, pkg-config, python3, makeWrapper
, rustPlatform
, nlohmann_json, tomlplusplus
, wayland, wayland-protocols, wayland-scanner, wlroots_0_20
, libxkbcommon, libGL, libglvnd, vulkan-headers, vulkan-loader, glib, libinput, pixman, libdrm, libxcb, libxcb-wm, systemd, dbus, pam
, coreutils, bash, gnused, curl, gdk-pixbuf, xwayland, xdg-utils, wl-clipboard, grim, slurp
, brightnessctl, ddcutil, wireplumber, pulseaudio, fontconfig, freetype
, xdg-desktop-portal-wlr, revision ? "unknown", shellSource, slintluSource, krakenwxSource
, shaderc, libdisplay-info, libxcvt, seatd, libgbm
}:
let
  # SlintLu, the shell runtime, at the revision in packaging/slintlu-revision. EGL and Vulkan
  # are loaded at runtime, so their loaders go on the library path.
  slintlu = rustPlatform.buildRustPackage {
    pname = "slintlu";
    version = "unstable";
    src = slintluSource;
    cargoLock.lockFile = "${slintluSource}/Cargo.lock";
    nativeBuildInputs = [ pkg-config makeWrapper ];
    buildInputs = [ wayland libxkbcommon fontconfig freetype pam ];
    # SlintLu's own CI runs its tests; the session only needs the binary.
    doCheck = false;
    postFixup = ''
      wrapProgram $out/bin/slintlu \
        --prefix LD_LIBRARY_PATH : ${lib.makeLibraryPath [ libGL vulkan-loader wayland libxkbcommon ]}
    '';
  };
  runtimePath = lib.makeBinPath [
    coreutils bash gnused dbus systemd xwayland xdg-utils wl-clipboard
    grim slurp brightnessctl ddcutil wireplumber pulseaudio
  ] + ":${xdg-desktop-portal-wlr}/libexec";
in
stdenv.mkDerivation {
  pname = "lunadash";
  version = "1.0.2a";
  src = lib.fileset.toSource {
    root = ../.;
    fileset = lib.fileset.unions [
      ../CMakeLists.txt ../cmake ../src ../data
      ../protocols ../scripts ../LICENSE
    ];
  };

  nativeBuildInputs = [ cmake ninja pkg-config python3 makeWrapper wayland-scanner shaderc ];
  buildInputs = [
    fontconfig freetype
    vulkan-headers vulkan-loader wayland wayland-protocols wlroots_0_20 libxkbcommon libGL glib libinput
    # wlroots' xwayland.h includes xcb_ewmh.h (Qt used to bring it in).
    pixman libdrm libxcb libxcb-wm systemd nlohmann_json tomlplusplus libglvnd gdk-pixbuf
    # KrakenWX
    shaderc libdisplay-info libxcvt seatd libgbm
  ];
  cmakeFlags = [
    "-DCMAKE_INSTALL_SYSCONFDIR=etc"
    "-DCMAKE_INSTALL_LIBEXECDIR=libexec"
    "-DLUDASH_SHELL_SOURCE_DIR=${shellSource}"
    "-DFETCHCONTENT_SOURCE_DIR_KRAKENWX=${krakenwxSource}"
  ];
  postPatch = ''
    printf '%s\n' '${revision}' > .lunadash-revision
  '';
  postInstall = ''
    install -d "$out/libexec/lunadash"
    ln -s ${slintlu}/bin/slintlu "$out/libexec/lunadash/slintlu"
  '';
  preFixup = ''
    # The compositor and desktop tools start helpers and applications by name.
    # List them first: wrapping adds files to the same directories.
    mapfile -d "" programs < <(find "$out/bin" "$out/libexec" -type f -executable -print0)
    for program in "''${programs[@]}"; do
      if isELF "$program"; then
        wrapProgram "$program" --prefix PATH : "$out/bin:${runtimePath}"
      fi
    done
    # Session scripts also need their dependencies before the compositor starts.
    wrapProgram "$out/bin/lunadash-update" --set LUNADASH_PACKAGE_MANAGER nix --prefix PATH : "${lib.makeBinPath [ bash coreutils gnused ]}"
    wrapProgram "$out/bin/ludash-session" --prefix PATH : "$out/bin:${runtimePath}"
    wrapProgram "$out/bin/lunadash-polkit-agent" --prefix PATH : "${runtimePath}"
    wrapProgram "$out/bin/lunadash-clipboard-history" --prefix PATH : "${lib.makeBinPath [ python3 wl-clipboard coreutils ]}"
  '';

  passthru = {
    providedSessions = [ "lunadash" "ludash" ];
    inherit slintlu;
  };
  meta = {
    description = "Development preview of the LunaDash Wayland desktop";
    homepage = "https://github.com/LuYishan-4/LunaDash";
    license = lib.licenses.gpl3Only;
    platforms = [ "x86_64-linux" "aarch64-linux" ];
    mainProgram = "lunadash-session";
  };
}
