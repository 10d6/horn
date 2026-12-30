// Plays notes with settings given on standard input, for tools/fit_range.py.
//
// Each line: midi breath opening lipHz mass closing swell buzz buzzCentre buzzPeriods ratio seconds (Player.h's Hold).
// Or: L midi loudness ratio seconds, for the settings in Range.h.
// Writes 44.1 kHz floats, one note after another.
#include <cmath>
#include <cstdio>
#include <memory>
#include <vector>

#include "../src/model/Horn.h"

int main() {
  auto player = std::make_unique<horn::Horn>();
  player->prepare(horn::Filters::at(44100));
  char line[1024];
  while (std::fgets(line, sizeof line, stdin)) {
    int midi = 0;
    double loudness = 0, ratio = 1, seconds = 1;
    horn::Hold h;
    player->reset();
    if (std::sscanf(line, "L %d %lf %lf %lf", &midi, &loudness, &ratio, &seconds) == 4) {
      player->start(midi, loudness, ratio);
    } else if (std::sscanf(line, "%d %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf %lf", &midi, &h.breath, &h.opening, &h.lipHz, &h.mass, &h.closing,
                           &h.swell, &h.buzz, &h.buzzCentre, &h.buzzPeriods, &ratio, &seconds) == 12) {
      h.resonanceHz = horn::kBores[midi - horn::kLowestNote].resonanceHz * ratio;
      h.rest = h.opening - h.breath / (h.mass * std::pow(2 * horn::kPi * h.lipHz, 2));
      player->start(midi, h, ratio);
    } else {
      continue;
    }
    const int skip = player->latency(), n = static_cast<int>(seconds * 44100);
    std::vector<float> out(static_cast<std::size_t>(n + skip + horn::Horn::kMaxFrames));
    for (int i = 0; i < n + skip; i += horn::Horn::kMaxFrames) player->render(&out[static_cast<std::size_t>(i)], horn::Horn::kMaxFrames);
    std::fwrite(&out[static_cast<std::size_t>(skip)], sizeof(float), static_cast<std::size_t>(n), stdout);
  }
}
