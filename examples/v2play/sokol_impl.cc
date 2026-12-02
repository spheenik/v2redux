// The single SOKOL_IMPL translation unit for the v2play example (headers are
// vendored in third_party/sokol/, found via the target include dir). All sokol
// implementations live here exactly once; v2play.cpp includes the same headers for declarations only.
//
// NOTE: this file is intentionally NOT built with the v2_flags determinism
// policy. sokol is display/audio-transport glue, not the synth core -- its
// float math never touches the deterministic render path, so the strict
// -ffp-contract=off / no-fast-math contract does not apply here.
#include "sokol_config.h"

// Vendored sokol headers: floooh/sokol commit 546bf91908753a9841610abdf6ed9ad97e514659
// (2026-05-28). sokol_gfx.h and sokol_gl.h are byte-identical to that commit
// (git blob 7d932bf / a6d5d6f); sokol_debugtext.h is its util/ copy
// (blob 12765b0, last changed upstream in 94b5554). See README.md here.

#define SOKOL_IMPL
#include "sokol_log.h"
#include "sokol_gfx.h"
#include "sokol_app.h"
#include "sokol_glue.h"
#include "sokol_gl.h"
#include "sokol_debugtext.h"
#include "sokol_audio.h"
