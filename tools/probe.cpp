// Plays notes with settings given on standard input, for tools/fit_range.py.
//
// Each line: midi breath opening lipHz mass closing swell buzz buzzCentre buzzPeriods ratio seconds (Player.h's Hold).
// Or: L midi loudness ratio seconds, for the settings in Range.h.
// Or: S midi to loudness slurSeconds [hand [handAfter]], for a slur after 0.6 s of 1.3, with the start tongued and nothing random.
//     The hand is in the bell from the start, and moves to handAfter with the slur.
// Or: H midi loudness hand seconds, with the hand in the bell (0 to 1).
// Or: V midi loudness cents seconds, with the lips swinging that far each way (their own cents), 5.2 times a second.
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
    int to = 0;
    double slur = 0.02, swing = 0, hand = 0, handAfter = -1;
    horn::Hold h;
    player->reset();
    player->setHand(0);
    if (std::sscanf(line, "S %d %d %lf %lf %lf %lf", &midi, &to, &loudness, &slur, &hand, &handAfter) >= 4) {
      if (handAfter < 0) handAfter = hand;
      player->setHand(hand);
      player->start(static_cast<double>(midi), loudness);
      seconds = 1.3;
    } else if (std::sscanf(line, "H %d %lf %lf %lf", &midi, &loudness, &hand, &seconds) == 4) {
      player->setHand(hand);
      player->start(static_cast<double>(midi), loudness);
    } else if (std::sscanf(line, "V %d %lf %lf %lf", &midi, &loudness, &swing, &seconds) == 4) {
      player->start(static_cast<double>(midi), loudness);
    } else if (std::sscanf(line, "L %d %lf %lf %lf", &midi, &loudness, &ratio, &seconds) == 4) {
      player->start(midi + 12 * std::log2(ratio), loudness, {}, 1, midi);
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
    for (int i = 0; i < n + skip; i += horn::Horn::kMaxFrames) {
      if (to && i / horn::Horn::kMaxFrames == static_cast<int>(0.6 * 44100 + skip) / horn::Horn::kMaxFrames) {
        player->setHand(handAfter);
        player->slur(to, loudness, slur);
      }
      if (swing != 0) player->setEmbouchure(swing * std::sin(2 * horn::kPi * 5.2 * i / 44100), horn::Horn::kMaxFrames);
      player->render(&out[static_cast<std::size_t>(i)], horn::Horn::kMaxFrames);
    }
    std::fwrite(&out[static_cast<std::size_t>(skip)], sizeof(float), static_cast<std::size_t>(n), stdout);
  }
}
