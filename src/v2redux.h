// v2redux -- portable, version-native V2M player.
//
// Self-contained: no dependency on the rest of v2/ (the x87-faithful lab) or
// any library beyond the C/C++ standard library. Plays v2m files of any
// format version (0..6) natively: the loader detects the version by
// structural fingerprint, canonicalizes the patch data, and the engine
// switches its behavior deltas on the source version (see v2eras.h).
//
// Determinism contract: same file + same seed + same compiled version range
// => bit-identical float32 output on every supported host. All
// transcendentals are project-owned (v2math.h); ordinary arithmetic is
// strict IEEE-754 binary32, matching the original x87 PC=24 rounding
// op-for-op. Build policy: NO -ffast-math, -ffp-contract=off, subnormals
// must not be flushed (open() verifies this at runtime).
//
// Compile-time configuration:
//   V2_VER_MIN / V2_VER_MAX  -- supported format version range (default 0/6).
//                               Out-of-range gates constant-fold away.
//   V2_RONAN                 -- 1 (default): include the Ronan speech synth.
//
// OpenSpec change: portable-version-native-player.

#ifndef V2REDUX_H_
#define V2REDUX_H_

#include <stddef.h>
#include <stdint.h>

#ifndef V2_VER_MIN
#define V2_VER_MIN 0
#endif
#ifndef V2_VER_MAX
#define V2_VER_MAX 6
#endif
// Ronan (speech synth): the port is verified against the candytron v5 oracle
// (task 6.1, user-confirmed by listening: josie speech corr 0.99966). Default
// is ON -- speech songs (candytron, josie, .kkrieger) route channel 15 through
// the Ronan vocal tract, and with Ronan OFF that channel's raw glottal source
// leaks to the mix as noise. Opt OUT with -DV2_RONAN=0 for a speech-silent
// build (drops the phoneme tables; changes those songs' determinism hashes).
#ifndef V2_RONAN
#define V2_RONAN 1
#endif

// Era + the eras:: catalog (the engine-identity coordinate the caller supplies
// when the file's format version under-resolves the build; see v2eras.h).
// Included AFTER the V2_VER_MIN/MAX defaults above so the ledger sees them.
#include "v2eras.h"

namespace v2redux {

enum class Result {
  OK = 0,
  BadFile,            // structurally invalid / not a v2m
  UnsupportedVersion, // detected version outside [V2_VER_MIN, V2_VER_MAX]
  FpEnvBroken,        // FP environment flushes subnormals (e.g. -ffast-math host)
};

// How Player::era() was chosen (Player::eraSource()).
enum class EraSource {
  Explicit,       // the caller passed a non-Auto Era (or a version 0..6)
  Table,          // Era::Auto() hit the sha256_nospeech exception table
  VersionDefault, // Era::Auto() fell back to the format-version default
                  // (v5 -> eras::kkrieger2004, otherwise Era::v(version))
};

// Display-only per-channel stereo scope callback (see setChannelScopeCallback).
// Fired synchronously from render() in exact sample lockstep with the master
// output: the nframes delivered across all callbacks during one render() call
// sum to exactly the frames requested. chStereo[ch] points to nframes
// interleaved (L, R) float32 pairs, or is nullptr when channel ch is off (no
// active voices) for that sub-block. The pointers are valid only during the
// callback. Zero overhead when unset.
using ChannelScopeCallback = void (*)(void *user,
                                      const float *const chStereo[16],
                                      uint32_t nframes);

struct PlayerImpl; // engine + sequencer + loaded song (one heap allocation)

class Player {
public:
  Player();
  ~Player();
  Player(const Player &) = delete;
  Player &operator=(const Player &) = delete;

  // Detect the file's format version, canonicalize, and prepare for playback.
  // The data is copied; the caller's buffer may be freed after open().
  //
  // era: which engine identity to render with (see v2eras.h).
  //   Era::Auto()  (default) -- resolve automatically using the built-in
  //                sha256_nospeech exception table (early v5 candytron tracks
  //                and v6 werkkzeug3 hybrids) and detected format version
  //                (defaulting v5 to eras::kkrieger2004 and v6 to
  //                eras::release2004). A matching table entry may also carry
  //                the traced demo host x87 mode (Era::hostFpu), e.g. the
  //                corpus demos fr08/flybye/fr014/fr019/candytron/kkrieger.
  //                An explicit non-DEFAULT era.hostFpu on the Auto era wins
  //                over the table's; to force default math on a traced song,
  //                pass an explicit era (e.g. eras::fr08, Era::v(n)).
  //                Era::ronanShape is likewise a build property of the demo's
  //                Ronan code (12dolls re-reads stored floats / multiplies by
  //                the double 1/6; see ronan.cpp). On Auto it comes from the
  //                table entry, and a non-DEFAULT ronanShape on the Auto era
  //                overrides it. Asymmetry: Auto cannot force RONAN_SHAPE_DEFAULT
  //                on a table song whose entry says 12DOLLS (DEFAULT means "no
  //                override"); use an explicit era for that.
  //   eras::xxx    -- a named build profile, e.g. eras::kkrieger2004 or
  //                eras::werkkzeug3, overriding auto resolution.
  //   Era::v(n)/.with(..) -- a raw version or a refined research override.
  // The resolved base must lie within the compiled [V2_VER_MIN, V2_VER_MAX].
  Result open(const void *v2mData, size_t length, const Era &era = Era::Auto());

  // Back-compat overload: -1 = Era::Auto() (table + version default, see
  // above -- NOT necessarily Era::v(detected)); 0..6 = force
  // that format-version baseline (== Era::v(n)). Prefer the Era form above.
  Result open(const void *v2mData, size_t length, int forceBehaviorVersion);

  // Format version (0..6) detected by the last successful open().
  // After a failed open() with UnsupportedVersion, still reports what was
  // detected. -1 if nothing has been detected yet.
  int fileVersion() const;

  // Resolved Era actively used by the engine after open() (or Era::Auto()
  // before a successful open()).
  Era era() const;

  // How era() was chosen by the last successful open(). VersionDefault before
  // any successful open(). Display/diagnostics only.
  EraSource eraSource() const;

  // Short human label of the exception-table entry that matched (e.g.
  // "kkrieger (2004 beta)"), valid for the program's lifetime; nullptr unless
  // eraSource() == EraSource::Table. A caller hostFpu override on an Auto era
  // still reports Table. Name the resolved era with eraProfileName(era()) and
  // era().hostFpu with hostFpuName() (both in v2eras.h).
  const char *eraLabel() const;

  // Start playback at the given song position. Implies a full synth reset and
  // resets the SongEnd tail state.
  void play(uint32_t fromMs = 0);

  // true while the song is playing. When it goes false depends on setSongEnd():
  // by default at the loop point (the last sequence event; the synth tail may
  // still ring), in SongEnd::AfterTail after the tail has died away.
  bool isPlaying() const;

  // What isPlaying() == false means for a listener.
  enum class SongEnd {
    // Default. isPlaying() goes false exactly at the loop point (lengthMs()).
    // Reverb/release tails are still audible there (level in the last 100 ms
    // before the loop point: -3..-35 dB, measured over the 69-file audit of
    // 2026-12-03), and notes that were never released ring on; a host that
    // stops on isPlaying() == false cuts them hard.
    AtLoopPoint,
    // After the loop point render() keeps producing the ring-out and
    // isPlaying() stays true until the stereo peak has been below -60 dBFS for
    // 500 ms continuously, or maxTailMs after the loop point, whichever comes
    // first. The last min(maxTailMs, 2000 ms) before the cap are faded out
    // linearly for as long as the tail has not ended yet (i.e. it has not been
    // 500 ms continuously below -60 dBFS), so a capped end is never a hard cut
    // for maxTailMs >= 2000. maxTailMs == 0 ends at the loop point (same as
    // AtLoopPoint); with 0 < maxTailMs < 2000 the fade covers the whole tail,
    // from unity at the loop point to zero at the cap. Afterwards render()
    // outputs silence. The tail budget counts from the loop point: play(fromMs)
    // at or after loop point + maxTailMs ends immediately. The actual end is
    // only known while rendering (see isPlaying()); it is not part of
    // lengthMs(). Decisions are made per frame: output, fade and end are
    // chunk-size invariant.
    AfterTail,
  };

  // Select the song-end behaviour (default AtLoopPoint). maxTailMs only
  // matters for AfterTail. Takes effect from the next render(); not part of
  // the determinism contract of the default mode (AtLoopPoint is untouched).
  void setSongEnd(SongEnd mode, uint32_t maxTailMs = 15000);

  // Pull-render interleaved stereo float32 at 44100 Hz. Renders silence when
  // nothing is open/playing. Never allocates. Chunk-size invariant: any
  // partition of N frames produces identical bits. The output is always finite:
  // the synth core is faithful to the original engines (one of which, Werkkzeug1's
  // PC64 render mode, can produce NaN in a near-silent tail), but render() replaces
  // any non-finite (NaN/Inf) output sample with 0.0f before the caller sees it, and
  // SongEnd::AfterTail's quiet detection counts such samples as silence.
  void render(float *stereoInterleaved, uint32_t frames);

  // Replaces the historical rdtsc noise/S&H/dist seeding. Default 0 -- the
  // deterministic reference (matches the pinned-rdtsc C1 oracle convention).
  // Takes effect at the next play().
  void setSeed(uint64_t seed);

  // ---- interactive control + display monitors (NOT part of the determinism
  // contract; the default all-audible mask leaves the reference render exact) --

  // Per-channel mute: bit ch set = channel audible (default: all 16 audible).
  // A muted channel still renders its voices + FX (state advances exactly as the
  // reference) but feeds no output bus -- so muting/unmuting is instant and
  // in-phase, notes already sounding cut immediately, and nothing hangs or
  // desyncs. Persists across play()/seek; takes effect on the next render().
  void setChannelMask(uint32_t mask);

  // Active voice count per channel into dest[0..15]; returns the total across
  // all channels. dest must hold 16 ints. Display-only.
  int getChannelPoly(int *dest16) const;

  // Monotonic per-channel note-on counters into dest[0..15] (dest holds 16).
  // A rise in dest[ch] between two polls means a note was struck on channel ch
  // (counts even muted channels). Display-only.
  void getChannelNoteOns(uint32_t *dest16) const;

  // Song length in milliseconds: the loop point (the last sequence event; where
  // isPlaying() goes false in SongEnd::AtLoopPoint), derived from the sequence
  // timing WITHOUT rendering audio. Computed once by open() and cached: this is
  // a side-effect-free read, safe to call at any time and from any thread
  // (as long as no open() runs concurrently). 0 if nothing is open. Based on
  // 44100 Hz, the only render rate. Ring-out after the loop point is NOT
  // included; see SongEnd::AfterTail. 
  long long lengthMs() const;

  // Per-channel output peak (0..~1+) into dest[0..15], measured since the last
  // call and then cleared (read-and-clear). Reflects each channel's loudness in
  // the mix, independent of its mute state. Display-only.
  void getChannelLevels(float *dest16);

  // Attach/detach (cb = nullptr) a display-only per-channel stereo scope tap.
  // Signal: each channel's stereo output after its channel FX (boost, dist,
  // chorus, comp) and channel volume (chgain), BEFORE the reverb/delay sends
  // and the master chain (DCF, low/high cut, master compressor, whose lookahead
  // delays the master relative to the scope). The channel's own AuxA/B receive
  // is already mixed in. Muting a channel (setChannelMask) does not change its
  // own scope (muted channels still deliver, like getChannelLevels()), but a
  // muted channel's aux sends no longer reach other channels, so those scopes
  // can change. Not affected by the AfterTail fade (master only).
  // chStereo[ch] is nullptr when channel ch is off. ALL channels are nullptr
  // when: nothing is open; the sequencer is not playing (before play()); and,
  // in SongEnd::AfterTail, in every render() call after the tail has ended.
  // In the one call during which the tail ends, scope keeps delivering the
  // real signal up to the end of that chunk (the master is zeroed per frame,
  // the scope is not), so that call's content depends on the chunk size.
  // Contract: invoked synchronously on the thread calling render(), during
  // render(); the callback must not call any Player mutator (open, play,
  // setSongEnd, setChannelMask, setChannelScopeCallback, ...). Persists across
  // play()/seek and open(). setChannelScopeCallback itself must not race
  // render(): call it from the render thread or while not rendering.
  // Attaching mid-play: the part of the engine's internal frame (< 128 samples
  // at 44.1 kHz; none on the v0 sub-frame path) that was already rendered without a tap reports nullptr; everything after
  // it is delivered normally.
  void setChannelScopeCallback(ChannelScopeCallback cb, void *user);

  // Canonical v6 V2M buffer for the currently opened song (v0..v6 files are
  // canonicalized on open()). The pointer stays valid until the next open() or
  // destruction. Returns nullptr (and sets *lengthOut = 0 if non-null) if
  // nothing is open.
  const uint8_t *canonicalData(size_t *lengthOut = nullptr) const;

private:
  PlayerImpl *impl_;
  int detectedVersion_;
};

// One-time FP environment self-check (also run by open()): verifies subnormal
// arithmetic is not flushed to zero. Exposed for embedders that want to fail
// fast at startup.
bool fpEnvironmentOk();

} // namespace v2redux

#endif // V2REDUX_H_
