#pragma once
// Touch for the Sumitsubo screens, which are drawn by hand for six buttons. On a reader with a
// touch screen and fewer buttons (the Seeed Sticky has Confirm and the two page buttons), what is
// drawn says where it can be tapped: the labels along the foot stand for their buttons, and rows,
// keys and cards for themselves. On a reader without touch nothing is recorded.
//
// A screen records its zones while it draws (under the render lock) and the loop looks a tap up
// (under the same lock). A zone added later lies on top.

#include <cstdint>
#include <vector>

namespace sumitsubo {

class TapZones {
 public:
  enum Kind : uint8_t { Press, Hold, Item };  // a button's short press, its long press, or a thing on the screen
  struct Zone {
    int16_t x, y, w, h;
    uint8_t kind;
    uint8_t group;  // Press, Hold: the button. Item: what kind of thing, the screen's own numbering
    int16_t index;  // Item: which one
  };

  bool enabled = false;

  void clear() { zones_.clear(); }
  void add(const int x, const int y, const int w, const int h, const Kind kind, const int group, const int index = 0) {
    if (!enabled || w <= 0 || h <= 0) return;
    zones_.push_back({static_cast<int16_t>(x), static_cast<int16_t>(y), static_cast<int16_t>(w), static_cast<int16_t>(h), static_cast<uint8_t>(kind),
                      static_cast<uint8_t>(group), static_cast<int16_t>(index)});
  }
  bool at(const int x, const int y, Zone& out) const {
    for (auto it = zones_.rbegin(); it != zones_.rend(); ++it)
      if (x >= it->x && x < it->x + it->w && y >= it->y && y < it->y + it->h) {
        out = *it;
        return true;
      }
    return false;
  }

 private:
  std::vector<Zone> zones_;
};

}  // namespace sumitsubo
