// Plays the horn model on its own, for tests and measurements:
//
//   horn_play OUT.f32 RATE "35:2 41:1:1.5 60:0.5" [GAP]     notes as midi:loudness[:seconds]
//   horn_play --lips OUT.f64 MIDI LOUDNESS SECONDS          mouthpiece pressure and lip opening, in turn, at 176.4 kHz
//
// Loudness: 0 pp, 1 mf, 2 ff. The output is pressure in Pa at 1.5 m.
#include <chrono>
#include <cstdio>
#include <cstdlib>
#include <cstring>
#include <memory>
#include <sstream>
#include <string>
#include <vector>

#include "../src/model/Horn.h"

int main(int argc, char** argv) {
  if (argc == 6 && !std::strcmp(argv[1], "--lips")) {
    const horn::Bore& bore = horn::kBores[std::atoi(argv[3]) - horn::kLowestNote];
    horn::Lips lips;
    horn::Note note;
    lips.setRate(176400);
    note.setRate(176400);
    lips.setBore(bore);
    note.start(horn::holdFor(bore, std::atof(argv[4])));
    lips.rest(note.now());
    std::FILE* f = std::fopen(argv[2], "wb");
    for (int i = 0; i < std::atof(argv[5]) * 176400; ++i) {
      lips.step(note.now());
      note.advance();
      const double v[2] = {lips.pressure, lips.opening};
      std::fwrite(v, sizeof v, 1, f);
    }
    std::fclose(f);
    return 0;
  }
  if (argc < 4) { std::puts("see the top of tools/play.cpp"); return 2; }
  const double rate = std::atof(argv[2]), gap = argc > 4 ? std::atof(argv[4]) : 0.05;
  const auto t0 = std::chrono::steady_clock::now();
  auto filters = std::make_unique<horn::Filters>();
  filters->prepare(rate);
  auto player = std::make_unique<horn::Horn>();
  player->prepare(*filters);
  const auto t1 = std::chrono::steady_clock::now();
  std::vector<float> all;
  std::istringstream notes(argv[3]);
  for (std::string n; notes >> n;) {
    int midi = 60;
    double loudness = 1, seconds = 1.2;
    std::sscanf(n.c_str(), "%d:%lf:%lf", &midi, &loudness, &seconds);
    player->reset();
    player->start(midi, loudness);
    const int total = static_cast<int>((seconds + 0.25) * rate), off = static_cast<int>(seconds * rate);
    for (int i = 0; i < total; i += horn::Horn::kMaxFrames) {
      if (i >= off && player->blowing()) player->stop();
      float block[horn::Horn::kMaxFrames];
      player->render(block, horn::Horn::kMaxFrames);
      all.insert(all.end(), block, block + horn::Horn::kMaxFrames);
    }
    all.insert(all.end(), static_cast<std::size_t>(gap * rate), 0.f);
  }
  const std::chrono::duration<double> setup = t1 - t0, play = std::chrono::steady_clock::now() - t1;
  std::FILE* f = std::fopen(argv[1], "wb");
  std::fwrite(all.data(), sizeof(float), all.size(), f);
  std::fclose(f);
  std::printf("set up in %.0f ms, played at %.0fx real time, delay %d samples\n", setup.count() * 1000, all.size() / rate / play.count(), player->latency());
  return 0;
}
