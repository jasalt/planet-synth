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
  };

  outputs = { nixpkgs, jank, ... }:
    let
      system = "x86_64-linux";
      pkgs = nixpkgs.legacyPackages.${system};
      jankPkg = jank.packages.${system}.default;
    in
    {
      devShells.${system}.default = pkgs.mkShell {
        packages = [
          jankPkg
          pkgs.portaudio
          pkgs.alsa-lib   # MIDI input (ALSA sequencer)
          pkgs.pipewire   # ALSA plugin: Nix alsa-lib can't load the host's
          pkgs.clang      # builds target/*.so against the same glibc as jank
          pkgs.gcc
          pkgs.clap       # plugin API headers
          pkgs.curl.dev   # Terrarium tiles
          pkgs.stb
          pkgs.patchelf
          pkgs.libGL      # window: Pugl and ImGui are built from source
          pkgs.libx11
          pkgs.libxi
          pkgs.libxtst    # real mouse input for the drag and drop test
          pkgs.pkg-config
          pkgs.python3    # scripts/fetch-map
        ];

        PLANET_NIX_ENV = "1";
        IMGUI_SRC = "${pkgs.imgui.src}";
        PUGL_SRC = "${pkgs.pugl.src}";
        # GL driver for the standalone. The host's Mesa may need the same
        # libLLVM soname as jank's JIT; this one uses another LLVM version.
        PLANET_MESA = "${pkgs.mesa}";
        JANK = "${jankPkg}/bin/jank";
        # Host ALSA config (Fedora: /etc/alsa/conf.d/*pipewire*) routes the
        # default device to PipeWire; Nix's alsa-lib looks for the plugin in
        # its own store path unless told otherwise.
        ALSA_PLUGIN_DIR = "${pkgs.pipewire}/lib/alsa-lib";

        # mkShell sets these to gcc; scripts/env.sh defaults to clang++ and
        # the plugin export to c++ when they are unset.
        shellHook = ''
          unset CC CXX
        '';
      };
    };
}
