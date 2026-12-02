# Vendored sokol headers

Upstream: https://github.com/floooh/sokol, commit
`546bf91908753a9841610abdf6ed9ad97e514659` (2026-05-28).

- `sokol_gfx.h` (git blob `7d932bf`) and `sokol_gl.h` (blob `a6d5d6f`) are
  byte-identical to that commit (pinned by comparing blob SHAs through the
  GitHub contents API).
- `sokol_debugtext.h` (blob `12765b0`) is `util/sokol_debugtext.h` at the same
  commit.
- Not re-verified against upstream: `sokol_app.h`, `sokol_audio.h`,
  `sokol_glue.h`, `sokol_log.h`, `sokol_config.h` (the last is ours).

All implementations are compiled once in `examples/v2play/sokol_impl.cc` (the v2play example is the only consumer).
