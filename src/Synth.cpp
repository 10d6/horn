// French Horn: the synthkit side. The horn itself is in src/model/.
//
// Until the model is wired in (docs/PLAN.md, PR 3) this plays a plain
// placeholder tone, so that the page, the plugins and CI have something to run.
#include <synthkit/synth.h>

#include "model/Tables.h"

using namespace sk;

struct FrenchHorn;

// One player with one horn. There is no kit envelope: in the finished synth the
// lips and the breath shape the note.
struct Player : Voice {
  explicit Player(FrenchHorn& s) : synth(s) {}

  void prepare(const PrepareInfo& info) override {
    osc.prepare(static_cast<float>(info.sampleRate));
    osc.setWave(dsp::Osc::Wave::Triangle);
    level.prepare(static_cast<float>(info.sampleRate), 15);
  }
  void start(const NoteOn& n, const StartInfo& s) override {
    // From B1 to F5, like the model; other keys are silent.
    const bool inRange = n.note >= horn::kLowestNote && n.note <= horn::kHighestNote;
    if (!s.sounding) { osc.reset(0); level.reset(0); }
    if (!s.legato) loudness = 0.05f + 0.25f * n.vel;
    level.setTarget(inRange ? loudness : 0.f);
  }
  void release() override { level.setTarget(0); }
  void render(VoiceContext& ctx, Buffer& out) override {
    osc.setFreq(static_cast<float>(ctx.pitchHz()));
    for (int i = 0; i < out.frames; ++i) out.add(i, osc.next() * level.next());
  }
  bool active() const override { return level.target() > 0 || level.value() > 1e-5f; }

  FrenchHorn& synth;
  dsp::Osc osc;
  dsp::Smoother level;
  float loudness = 0;
};

struct FrenchHorn : Synth {
  void defineParams(ParamBuilder&) override {}
  std::unique_ptr<Voice> makeVoice() override { return std::make_unique<Player>(*this); }
};

SK_SYNTH(FrenchHorn)
