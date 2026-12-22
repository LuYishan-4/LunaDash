{ lib, stdenv, runCommand, meson, ninja, pkg-config, python3, makeWrapper
, rustPlatform
, nlohmann_json, tomlplusplus
, wayland, wayland-protocols, wayland-scanner
, libxkbcommon, libGL, libglvnd, vulkan-headers, vulkan-loader, libinput, pixman, libdrm, libxcb, systemd, dbus, pam
, coreutils, bash, gnused, curl, xwayland, xdg-utils, wl-clipboard, grim, slurp
, brightnessctl, ddcutil, wireplumber, pulseaudio, fontconfig, freetype
, xdg-desktop-portal-wlr, revision ? "unknown", shellSource, slintluSource, krakenwxSource
, nkwxZoneSource
, shaderc, libdisplay-info, libxcvt, seatd, libgbm
, libpng, libjpeg_turbo, libwebp, giflib
}:
let
  # SlintLu, the shell runtime, at the revision in subprojects/slintlu.wrap. EGL and Vulkan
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
      ../meson.build ../meson.options ../subprojects ../src ../data
      ../scripts ../LICENSE
    ];
  };

  nativeBuildInputs = [ meson ninja pkg-config python3 makeWrapper wayland-scanner shaderc ];
  buildInputs = [
    fontconfig freetype
    vulkan-headers vulkan-loader wayland wayland-protocols libxkbcommon libGL libinput
    pixman libdrm libxcb systemd nlohmann_json tomlplusplus libglvnd
    libpng libjpeg_turbo libwebp giflib
    # KrakenWX
    shaderc libdisplay-info libxcvt seatd libgbm
  ];
  # SlintLu is built by the slintlu derivation above, not by Meson.
  mesonFlags = [
    "--sysconfdir=${placeholder "out"}/etc"
    "-Dshell=bundled"
    "-Dslintlu=false"
  ];
  # The subprojects (flake inputs) go where Meson looks for them; it never downloads here.
  postPatch = ''
    printf '%s\n' '${revision}' > .lunadash-revision
    cp -r ${krakenwxSource} subprojects/krakenwx
    cp -r ${nkwxZoneSource} subprojects/nkwx-zone
    cp -r ${shellSource} subprojects/lunadash-shell
    chmod -R u+w subprojects/krakenwx subprojects/nkwx-zone subprojects/lunadash-shell
    cp -r subprojects/packagefiles/lunadash-shell/. subprojects/lunadash-shell/
    patchShebangs subprojects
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
    wrapProgram "$out/bin/lunadash-session" --prefix PATH : "$out/bin:${runtimePath}"
    wrapProgram "$out/bin/lunadash-polkit-agent" --prefix PATH : "${runtimePath}"
  '';

  passthru = {
    providedSessions = [ "lunadash" ];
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
