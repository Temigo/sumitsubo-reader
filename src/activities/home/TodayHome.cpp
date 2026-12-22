#include "TodayHome.h"

#include <FsHelpers.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalStorage.h>
#include <I18n.h>

#include <Epub/BookMetadataCache.h>

#include <algorithm>
#include <ctime>

#include "activities/sumitsubo/SdStore.h"
#include "components/UITheme.h"
#include "components/icons/sumitsuboIcons.h"
#include "components/icons/tabBarIcons.h"
#include "fontIds.h"

namespace {

constexpr int SIDE = 20;      // from the screen's edge to a card
constexpr int GAP = 12;       // between cards
constexpr int PAD = 14;       // inside a card
constexpr int RADIUS = 12;
constexpr int TODAY_H = 190;
constexpr int TILES_H = 100;
constexpr int ICON = 32;
constexpr int SELECT_INSET = 5;  // the selected card is inverted inside its outline, a ring left white

const EpdFontFamily::Style BOLD = EpdFontFamily::BOLD;

// The book card takes what the other two leave; its cover is as tall as the card allows, and
// no wider than leaves the words beside it room.
struct Layout {
  int bookY = 0, bookH = 0, coverH = 0, coverW = 0, tilesY = 0;
};
Layout layoutFor(const GfxRenderer& renderer, const int top, const int bottom) {
  Layout l;
  const int inner = renderer.getScreenWidth() - 2 * SIDE - 2 * PAD;
  l.bookY = top + TODAY_H + GAP;
  const int room = bottom - TILES_H - GAP - l.bookY;
  l.coverH = std::max(120, std::min(room - 2 * PAD, inner * 78 / 100));
  l.coverW = l.coverH * 2 / 3;
  l.bookH = l.coverH + 2 * PAD;
  l.tilesY = l.bookY + l.bookH + GAP;
  return l;
}

std::string upper(std::string s) {
  for (char& c : s)
    if (c >= 'a' && c <= 'z') c = static_cast<char>(c - 'a' + 'A');
  return s;
}

void outline(GfxRenderer& renderer, const int x, const int y, const int w, const int h) {
  renderer.drawRoundedRect(x, y, w, h, 2, RADIUS, true);
}

}  // namespace

int TodayHome::coverHeight(const GfxRenderer& renderer) {
  const auto& metrics = UITheme::getInstance().getMetrics();
  return layoutFor(renderer, metrics.homeTopPadding, renderer.getScreenHeight() - metrics.buttonHintsHeight - 10).coverH;
}

TodayHome::Slot TodayHome::slotAt(const int index) const {
  static constexpr Slot WITH[] = {Slot::Study, Slot::Book, Slot::Library, Slot::Dictionary, Slot::Stats, Slot::Settings};
  static constexpr Slot WITHOUT[] = {Slot::Study, Slot::Library, Slot::Dictionary, Slot::Stats, Slot::Settings};
  const int i = std::clamp(index, 0, count() - 1);
  return hasBook ? WITH[i] : WITHOUT[i];
}

int TodayHome::indexOf(const Slot slot) const {
  for (int i = 0; i < count(); ++i)
    if (slotAt(i) == slot) return i;
  return 0;
}

int TodayHome::hit(const int x, const int y) const {
  for (int i = 0; i < count(); ++i) {
    const Box& b = boxes[static_cast<int>(slotAt(i))];
    if (b.w > 0 && x >= b.x && x < b.x + b.w && y >= b.y && y < b.y + b.h) return i;
  }
  return -1;
}

void TodayHome::load(const std::vector<RecentBook>& recentBooks, const int progressPercent) {
  SdStore store;
  hasDeck = store.size(std::string(sumitsubo::DECK_DIR) + "/deck.ini") > 0;
  sumitsubo::HomeSummary summary;
  summary.load(store);
  // The day, when the clock can be believed; otherwise the day the figures were taken, which
  // Study will ask about when it is opened.
  const time_t now = time(nullptr);
  struct tm tm {};
  localtime_r(&now, &tm);
  const bool trusted = halClock.hasTime() && tm.tm_year + 1900 >= 2026;
  today = summary.on(trusted ? sumitsubo::dayOf(now) : summary.day);

  hasBook = !recentBooks.empty();
  title.clear();
  author.clear();
  chapter.clear();
  coverPath.clear();
  chapterNo = chapterCount = 0;
  progress = progressPercent;
  readable = -1;
  if (!hasBook) return;
  const RecentBook& book = recentBooks[0];
  title = book.title;
  author = book.author;
  coverPath = book.coverBmpPath;
  readable = sumitsubo::bookReadable(store, book.path);
  if (!FsHelpers::hasReflowableBookExtension(book.path)) return;
  // The chapter you are in, from the book's cache alone: where you stopped, and the contents.
  const std::string cachePath = "/.crosspoint/epub_" + std::to_string(std::hash<std::string>{}(book.path));
  HalFile f;
  if (!Storage.openFileForRead("HOME", cachePath + "/progress.bin", f)) return;
  uint8_t data[2];
  const bool got = f.read(data, 2) == 2;
  f.close();
  if (!got) return;
  const int spine = data[0] | (data[1] << 8);
  BookMetadataCache cache(cachePath);
  if (!cache.load() || spine >= cache.getSpineCount()) return;
  const int toc = cache.getSpineEntry(spine).tocIndex;
  if (toc < 0 || toc >= cache.getTocCount()) return;
  chapter = cache.getTocEntry(toc).title;
  chapterNo = toc + 1;
  chapterCount = cache.getTocCount();
}

void TodayHome::drawToday(GfxRenderer& renderer, const Box& b) const {
  const int x = b.x + PAD + 4, w = b.w - 2 * PAD - 8;
  int y = b.y + PAD;
  renderer.drawText(SMALL_FONT_ID, x, y, "TODAY", true, BOLD);
  if (today.streak > 0) {
    const std::string run = today.streak == 1 ? "1 day" : std::to_string(today.streak) + " days in a row";
    renderer.drawText(SMALL_FONT_ID, x + w - renderer.getTextWidth(SMALL_FONT_ID, run.c_str()), y, run.c_str());
  }
  y += renderer.getLineHeight(SMALL_FONT_ID) + 6;

  const int lineY = b.y + b.h - 72;  // the rule above the row of figures
  const int cards = today.due + today.fresh;
  if (!today.known || cards == 0) {
    // No figures for this day, or nothing left to do: words in place of the number.
    const char* head = !hasDeck ? "No deck yet" : today.known ? "Done for today" : "Study";
    const char* sub = !hasDeck          ? "Sync with the desktop program to get your cards."
                      : today.known     ? "Nothing is due. Open Study for more new cards."
                                        : "Open to see today's cards.";
    renderer.drawTextScaled(UI_12_FONT_ID, x, y + 10, head, 448, true, BOLD);
    const auto lines = renderer.wrappedText(UI_10_FONT_ID, sub, w, 2);
    int ly = y + 14 + renderer.getLineHeightScaled(UI_12_FONT_ID, 448);
    for (const auto& line : lines) {
      renderer.drawText(UI_10_FONT_ID, x, ly, line.c_str());
      ly += renderer.getLineHeight(UI_10_FONT_ID);
    }
    return;
  }

  constexpr uint16_t BIG = 704;  // the number: the largest built-in type (as Study's own Today page), two and three quarter times over
  const std::string number = std::to_string(cards);
  const int numberW = renderer.getTextWidthScaled(NOTOSERIF_18_FONT_ID, number.c_str(), BIG, BOLD);
  const int numberH = renderer.getLineHeightScaled(NOTOSERIF_18_FONT_ID, BIG);
  const int numberY = y + (lineY - y - numberH) / 2 - 10;  // the type has more room above its figures than under them
  renderer.drawTextScaled(NOTOSERIF_18_FONT_ID, x, numberY, number.c_str(), BIG, true, BOLD);
  const int tx = x + numberW + 16;
  const int headH = renderer.getLineHeightScaled(UI_12_FONT_ID, 352), subH = renderer.getLineHeight(UI_10_FONT_ID);
  const int ty = y + (lineY - y - headH - subH) / 2 + 2;
  renderer.drawTextScaled(UI_12_FONT_ID, tx, ty, cards == 1 ? "card to study" : "cards to study", 352, true, BOLD);
  std::string sub = std::to_string(today.due) + " due · " + std::to_string(today.fresh) + " new";
  if (today.minutes > 0) sub += " · about " + std::to_string(today.minutes) + " min";
  renderer.drawText(UI_10_FONT_ID, tx, ty + headH, renderer.truncatedText(UI_10_FONT_ID, sub.c_str(), x + w - tx).c_str());

  renderer.drawLine(x, lineY, x + w, lineY, 2, true);
  // By kind when the figures are today's own; otherwise what is known of the day: due and new.
  using sumitsubo::Kind;
  const auto kind = [this](const Kind k) { return today.kinds[static_cast<int>(k)]; };
  struct Cell {
    int n;
    const char* name;
  };
  const Cell byKind[4] = {{kind(Kind::Word) + kind(Kind::Colloc) + kind(Kind::Contrast), "words"},
                          {kind(Kind::Kanji), "kanji"},
                          {kind(Kind::Produce), "say it"},
                          {kind(Kind::Grammar), "grammar"}};
  const Cell byDay[2] = {{today.due, "due"}, {today.fresh, "new"}};
  const Cell* cells = today.exact ? byKind : byDay;
  const int n = today.exact ? 4 : 2;
  for (int i = 0; i < n; ++i) {
    const int cx = x + i * (w / 4);
    renderer.drawText(UI_12_FONT_ID, cx, lineY + 7, std::to_string(cells[i].n).c_str(), true, BOLD);
    renderer.drawText(SMALL_FONT_ID, cx, lineY + 5 + renderer.getLineHeight(UI_12_FONT_ID), cells[i].name);
  }
}

bool TodayHome::drawBook(GfxRenderer& renderer, const Box& b, const bool coverOnFrame) {
  bool fromCard = false;
  if (!hasBook) {
    coverW = coverH = 0;
    renderer.drawText(SMALL_FONT_ID, b.x + PAD + 4, b.y + PAD, "READING", true, BOLD);
    renderer.drawTextScaled(UI_12_FONT_ID, b.x + PAD + 4, b.y + PAD + 30, tr(STR_NO_OPEN_BOOK), 352, true, BOLD);
    renderer.drawText(UI_10_FONT_ID, b.x + PAD + 4, b.y + PAD + 34 + renderer.getLineHeightScaled(UI_12_FONT_ID, 352),
                      "Open the Library to choose one.");
    return false;
  }
  if (!coverOnFrame) {
    bool drawn = false;
    if (!coverPath.empty()) {
      drawn = UITheme::drawCoverThumb(renderer, UITheme::getCoverThumbPath(coverPath, coverH), coverX, coverY, coverH, coverW) > 0;
    }
    if (!drawn) BaseTheme::drawCoverPlaceholder(renderer, Rect{coverX, coverY, coverW, coverH});
    renderer.drawRect(coverX, coverY, coverW, coverH, true);
    fromCard = true;
  }

  const int x = coverX + coverW + 18, w = b.x + b.w - PAD - 4 - x;
  int y = b.y + PAD;
  renderer.drawText(SMALL_FONT_ID, x, y, upper(tr(STR_CONTINUE_READING)).c_str(), true, BOLD);
  y += renderer.getLineHeight(SMALL_FONT_ID) + 8;
  if (renderer.getFontCacheManager()) {
    renderer.prewarmText(UI_12_FONT_ID, title.c_str(), 1 << EpdFontFamily::BOLD);
    renderer.prewarmText(UI_10_FONT_ID, (author + chapter).c_str(), (1 << EpdFontFamily::REGULAR) | (1 << EpdFontFamily::BOLD));
  }
  constexpr uint16_t TITLE = 320;
  // Measured at the menu's size for a narrower column, then drawn larger: the lines fit.
  const auto titleLines = renderer.wrappedText(UI_12_FONT_ID, title.c_str(), w * 256 / TITLE, 3, BOLD);
  for (const auto& line : titleLines) {
    renderer.drawTextScaled(UI_12_FONT_ID, x, y, line.c_str(), TITLE, true, BOLD);
    y += renderer.getLineHeightScaled(UI_12_FONT_ID, TITLE);
  }
  if (!author.empty()) renderer.drawText(UI_10_FONT_ID, x, y + 4, renderer.truncatedText(UI_10_FONT_ID, author.c_str(), w).c_str());

  // From the foot of the card upwards: the figures, the bar, the chapter.
  const int small = renderer.getLineHeight(SMALL_FONT_ID);
  int by = b.y + b.h - PAD - small;
  if (progress >= 0) renderer.drawText(SMALL_FONT_ID, x, by, (std::to_string(progress) + "%").c_str(), true, BOLD);
  if (readable >= 0) {
    const std::string r = std::to_string(readable) + "% readable";
    renderer.drawText(SMALL_FONT_ID, x + w - renderer.getTextWidth(SMALL_FONT_ID, r.c_str()), by, r.c_str());
  }
  if (progress >= 0) {
    by -= 18;
    renderer.drawRoundedRect(x, by, w, 12, 1, 6, true);
    const int filled = std::max(6, (w - 4) * progress / 100);
    renderer.fillRoundedRect(x + 2, by + 2, filled, 8, 4, Color::Black);
  }
  if (!chapter.empty()) {
    const auto lines = renderer.wrappedText(UI_10_FONT_ID, chapter.c_str(), w, 2, BOLD);
    by -= 10 + static_cast<int>(lines.size()) * renderer.getLineHeight(UI_10_FONT_ID);
    int ly = by;
    for (const auto& line : lines) {
      renderer.drawText(UI_10_FONT_ID, x, ly, line.c_str(), true, BOLD);
      ly += renderer.getLineHeight(UI_10_FONT_ID);
    }
    const std::string where = "CHAPTER " + std::to_string(chapterNo) + " OF " + std::to_string(chapterCount);
    renderer.drawText(SMALL_FONT_ID, x, by - small - 2, where.c_str());
  }
  return fromCard;
}

bool TodayHome::draw(GfxRenderer& renderer, const int top, const int bottom, const int selected, const bool coverOnFrame) {
  const int x = SIDE, w = renderer.getScreenWidth() - 2 * SIDE;
  const Layout l = layoutFor(renderer, top, bottom);
  boxes[static_cast<int>(Slot::Study)] = {x, top, w, TODAY_H};
  boxes[static_cast<int>(Slot::Book)] = {x, l.bookY, w, l.bookH};
  coverX = x + PAD;
  coverY = l.bookY + PAD;
  coverW = l.coverW;
  coverH = l.coverH;
  const int tileW = (w - 3 * (GAP - 2)) / 4;
  static constexpr Slot TILES[4] = {Slot::Library, Slot::Dictionary, Slot::Stats, Slot::Settings};
  for (int i = 0; i < 4; ++i) boxes[static_cast<int>(TILES[i])] = {x + i * (tileW + GAP - 2), l.tilesY, tileW, TILES_H};

  const Box& tb = boxes[static_cast<int>(Slot::Study)];
  outline(renderer, tb.x, tb.y, tb.w, tb.h);
  drawToday(renderer, tb);

  const Box& bb = boxes[static_cast<int>(Slot::Book)];
  outline(renderer, bb.x, bb.y, bb.w, bb.h);
  const bool fromCard = drawBook(renderer, bb, coverOnFrame);

  const uint8_t* const icons[4] = {LibraryTabIcon, DictionaryTabIcon, StatsIcon, SettingsTabIcon};
  const char* const names[4] = {tr(STR_LIBRARY), "Dictionary", tr(STR_STATS), tr(STR_SETTINGS_TITLE)};
  for (int i = 0; i < 4; ++i) {
    const Box& t = boxes[static_cast<int>(TILES[i])];
    outline(renderer, t.x, t.y, t.w, t.h);
    renderer.drawIcon(icons[i], t.x + (t.w - ICON) / 2, t.y + 20, ICON);
    // On a narrow screen a long name takes the smaller type before it is cut short.
    const int font = renderer.getTextWidth(UI_10_FONT_ID, names[i]) <= t.w - 12 ? UI_10_FONT_ID : SMALL_FONT_ID;
    const std::string name = renderer.truncatedText(font, names[i], t.w - 12);
    renderer.drawText(font, t.x + (t.w - renderer.getTextWidth(font, name.c_str())) / 2, t.y + 20 + ICON + 10, name.c_str());
  }

  // The selected card: inverted inside its outline. A book's cover is turned back, so that it
  // stays a picture.
  const Slot sel = slotAt(selected);
  const Box& s = boxes[static_cast<int>(sel)];
  renderer.invertRect(s.x + SELECT_INSET, s.y + SELECT_INSET, s.w - 2 * SELECT_INSET, s.h - 2 * SELECT_INSET);
  if (sel == Slot::Book && hasBook) renderer.invertRect(coverX, coverY, coverW, coverH);
  return fromCard;
}
