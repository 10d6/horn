// French Horn: the synthkit side. The horn itself is in src/model/.
#include <synthkit/synth.h>

#include <array>
#include <cmath>

#include "model/Horn.h"

using namespace sk;

struct FrenchHorn;

// One player. There is no kit envelope: the lips and the breath shape the note.
//
// In Legato, a note played while another is held is slurred to: the same lips on
// the same horn, moving on. Any other note is tongued, on a horn of its own while
// the last one rings out, so nothing clicks.
struct Player : Voice {
  explicit Player(FrenchHorn& s) : synth(s) {}

  void prepare(const PrepareInfo& info) override;
  void start(const NoteOn& n, const StartInfo& s) override;
  void release() override { held = false; }
  void render(VoiceContext& ctx, Buffer& out) override;
  bool active() const override;

  FrenchHorn& synth;

  struct Instrument {
    horn::Horn horn;
    float gain = 0, fade = 0;   // fade: how much the gain drops per sample, once replaced
  };
  std::array<Instrument, 3> instruments;
  int playing = -1;             // which one has the note
  bool held = false, waiting = false, slurred = false;
  double pitch = 60;            // what the horn was last asked for, semitones from A = 440
  float velocity = 0;
  horn::Vibrato vibrato;        // goes on through a slur; a tongued note begins it again
  float touched = 0;            // the aftertouch, smoothed
  float sampleRate = 48000;
};

struct FrenchHorn : Synth {
  Param dynamics, velLoudness, attack, velAttack, slur, release;
  Param vibDepth, vibTouch, vibRate, vibDelay;
  Param settling, speed, spread, wander, grain;

  void defineParams(ParamBuilder& b) override {
    dynamics = b.add("dynamics").name("Dynamics").range(0, 100).def(50).unit("%").smoothing(30).modulatable().group("Playing")
                .cc(1).cc(2).cc(11);   // mod wheel, breath, expression
    velLoudness = b.add("dynamics.vel").name("Velocity to Loudness").range(0, 100).def(50).unit("%").group("Playing");
    attack = b.add("attack").name("Attack").range(0, 100).def(50).unit("%").group("Playing");
    velAttack = b.add("attack.vel").name("Velocity to Attack").range(0, 100).def(50).unit("%").group("Playing");
    slur = b.add("slur").name("Slur").range(0.01, 0.06).def(0.02).unit("s").group("Playing");
    release = b.add("release").name("Release").range(0.06, 0.8).log().def(0.2).unit("s").group("Playing");
    vibDepth = b.add("vib.depth").name("Vibrato Depth").range(0, 60).def(0).unit("ct").modulatable().group("Vibrato");
    vibTouch = b.add("vib.touch").name("Aftertouch to Vibrato").range(0, 60).def(20).unit("ct").group("Vibrato");
    vibRate = b.add("vib.rate").name("Vibrato Rate").range(3, 8).def(5.2).unit("Hz").modulatable().group("Vibrato");
    vibDelay = b.add("vib.delay").name("Vibrato Delay").range(0, 2).def(0.3).unit("s").group("Vibrato");
    settling = b.add("settle.amount").name("Settling").range(0, 150).def(50).unit("%").group("Player");
    speed = b.add("settle.speed").name("Settling Speed").range(0.25, 4).log().def(1).unit("x").group("Player");
    spread = b.add("settle.spread").name("Settling Variation").range(0, 100).def(25).unit("%").group("Player");
    wander = b.add("wander").name("Wander").range(0, 6).def(1).unit("ct").modulatable().group("Player");
    grain = b.add("grain").name("Grain").range(0, 10).def(3).unit("ct").modulatable().group("Player");
  }

  std::unique_ptr<Voice> makeVoice() override { return std::make_unique<Player>(*this); }
};

// Sound pressure at 1.5 m to the output: a loud note peaks about -6 dBFS.
static constexpr float kOutputPerPascal = 0.2f;
static constexpr float kHandOver = 0.04f;   // s: how long a replaced note takes to go

void Player::prepare(const PrepareInfo& info) {
  sampleRate = static_cast<float>(info.sampleRate);
  const auto& filters = horn::Filters::at(info.sampleRate);
  for (auto& i : instruments) {
    i.horn.prepare(filters);
    i.gain = i.fade = 0;
  }
  playing = -1;
  held = waiting = false;
}

// The note begins in render(), where the parameters can be read.
void Player::start(const NoteOn& n, const StartInfo& s) {
  velocity = n.vel;
  slurred = s.legato;
  held = waiting = true;
}

bool Player::active() const {
  if (waiting) return true;
  for (auto& i : instruments)
    if (i.gain > 0 && i.horn.sounding()) return true;
  return false;
}

void Player::render(VoiceContext& ctx, Buffer& out) {
  // Velocity bends the dynamics knob's travel, so its ends stay pp and ff.
  const float touch = velocity - 0.63f;   // 80 of 127 changes nothing
  const float knob = ctx.get(synth.dynamics) / 100, bend = 9 * touch * ctx.get(synth.velLoudness) / 100;
  touched += (ctx.aftertouch() - touched) * (1 - std::exp(-out.frames / (0.05f * sampleRate)));
  vibrato.advance(out.frames, sampleRate, ctx.get(synth.vibDepth) + touched * ctx.get(synth.vibTouch), ctx.get(synth.vibRate), ctx.get(synth.vibDelay));
  const double loudness = vibrato.loudness() + 2 * std::pow(std::max(knob, 0.f), std::exp2(-bend));

  // Scales, A4, bend, glide and modulation, all in one. Then the vibrato, which moves only what sounds.
  const double last = pitch;
  pitch = 69 + 12 * std::log2(ctx.pitchHz() / 440);
  const double sounding = pitch + vibrato.semitones();
  const bool inRange = pitch > horn::kLowestNote - 0.5 && pitch < horn::kHighestNote + 0.5;

  if (waiting && slurred && playing >= 0 && instruments[static_cast<std::size_t>(playing)].horn.blowing() &&
      (inRange || std::abs(pitch - last) < 0.5)) {
    waiting = false;
    auto& now = instruments[static_cast<std::size_t>(playing)].horn;
    // With Glide the pitch hasn't jumped: the horn slides there by itself.
    if (std::abs(pitch - last) < 0.5) now.set(loudness, sounding, out.frames);
    else now.slur(sounding, loudness, ctx.get(synth.slur));
    now.setUnsteadiness(ctx.get(synth.wander), ctx.get(synth.grain));
  } else if (waiting) {
    waiting = false;
    if (playing >= 0) {   // the last note gives way
      auto& last = instruments[static_cast<std::size_t>(playing)];
      last.horn.stop(0.1);
      last.fade = last.gain / (kHandOver * sampleRate);
    }
    playing = -1;
    if (inRange) {
      int free = 0;       // an idle horn, else the quietest
      for (int i = 1; i < static_cast<int>(instruments.size()); ++i) {
        const auto level = [this](int k) { auto& x = instruments[static_cast<std::size_t>(k)]; return x.horn.sounding() ? x.gain : -1.f; };
        if (level(i) < level(free)) free = i;
      }
      playing = free;
      auto& now = instruments[static_cast<std::size_t>(free)];
      horn::Style style;
      style.attack = ctx.get(synth.attack) / 100 + 1.35f * touch * ctx.get(synth.velAttack) / 100;
      style.settling = ctx.get(synth.settling) / 100;
      style.speed = ctx.get(synth.speed);
      style.spread = ctx.get(synth.spread) / 100;
      style.wander = ctx.get(synth.wander);
      style.grain = ctx.get(synth.grain);
      const auto seed = static_cast<std::uint32_t>(rng().uniform() * 2147483648.0);
      vibrato.start(sampleRate, seed + 1);
      now.horn.reset();
      now.horn.start(pitch, loudness, style, seed);
      now.gain = kOutputPerPascal;
      now.fade = 0;
    }
  } else if (playing >= 0) {
    auto& now = instruments[static_cast<std::size_t>(playing)].horn;
    now.set(loudness, sounding, out.frames);
    now.setUnsteadiness(ctx.get(synth.wander), ctx.get(synth.grain));
  }
  if (!held && playing >= 0) instruments[static_cast<std::size_t>(playing)].horn.stop(ctx.get(synth.release));

  for (auto& i : instruments) {
    if (i.gain <= 0 || !i.horn.sounding()) continue;
    float sound[horn::Horn::kMaxFrames];
    i.horn.render(sound, out.frames);
    for (int k = 0; k < out.frames; ++k) {
      out.add(k, sound[k] * i.gain);
      if (i.fade > 0) i.gain = std::max(0.f, i.gain - i.fade);
    }
  }
}

SK_SYNTH(FrenchHorn)
