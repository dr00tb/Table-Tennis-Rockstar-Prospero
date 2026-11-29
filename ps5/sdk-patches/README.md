# ReXGlue SDK patches for the PS5 build

Applied in order to ReXGlue SDK v0.10.0
(`f5337cdc947ff6d4c4196737e2c807a48f2a1fc2`) by `ps5/build.sh`.

- `0001`–`0007`: runtime fixes taken unchanged from
  [ThisIsAkill/Table-Tennis-Linux](https://github.com/ThisIsAkill/Table-Tennis-Linux)
  (`project/sdk-patches`, MIT; notice in `licenses/Table-Tennis-Linux`). They
  are the ones that concern correctness and CPU use of the shared POSIX and
  Vulkan code: the texture exponent-bias word, non-spinning waits and timer
  queue, the TV mode not following the window size, cheaper register writes,
  and a report when a fault goes unhandled.
- `1000-ps5-platform.patch`: the PlayStation 5 port of the runtime (this
  project). SDK-derived files keep ReXGlue's BSD 3-Clause license. It also
  carries the texture-load hook from Table-Tennis-Linux's
  `0017-texture-load-hook.patch` (MIT, same notice), adapted to this tree,
  which the button icons need.

To change the port, edit a patched checkout and regenerate `1000` as the diff
against the tree with `0001`–`0007` applied.
