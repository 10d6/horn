// French Horn: the synthkit side. The horn itself is in src/model/.
#include <synthkit/synth.h>

#include <array>
#include <cmath>

#include "model/Glissando.h"
#include "model/Horn.h"
#include "model/Mics.h"

using namespace sk;

struct FrenchHorn;

// One player. There is no kit envelope: the lips and the breath shape the note.
//
// In Legato, a note played while another is held is slurred to: the same lips on
// the same horn, moving on. Any other note is tongued, on a horn of its own while
// the last one rings out, so nothing clicks. With Glide it goes there by way of the
// tube's natural notes.
struct Player : Voice {
  Player(FrenchHorn& s, int n) : synth(s), chair(n) {}

  void prepare(const PrepareInfo& info) override;
  void start(const NoteOn& n, const StartInfo& s) override;
  void release() override { held = false; sinceRelease = 0; }
  void render(VoiceContext& ctx, Buffer& out) override;
  void renderPart(VoiceContext& ctx, Buffer& out, int from, int frames);
  bool active() const override;

  FrenchHorn& synth;

  struct Instrument {
    horn::Horn horn;
    float level = 0;            // see outputLevel()
    float gain = 0, fade = 0;   // fade: how much the gain drops per sample, once replaced
  };
  std::array<Instrument, 3> instruments;
  int playing = -1;             // which one has the note
  bool held = false, waiting = false, slurred = false;
  bool fresh = false;           // the note hasn't been looked at yet
  const int chair;              // which of the synth's voices this is: in Poly each is another player
  // Players aren't machines: with `player.loose` each has a tuning, a strength and a sense of time of
  // their own, and no two notes are quite alike.
  int lag = 0, elapsed = 0, sinceRelease = 0;      // samples: how late this note comes (and ends), and how long ago the keys moved
  double tuning = 0, stronger = 0, faster = 1;     // semitones; of loudness; of the vibrato's rate
  double nextTuning = 0;
  double sounded = 60;          // the pitch last given to the horn
  double pitch = 60;            // the kit's: with bend, glide and modulation, semitones from A = 440
  double key = 60, aim = 60;    // the last note's own pitch, and the new one's
  double off = 0;               // what bend and modulation add to it
  bool gliding = false;
  double still = 0;             // s since the glide last moved
  double left = 0;              // of what the pitch still has to move once the glide is over
  horn::Glissando glissando;
  float velocity = 0;
  horn::Vibrato vibrato;        // goes on through a slur; a tongued note begins it again
  float touched = 0;            // the aftertouch, smoothed
  float sampleRate = 48000;
};

struct FrenchHorn : Synth {
  Param dynamics, velLoudness, attack, velAttack, slur, release, hand, tongue;
  Param vibDepth, vibTouch, vibRate, vibDelay;
  Param settling, speed, spread, wander, grain, air, player, loose;
  Param micOn, micAngle, micHeight, micDistance, micWidth, sway, seat;
  Param roomOn, space, amount, decay, damping, predelay;
  Param eqOn, eqHp, eqHpSlope, eqLp, eqLpSlope, eqFreq[dsp::kEqBands], eqGain[dsp::kEqBands], eqQ[dsp::kEqBands];

  void defineParams(ParamBuilder& b) override {
    dynamics = b.add("dynamics").name("Dynamics").range(0, 100).def(50).unit("%").smoothing(30).modulatable().group("Playing")
                .cc(1).cc(2).cc(11);   // mod wheel, breath, expression
    velLoudness = b.add("dynamics.vel").name("Velocity to Loudness").range(0, 100).def(50).unit("%").group("Playing");
    attack = b.add("attack").name("Attack").range(0, 100).def(50).unit("%").group("Playing");
    velAttack = b.add("attack.vel").name("Velocity to Attack").range(0, 100).def(50).unit("%").group("Playing");
    slur = b.add("slur").name("Slur").range(0.01, 0.06).def(0.02).unit("s").group("Playing");
    release = b.add("release").name("Release").range(0.06, 0.8).log().def(0.2).unit("s").group("Playing");
    hand = b.add("hand").name("Hand").range(0, 100).def(0).unit("%").smoothing(30).modulatable().group("Playing").cc(4);   // foot controller
    tongue = b.add("tongue").name("Tongue Every Note").toggle().def(0).group("Playing");
    vibDepth = b.add("vib.depth").name("Vibrato Depth").range(0, 40).def(0).unit("ct").modulatable().group("Vibrato");
    vibTouch = b.add("vib.touch").name("Aftertouch to Vibrato").range(0, 40).def(20).unit("ct").group("Vibrato");
    vibRate = b.add("vib.rate").name("Vibrato Rate").range(3, 8).def(5.2).unit("Hz").modulatable().group("Vibrato");
    vibDelay = b.add("vib.delay").name("Vibrato Delay").range(0, 2).def(0.3).unit("s").group("Vibrato");
    settling = b.add("settle.amount").name("Settling").range(0, 150).def(50).unit("%").group("Player");
    speed = b.add("settle.speed").name("Settling Speed").range(0.25, 4).log().def(1).unit("x").group("Player");
    spread = b.add("settle.spread").name("Settling Variation").range(0, 100).def(25).unit("%").group("Player");
    wander = b.add("wander").name("Wander").range(0, 3).def(1).unit("ct").modulatable().group("Player");
    grain = b.add("grain").name("Grain").range(0, 10).def(3).unit("ct").modulatable().group("Player");
    air = b.add("air").name("Breath Noise").range(0, 300).def(100).unit("%").modulatable().group("Player");
    player = b.add("player").name("Player").choices({"1", "2", "3", "4", "5", "6", "7", "8"}).def(0).group("Player");
    loose = b.add("player.loose").name("Looseness").range(0, 100).def(0).unit("%").group("Player");
    micOn = b.add("mic.on").name("Mics On").toggle().def(1).group("Mics");
    micAngle = b.add("mic.angle").name("Mic Angle").range(-180, 180).def(-90).unit("°").smoothing(30).modulatable().group("Mics");
    micHeight = b.add("mic.elevation").name("Mic Elevation").range(-30, 90).def(10).unit("°").smoothing(30).modulatable().group("Mics");
    micDistance = b.add("mic.distance").name("Mic Distance").range(horn::Mics::kNearest, horn::Mics::kFarthest).log().def(1.5).unit("m").smoothing(30).modulatable().group("Mics");
    micWidth = b.add("mic.width").name("Stereo Width").range(0, 100).def(50).unit("%").group("Mics");
    sway = b.add("mic.sway").name("Sway").range(0, 100).def(30).unit("%").group("Mics");
    seat = b.add("mic.seat").name("Seat").range(-5, 5).def(0).unit("m").smoothing(30).group("Mics");
    roomOn = b.add("room.on").name("Room On").toggle().def(1).group("Room");
    std::vector<std::string> spaces;
    for (const auto& r : dsp::kReverbSpaces) spaces.emplace_back(r.name);
    space = b.add("room.space").name("Space").choices(spaces).def(2).group("Room");
    amount = b.add("room.amount").name("Room Amount").range(0, 100).def(30).unit("%").modulatable().group("Room").cc(91);
    decay = b.add("room.decay").name("Room Decay").range(0.25, 4).log().def(1).unit("x").group("Room");
    damping = b.add("room.damping").name("Room Damping").range(0, 100).def(50).unit("%").group("Room");
    predelay = b.add("room.predelay").name("Room Pre-delay").range(0, 100).def(15).unit("ms").group("Room");

    const std::vector<std::string> slopes(std::begin(dsp::kEqSlopeNames), std::end(dsp::kEqSlopeNames));
    eqOn = b.add("eq.on").name("EQ On").toggle().def(0).group("EQ");
    eqHp = b.add("eq.hp").name("EQ High-pass").range(20, 5000).log().def(20).unit("Hz").group("EQ");
    eqHpSlope = b.add("eq.hp.slope").name("EQ High-pass Slope").choices(slopes).def(1).group("EQ");
    eqLp = b.add("eq.lp").name("EQ Low-pass").range(100, 20000).log().def(20000).unit("Hz").group("EQ");
    eqLpSlope = b.add("eq.lp.slope").name("EQ Low-pass Slope").choices(slopes).def(1).group("EQ");
    const struct { const char *id, *name; float hz; } bands[dsp::kEqBands] = {{"low", "Low", 200}, {"mid", "Mid", 1000}, {"high", "High", 3500}};
    for (std::size_t k = 0; k < dsp::kEqBands; ++k) {
      const std::string id = std::string("eq.") + bands[k].id, name = std::string("EQ ") + bands[k].name;
      eqFreq[k] = b.add(id + ".freq").name(name + " Frequency").range(20, 20000).log().def(bands[k].hz).unit("Hz").group("EQ");
      eqGain[k] = b.add(id + ".gain").name(name + " Gain").range(-18, 18).def(0).unit("dB").group("EQ");
      eqQ[k] = b.add(id + ".q").name(name + " Q").range(0.3, 12).log().def(1).group("EQ");
    }
  }

  std::unique_ptr<Voice> makeVoice() override { return std::make_unique<Player>(*this, chairs++); }
  int chairs = 0;

  void processEvents(EventContext& ctx) override;

  void prepare(const PrepareInfo& info) override;
  void processGlobal(GlobalContext& ctx, Buffer& io) override;

  dsp::Reverb reverb;
  dsp::Eq eq;
  dsp::FxSwitch roomFx, eqFx;
  horn::Mics mics;
  dsp::FxSwitch micFx;
  float makeUp = 1;        // for the mics' place, smoothed
  double swayed = 0;       // s, for the sway
  float crowd = 1;         // the gain for so many players at once, smoothed
};

// Sound pressure at 1.5 m to the output. A real horn has some 16 dB from pp to ff, and as
// recorded a comfortable line sits far below other instruments. So all of it is raised, and
// ff a little less: one loud note peaks just under full scale.
static float outputLevel(double loudness) {
  const double db = -3.5 - 4.5 * std::clamp(loudness - 1, 0.0, 1.0);
  return static_cast<float>(std::pow(10, db / 20));
}
static constexpr float kHandOver = 0.04f;   // s: how long a replaced note takes to go

void Player::prepare(const PrepareInfo& info) {
  sampleRate = static_cast<float>(info.sampleRate);
  const auto& filters = horn::Filters::at(info.sampleRate);
  for (auto& i : instruments) {
    i.horn.prepare(filters);
    i.gain = i.fade = 0;
  }
  playing = -1;
  held = waiting = fresh = false;
  tuning = nextTuning = stronger = 0;
  lag = 0;
  faster = 1;
}

// A number for a player, much the same as a normal one, always the same for the same player.
static double trait(int player, int which) {
  horn::Random r;
  r.seed(static_cast<std::uint32_t>(player * 101 + which * 7919 + 13));
  r.uniform();
  return std::clamp(static_cast<double>(r.normal()), -1.5, 1.5);
}

// The note begins in render(), where the parameters can be read.
void Player::start(const NoteOn& n, const StartInfo& s) {
  velocity = n.vel;
  slurred = s.legato;
  fresh = true;
  elapsed = 0;
  aim = s.pitch;
  held = waiting = true;
}

bool Player::active() const {
  if (waiting) return true;
  for (auto& i : instruments)
    if (i.gain > 0 && i.horn.sounding()) return true;
  return false;
}

void Player::render(VoiceContext& ctx, Buffer& out) {
  if (fresh) {   // who plays it, and how
    fresh = false;
    if (ctx.on(synth.tongue)) slurred = false;
    const double much = ctx.get(synth.loose) / 100;
    const int who = ctx.choice(synth.player) + chair;
    const auto chance = [this] { return std::clamp(std::sqrt(-2 * std::log(rng().uniform() + 1e-9)) * std::cos(6.2831853 * rng().uniform()), -2.0, 2.0); };
    if (much > 0) {
      for (int i = 0; i < ctx.choice(synth.player) * 7; ++i) rng().uniform();   // the kit gives every part of a multi the same chances
      nextTuning = much * (0.07 * trait(who, 1) + 0.04 * chance());
      lag = static_cast<int>(std::clamp(much * (0.018 + 0.008 * trait(who, 2) + 0.009 * chance()), 0.0, 0.04) * sampleRate);
      stronger = much * (0.12 * trait(who, 3) + 0.05 * chance());
      faster = 1 + 0.08 * much * trait(who, 4);
    } else {
      nextTuning = stronger = 0;
      lag = 0;
      faster = 1;
    }
  }

  // A late player's note starts and ends on its own sample, wherever the blocks fall.
  for (int from = 0; from < out.frames;) {
    int n = out.frames - from;
    if (waiting && elapsed < lag) n = std::min(n, lag - elapsed);
    if (!held && sinceRelease < lag) n = std::min(n, lag - sinceRelease);
    renderPart(ctx, out, from, n);
    from += n;
  }
}

void Player::renderPart(VoiceContext& ctx, Buffer& out, int from, int frames) {
  const double seconds = frames / sampleRate;
  // Velocity bends the dynamics knob's travel, so its ends stay pp and ff.
  const float touch = velocity - 0.63f;   // 80 of 127 changes nothing
  const float knob = ctx.get(synth.dynamics) / 100, bend = 9 * touch * ctx.get(synth.velLoudness) / 100;
  touched += (ctx.aftertouch() - touched) * (1 - std::exp(-frames / (0.05f * sampleRate)));
  vibrato.advance(frames, sampleRate, ctx.get(synth.vibDepth) + touched * ctx.get(synth.vibTouch), ctx.get(synth.vibRate) * faster, ctx.get(synth.vibDelay),
                  playing < 0 ? 0 : instruments[static_cast<std::size_t>(playing)].horn.pullReach());
  const double loudness = std::clamp(2 * std::pow(std::max(knob, 0.f), std::exp2(-bend)) + stronger, 0.0, 2.0);

  const double hand = ctx.get(synth.hand) / 100;

  // Scales, A4, bend, glide and modulation, all in one.
  const double last = pitch;
  pitch = 69 + 12 * std::log2(ctx.pitchHz() / 440);
  const bool late = waiting && elapsed < lag;   // the key is down, but this player isn't there yet
  if (waiting && elapsed == 0) {
    // With Glide the pitch is still where it was, though the key has changed.
    gliding = std::abs(pitch - last) < 0.5 && std::abs(aim - key) >= 0.5;
    if (gliding) glissando.start(pitch - off, aim, !slurred);
    key = aim;
    still = left = 0;
  }
  elapsed = std::min(elapsed + frames, 1 << 24);
  if (!late && waiting) tuning = nextTuning;
  bool step = false;
  if (gliding && !late) {
    step = glissando.advance(pitch - off, seconds);
    still = waiting || (pitch - last) * (key - (pitch - off)) > 0 ? 0 : still + seconds;
    if (glissando.last() && !step && (std::abs(pitch - off - key) < 0.02 || still > 0.03)) {
      gliding = false;
      left = key + off - pitch;
    }
  }
  if (!gliding) {
    off = pitch - key;
    left *= std::exp(-seconds / 0.03);
  }
  const double sounding = late ? sounded : (gliding ? glissando.note() + off : pitch + left) + tuning;
  sounded = sounding;
  const bool inRange = sounding > horn::kLowestNote - 0.5 && sounding < horn::kHighestNote + 0.5;

  if (late) {
    if (playing >= 0) {
      auto& now = instruments[static_cast<std::size_t>(playing)].horn;
      now.set(loudness, sounding, frames);
      now.pull(vibrato.cents(), frames);
    }
  } else if (waiting && slurred && playing >= 0 && instruments[static_cast<std::size_t>(playing)].horn.blowing() &&
      (inRange || gliding)) {
    waiting = false;
    auto& now = instruments[static_cast<std::size_t>(playing)].horn;
    now.setHand(hand);
    if (gliding && !step) now.set(loudness, sounding, frames);
    else now.slur(sounding, loudness, ctx.get(synth.slur));
    now.setUnsteadiness(ctx.get(synth.wander), ctx.get(synth.grain));
    now.setAir(ctx.get(synth.air) / 100);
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
      style.air = ctx.get(synth.air) / 100;
      const auto seed = static_cast<std::uint32_t>(rng().uniform() * 2147483648.0) + static_cast<std::uint32_t>(ctx.choice(synth.player)) * 2654435761u;
      vibrato.start(sampleRate, seed + 1, ctx.get(synth.loose) > 0);
      now.horn.reset();
      now.horn.setHand(hand);
      now.horn.start(sounding, loudness, style, seed);
      now.gain = 1;
      now.level = outputLevel(loudness);
      now.fade = 0;
    }
  } else if (playing >= 0) {
    auto& now = instruments[static_cast<std::size_t>(playing)].horn;
    now.setHand(hand);
    if (step) now.slur(sounding, loudness, ctx.get(synth.slur));
    else now.set(loudness, sounding, frames);
    now.pull(vibrato.cents(), frames);
    now.setUnsteadiness(ctx.get(synth.wander), ctx.get(synth.grain));
    now.setAir(ctx.get(synth.air) / 100);
  }
  if (!held && !waiting && sinceRelease >= lag && playing >= 0) instruments[static_cast<std::size_t>(playing)].horn.stop(ctx.get(synth.release));
  if (!held) sinceRelease = std::min(sinceRelease + frames, 1 << 24);

  for (auto& i : instruments) {
    if (i.gain <= 0 || !i.horn.sounding()) continue;
    float sound[horn::Horn::kMaxFrames];
    i.horn.render(sound, frames);
    const bool current = playing >= 0 && &i == &instruments[static_cast<std::size_t>(playing)];
    const float step = current ? (outputLevel(loudness) - i.level) / static_cast<float>(frames) : 0;
    for (int k = 0; k < frames; ++k) {
      i.level += step;
      out.add(from + k, sound[k] * i.gain * i.level);
      if (i.fade > 0) i.gain = std::max(0.f, i.gain - i.fade);
    }
  }
}

// The keys below the horn's range set a control each (synth.json has their names).
void FrenchHorn::processEvents(EventContext& ctx) {
  for (auto& e : ctx.in()) {
    if (!e.keyswitch) {
      ctx.out(e);
      continue;
    }
    if (!e.isNoteOn()) continue;
    switch (e.note) {
      case 24: ctx.setParam(hand, 0); break;
      case 25: ctx.setParam(hand, 60); break;
      case 26: ctx.setParam(hand, 100); break;
      case 27: ctx.setParam(tongue, 0); break;
      case 28: ctx.setParam(tongue, 1); break;
      case 29: ctx.setParam(attack, 15); break;
      case 30: ctx.setParam(attack, 50); break;
      case 31: ctx.setParam(attack, 90); break;
      default: break;
    }
  }
}

void FrenchHorn::prepare(const PrepareInfo& info) {
  reverb.prepare(info.sampleRate);
  eq.prepare(info.sampleRate);
  roomFx.prepare(info.sampleRate);
  eqFx.prepare(info.sampleRate);
  mics.prepare(info.sampleRate);
  micFx.prepare(info.sampleRate);
  makeUp = 1;
  swayed = 0;
  crowd = 1;
}

// The room hears the bell from every side at once, and that is the horn as the model has it.
// The microphones hear it from one (model/Mics.h), so behind the bell or far off there is more room.
static constexpr float kWet = 0.4f;          // at 100 % the room is about as loud as the horn; the amount is squared
// The room's power against the horn's at 1.5 m, at 100 % (measured, a line in each space, and a third more, as its peaks stand out).
static constexpr float kRoomPower[] = {1.9f, 1.4f, 2.1f, 1.2f, 1.5f};

void FrenchHorn::processGlobal(GlobalContext& ctx, Buffer& io) {
  const int n = std::min(io.frames, kControlBlock);
  const float rate = static_cast<float>(ctx.sampleRate());

  // Several players add up. Each gives way a little (2 dB for every doubling), so that chords don't hit the limiter.
  const float goal = std::pow(10.f, -2 * std::log2(static_cast<float>(std::max(ctx.activeVoices(), 1))) / 20);
  const float follow = 1 - std::exp(-1 / (0.05f * rate));
  for (int i = 0; i < n; ++i) {
    crowd += (goal - crowd) * follow;
    io.left[i] *= crowd;
    io.right[i] *= crowd;
  }

  eqFx.set(ctx.on(eqOn) && !ctx.fxBypassed());
  if (eqFx.stopped()) eq.reset();
  if (eqFx.active()) {
    dsp::Eq::Settings st;
    st.lowCutHz = ctx.get(eqHp);
    st.lowCutSlope = ctx.choice(eqHpSlope);
    st.highCutHz = ctx.get(eqLp);
    st.highCutSlope = ctx.choice(eqLpSlope);
    for (std::size_t k = 0; k < dsp::kEqBands; ++k) st.band[k] = {ctx.get(eqFreq[k]), ctx.get(eqGain[k]), ctx.get(eqQ[k])};
    float dryL[kControlBlock], dryR[kControlBlock];
    std::copy(io.left, io.left + n, dryL);
    std::copy(io.right, io.right + n, dryR);
    eq.process(st, io.left, io.right, n);
    for (int i = 0; i < n; ++i) {
      const float g = eqFx.next();
      io.left[i] = dryL[i] + (io.left[i] - dryL[i]) * g;
      io.right[i] = dryR[i] + (io.right[i] - dryR[i]) * g;
    }
  }

  // In a multi with a room of its own, that one hears the bell.
  const bool shared = ctx.bus().shared, wanted = ctx.on(roomOn) && !ctx.fxBypassed();
  if (shared) {
    Buffer send = ctx.send();
    for (int i = 0; i < n; ++i) send.add(i, io.left[i] * makeUp, io.right[i] * makeUp);
  }
  roomFx.set(wanted);
  micFx.set(ctx.on(micOn));
  float inL[kControlBlock], inR[kControlBlock], wetL[kControlBlock], wetR[kControlBlock], gain[kControlBlock];
  const Ramp mix = ctx.ramp(amount);
  // With nobody playing the room rings out and then rests, costing nothing.
  const bool anyone = ctx.activeVoices() > 0 || eqFx.active();
  bool on = false;
  for (int i = 0; i < n; ++i) {
    const float m = std::max(mix.at(i), 0.f) * 0.01f;
    gain[i] = kWet * m * m * roomFx.next();
    on = on || (gain[i] > 0 && !shared && anyone);
    inL[i] = on ? io.left[i] : 0;
    inR[i] = on ? io.right[i] : 0;
  }

  // The microphones, and a hand on the fader: wherever they are, the whole is about as loud.
  float up = 1;
  if (micFx.stopped()) mics.reset();
  if (micFx.active()) {
    // The player isn't still: a few slow swings that never line up.
    swayed += n / static_cast<double>(rate);
    const double when = swayed + 17.3 * ctx.choice(player);
    const double much = ctx.get(sway) / 100 * 8;   // degrees
    horn::Mics::Place p;
    p.angle = ctx.get(micAngle);
    p.height = ctx.get(micHeight);
    p.distance = ctx.get(micDistance);
    p.spacing = ctx.get(micWidth) / 100;
    p.seat = ctx.get(seat);
    p.turn = much * (0.6 * std::sin(1.13 * when) + 0.4 * std::sin(2.71 * when + 1));
    p.tilt = 0.5 * much * (0.6 * std::sin(0.83 * when + 2) + 0.4 * std::sin(2.09 * when));
    const float direct = static_cast<float>(mics.place(p)), room = (shared ? ctx.bus().wetGain : gain[n - 1]) / kWet;
    const float behind = kRoomPower[static_cast<std::size_t>(ctx.choice(space))] * room * room;
    up = std::min(std::sqrt((1 + behind) / (direct + behind)), 4.f);   // at most 12 dB: the peaks of a far room would clip
    float one[kControlBlock], left[kControlBlock], right[kControlBlock];
    for (int i = 0; i < n; ++i) one[i] = 0.5f * (io.left[i] + io.right[i]);
    mics.process(one, left, right, n);
    for (int i = 0; i < n; ++i) {
      const float w = micFx.next();
      io.left[i] += (left[i] - io.left[i]) * w;
      io.right[i] += (right[i] - io.right[i]) * w;
    }
  }
  const dsp::Reverb::Settings st{ctx.choice(space), ctx.get(decay), 1, ctx.get(damping), ctx.get(predelay), 0, 60, 12000, on};
  const bool ringing = reverb.process(st, inL, inR, wetL, wetR, n);
  for (int i = 0; i < n; ++i) {
    makeUp += (up - makeUp) * follow;
    io.left[i] = makeUp * (io.left[i] + (ringing ? gain[i] * wetL[i] : 0));
    io.right[i] = makeUp * (io.right[i] + (ringing ? gain[i] * wetR[i] : 0));
  }
}

SK_SYNTH(FrenchHorn)
