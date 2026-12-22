#pragma once
// Sumitsubo: the "Today" home layout. The day's cards first, then the one book you are reading,
// then the four other places as tiles. Browse Files and File Transfer are under Settings.
//
// It holds only what it draws: a few numbers and strings gathered once when Home opens. The
// day's cards come from the small file Study leaves (lib/Sumitsubo/Home.h), never from the deck.
#include <Home.h>

#include <string>
#include <vector>

#include "RecentBook.h"

class GfxRenderer;

class TodayHome {
 public:
  enum class Slot : uint8_t { Study, Book, Library, Dictionary, Stats, Settings };

  // Gather what the screen shows. progressPercent: of the book, -1 when not known.
  void load(const std::vector<RecentBook>& recentBooks, int progressPercent);
  // The text whose characters the screen needs besides title and author (the chapter's title).
  const std::string& extraText() const { return chapter; }

  int count() const { return hasBook ? 6 : 5; }
  Slot slotAt(int index) const;
  int indexOf(Slot slot) const;
  // The index of the slot under a point of the last frame drawn, -1 for none.
  int hit(int x, int y) const;

  // The height cover thumbnails are generated at for this screen: they are drawn as they are.
  static int coverHeight(const GfxRenderer& renderer);
  // Where the cover is drawn (set by draw): what Home keeps a copy of between frames.
  int coverX = 0, coverY = 0, coverW = 0, coverH = 0;

  // Draws everything but the header band and the button hints. coverOnFrame: the cover is already
  // there (Home put its copy back), so the card on the SD is not read again. Returns true when a
  // cover was drawn from the card this time, for Home to copy.
  bool draw(GfxRenderer& renderer, int top, int bottom, int selected, bool coverOnFrame);

 private:
  struct Box {
    int x = 0, y = 0, w = 0, h = 0;
  };
  Box boxes[6];
  sumitsubo::HomeSummary::View today;
  bool hasDeck = false, hasBook = false;
  std::string title, author, chapter, coverPath;
  int chapterNo = 0, chapterCount = 0;
  int progress = -1, readable = -1;

  void drawToday(GfxRenderer& renderer, const Box& b) const;
  bool drawBook(GfxRenderer& renderer, const Box& b, bool coverOnFrame);
};
