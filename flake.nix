{
  description = "planet-synth development shell";

  inputs = {
    # A checkout of https://github.com/clojurenative/clojurenative next to this
    # one, with submodules initialized. flake.lock pins its commit: run
    # `nix flake update jank` after updating the checkout.
    jank.url = "git+file:../clojurenative?submodules=1";
    # jank's own nixpkgs: PortAudio, ALSA, GL and jank then share one glibc,
    # so jank's JIT loads them directly.
    nixpkgs.follows = "jank/nixpkgs";
    # macOS uses a published commit instead, so it needs no checkout.
    jank-darwin.url = "git+https://github.com/clojurenative/clojurenative?ref=main&rev=1341afcda5fd97815d4f0ee6c17a46f4b10536b5&submodules=1";
  };

  outputs = { nixpkgs, jank, jank-darwin, ... }:
    let
      shell = system:
        let
          isMac = nixpkgs.lib.hasSuffix "-darwin" system;
          pkgs = (if isMac then jank-darwin.inputs.nixpkgs else nixpkgs).legacyPackages.${system};
          inherit (pkgs) lib;
          inherit (pkgs.stdenv.hostPlatform) isLinux isDarwin;
          # On macOS, threads started by `future` are otherwise unknown to the
          # GC, which aborts. Remove when this is fixed:
          # https://github.com/clojurenative/clojurenative/issues/1276
          jankPkg =
            if isDarwin then
              jank-darwin.packages.${system}.default.overrideAttrs (_: {
                NIX_CFLAGS_COMPILE = "-D_LIBCPP_REMOVE_TRANSITIVE_INCLUDES";
              })
            else jank.packages.${system}.default;
        in
        pkgs.mkShell ({
          packages = [
            jankPkg
            pkgs.portaudio
            pkgs.clang      # builds target/libplanet against the same libc as jank
            pkgs.clap       # plugin API headers
            pkgs.curl.dev   # Terrarium tiles
            pkgs.stb
            pkgs.pkg-config
            pkgs.python3    # scripts/fetch-map
          ] ++ lib.optionals isLinux [
            pkgs.alsa-lib   # MIDI input (ALSA sequencer)
            pkgs.pipewire   # ALSA plugin: Nix alsa-lib can't load the host's
            pkgs.gcc
            pkgs.patchelf
            pkgs.libGL      # window: Pugl and ImGui are built from source
            pkgs.libx11
            pkgs.libxi
            pkgs.libxtst    # real mouse input for the drag and drop test
          ] ++ lib.optionals isDarwin [
            pkgs.coreutils  # timeout, for run-tests and check-cpp
          ];

          PLANET_NIX_ENV = "1";
          IMGUI_SRC = "${pkgs.imgui.src}";
          PUGL_SRC = "${pkgs.pugl.src}";
          JANK = "${jankPkg}/bin/jank";

          # mkShell sets these to gcc; scripts/env.sh defaults to clang++ and
          # the plugin export to c++ when they are unset.
          shellHook = ''
            unset CC CXX
          '';
        } // lib.optionalAttrs isLinux {
          # GL driver for the standalone. The host's Mesa may need the same
          # libLLVM soname as jank's JIT; this one uses another LLVM version.
          PLANET_MESA = "${pkgs.mesa}";
          # Host ALSA config (Fedora: /etc/alsa/conf.d/*pipewire*) routes the
          # default device to PipeWire; Nix's alsa-lib looks for the plugin in
          # its own store path unless told otherwise.
          ALSA_PLUGIN_DIR = "${pkgs.pipewire}/lib/alsa-lib";
        });
    in
    {
      devShells = nixpkgs.lib.genAttrs [ "x86_64-linux" "aarch64-darwin" ]
        (system: { default = shell system; });
    };
}
