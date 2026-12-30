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
  int note = 60;                // the fingering: the nearest semitone to the key's pitch
  float velocity = 0;
  float sampleRate = 48000;
};

struct FrenchHorn : Synth {
  Param dynamics, velLoudness, attack, velAttack, slur, release;
  Param settling, speed, spread, wander, grain;

  void defineParams(ParamBuilder& b) override {
    dynamics = b.add("dynamics").name("Dynamics").range(0, 100).def(50).unit("%").smoothing(30).modulatable().group("Playing")
                .cc(1).cc(2).cc(11);   // mod wheel, breath, expression
    velLoudness = b.add("dynamics.vel").name("Velocity to Loudness").range(0, 100).def(50).unit("%").group("Playing");
    attack = b.add("attack").name("Attack").range(0, 100).def(50).unit("%").group("Playing");
    velAttack = b.add("attack.vel").name("Velocity to Attack").range(0, 100).def(50).unit("%").group("Playing");
    slur = b.add("slur").name("Slur").range(0.01, 0.06).def(0.02).unit("s").group("Playing");
    release = b.add("release").name("Release").range(0.06, 0.8).log().def(0.2).unit("s").group("Playing");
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
  note = static_cast<int>(std::lround(s.pitch));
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
  const double loudness = 2 * std::pow(std::max(knob, 0.f), std::exp2(-bend));

  // Scales, A4, bend, vibrato: the tube a little shorter or longer than the fingering's.
  const double ratio = ctx.pitchHz() / (440 * std::exp2((note - 69) / 12.0));

  const bool inRange = note >= horn::kLowestNote && note <= horn::kHighestNote;
  if (waiting && slurred && inRange && playing >= 0 && instruments[static_cast<std::size_t>(playing)].horn.blowing()) {
    waiting = false;
    auto& now = instruments[static_cast<std::size_t>(playing)].horn;
    now.slur(note, loudness, ratio, ctx.get(synth.slur));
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
      now.horn.reset();
      now.horn.start(note, loudness, ratio, style, static_cast<std::uint32_t>(rng().uniform() * 2147483648.0));
      now.gain = kOutputPerPascal;
      now.fade = 0;
    }
  } else if (playing >= 0) {
    auto& now = instruments[static_cast<std::size_t>(playing)].horn;
    now.set(loudness, ratio, out.frames);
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
