#include "sequencer.hpp"

namespace rma3 {

uint32_t Sequencer::count() const { return mel_->count + (lead_.ms ? 1 : 0); }

const Note& Sequencer::note(uint32_t i) const {
  if (lead_.ms) return i == 0 ? lead_ : mel_->notes[i - 1];
  return mel_->notes[i];
}

void Sequencer::start(uint8_t sound, uint32_t now_ms, uint16_t lead_ms) {
  const Melody& m = melody(sound);
  if (m.count == 0) {
    stop();
    return;
  }
  mel_ = &m;
  lead_ = Note{static_cast<uint16_t>(lead_ms ? m.notes[0].hz / 2 : 0), lead_ms};
  idx_ = 0;
  note_start_ = now_ms;
  playing_ = true;
  tick(now_ms);
}

void Sequencer::stop() {
  playing_ = false;
  mel_ = nullptr;
  hz_ = 0;
}

void Sequencer::tick(uint32_t now_ms) {
  if (!playing_) return;
  // Wrap-safe elapsed time; skip any notes that finished while we were away.
  while (idx_ < count() && now_ms - note_start_ >= note(idx_).ms) {
    note_start_ += note(idx_).ms;
    ++idx_;
  }
  if (idx_ >= count()) {
    stop();
    return;
  }
  const Note& n = note(idx_);
  uint32_t into = now_ms - note_start_;
  hz_ = (into + kGapMs < n.ms) ? n.hz : 0;
}

}  // namespace rma3
