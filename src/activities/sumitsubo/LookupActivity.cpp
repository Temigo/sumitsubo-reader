#include "LookupActivity.h"

#include <Arduino.h>
#include <DictIndex.h>
#include <GfxRenderer.h>
#include <ReaderLink.h>

#include <algorithm>

#include "SdCardFontSystem.h"
#include "activities/reader/DictionaryDefinitionActivity.h"
#include "activities/reader/JapaneseNestedLookup.h"
#include "activities/util/KeyboardEntryActivity.h"
#include "components/UITheme.h"
#include "fontIds.h"
#include "util/CjkScript.h"
#include "util/SentenceMining.h"

using sumitsubo::lookup::Match;
using Button = MappedInputManager::Button;

namespace {
constexpr int SIDE = 24;
constexpr int HEADER_H = 44;
constexpr int SIDE_LINE_H = 30;
constexpr int FOOT_H = 52;
constexpr int KEY_H = 50;
constexpr int WORD_H = 50;
constexpr int COLS = 10, ROWS = 6;  // five rows of kana and a row of keys that act
constexpr unsigned long LONG_MS = 700;
constexpr int KANA_FONT = NOTOSERIF_18_FONT_ID;
constexpr int WORD_FONT = NOTOSERIF_18_FONT_ID;
constexpr int READ_FONT = NOTOSERIF_16_FONT_ID;
constexpr int TEXT_FONT = UI_12_FONT_ID;
constexpr int NOTE_FONT = UI_10_FONT_ID;
constexpr int TINY_FONT = SMALL_FONT_ID;
constexpr const char* LIST_FILE = "/sumitsubo/lookup/list.txt";  // the list last chosen
const Button BUTTONS[6] = {Button::Back, Button::Confirm, Button::Left, Button::Right, Button::Up, Button::Down};
enum { B_BACK, B_CONFIRM, B_LEFT, B_RIGHT, B_UP, B_DOWN };
enum { T_KEY, T_WORD, T_LIST, T_PART, T_KANJI };  // what can be tapped besides the buttons' labels

// The fifty sounds, a column per consonant as in a kana table; "" is a gap.
const char* const KANA[5][COLS] = {
    {"あ", "か", "さ", "た", "な", "は", "ま", "や", "ら", "わ"},
    {"い", "き", "し", "ち", "に", "ひ", "み", "", "り", "を"},
    {"う", "く", "す", "つ", "ぬ", "ふ", "む", "ゆ", "る", "ん"},
    {"え", "け", "せ", "て", "ね", "へ", "め", "", "れ", "ー"},
    {"お", "こ", "そ", "と", "の", "ほ", "も", "よ", "ろ", ""},
};
// The last row: five keys, two columns wide each.
enum { K_VOICED, K_SMALL, K_DELETE, K_CLEAR, K_PARTS, K_LIST, K_COUNT };
const char* const ACTIONS[K_COUNT] = {"゛゜", "小", "Delete", "Clear", "Parts", "List"};
// The page of parts: a grid of small pictures, and under it the kanji that have the chosen ones.
// The kanji picked: itself, its two rows of readings, its meanings, its level.
int infoHeight(const GfxRenderer& r) { return 10 + 2 * (r.getLineHeight(READ_FONT) + 2) + 30 + 26; }
constexpr int PART_ROWS = 6, FOUND_COLS = 10, FOUND_ROWS = 2;
}  // namespace

void LookupActivity::onEnter() {
  Activity::onEnter();
  taps.enabled = mappedInput.hasTouch();
  sdFontSystem.setCjkFallbackNeeded(renderer, CjkScript::Japanese);
  sdFontSystem.ensureLoaded(renderer);
  sdFontSystem.ensureWordLookupFallback(renderer, READ_FONT, 16);
  sdFontSystem.ensureWordLookupFallback(renderer, WORD_FONT, 18);
  DictIndex::setLanguageFolder(DictIndex::installedFolderFor(cjk::dictFolderFor("ja", CjkScript::Japanese)));
  lists = sumitsubo::lookup::lists(store);
  std::string kept;
  store.read(LIST_FILE, kept);
  while (!kept.empty() && (kept.back() == '\n' || kept.back() == '\r')) kept.pop_back();
  list = kept.empty() ? lists.front() : kept;
  if (std::find(lists.begin(), lists.end(), list) == lists.end()) lists.push_back(list);  // one made here, not yet synced
  parts.open(store);
  find();
  requestUpdate();
}

void LookupActivity::onExit() {
  sdFontSystem.releaseWordLookupFallback(renderer);
  sdFontSystem.setCjkFallbackNeeded(renderer, CjkScript::None);
  Activity::onExit();
}

int LookupActivity::wordRows() const {
  if (!picked.empty()) return std::max(1, (renderer.getScreenHeight() - FOOT_H - SIDE_LINE_H - 4 - (HEADER_H + infoHeight(renderer) + 44)) / WORD_H);
  const int top = HEADER_H + 62 + ROWS * KEY_H + 12, bottom = renderer.getScreenHeight() - FOOT_H - SIDE_LINE_H - 4;
  return std::max(1, (bottom - top) / WORD_H);
}

// What is listed for the kana typed so far: the matches, or with nothing typed the words last opened.
void LookupActivity::find() {
  if (!picked.empty()) {  // the words written with the kanji picked
    haveIndex = sumitsubo::lookup::wordsWith(store, picked, page * static_cast<size_t>(wordRows()), static_cast<size_t>(wordRows()), words, more);
    wordCursor = std::min(wordCursor, std::max(0, static_cast<int>(words.size()) - 1));
    return;
  }
  if (query.empty()) {
    words = sumitsubo::lookup::recent(store);
    more = false;
    page = 0;
    haveIndex = store.size(sumitsubo::lookup::READINGS_FILE) > 0;
  } else {
    haveIndex = sumitsubo::lookup::search(store, query, page * static_cast<size_t>(wordRows()), static_cast<size_t>(wordRows()), words, more);
  }
  wordCursor = std::min(wordCursor, std::max(0, static_cast<int>(words.size()) - 1));
}

void LookupActivity::type(const char* kana) {
  if (!*kana || query.size() >= 60) return;
  query += kana;
  page = 0;
  wordCursor = 0;
  note.clear();
  find();
}

// The kanji that have every part chosen, a screenful at a time.
void LookupActivity::findKanji() {
  found.clear();
  foundTotal = 0;
  if (!chosen.empty()) parts.kanjiWith(chosen, foundPage * FOUND_COLS * FOUND_ROWS, FOUND_COLS * FOUND_ROWS, found, foundTotal);
  kanjiCursor = std::min(kanjiCursor, std::max(0, static_cast<int>(found.size()) - 1));
}

// The kanji itself to the word list, with no word around it. The desktop makes its card.
void LookupActivity::saveKanji() {
  if (sumitsubo::link::inStudy(store, picked)) {
    note = "Already in Study.";
    return;
  }
  sentencemining::Card card;
  card.word = picked;
  const std::string& r = !info.kuns.empty() ? info.kuns : info.ons;
  for (const char c : r.substr(0, r.find(' ')))
    if (c != '.' && c != '-') card.reading += c;  // く.べる: the dot only marks where the kana after the kanji begin
  card.sentence = "<b>" + picked + "</b>";
  card.definition = haveInfo ? info.meaning : std::string();
  card.book = list;
  card.dictionary = "KANJIDIC2";
  card.date = sentencemining::today();
  switch (sentencemining::saveOnce(card, sentencemining::JAPANESE, true)) {
    case sentencemining::SaveResult::Saved:
      note = "Saved to " + list + ". In Study after the next sync.";
      break;
    case sentencemining::SaveResult::AlreadySaved:
      note = "Already saved.";
      break;
    default:
      note = "Could not save it.";
  }
}

void LookupActivity::pickList(const std::string& name) {
  list = name;
  if (std::find(lists.begin(), lists.end(), list) == lists.end()) lists.push_back(list);
  store.write(LIST_FILE, list + "\n");
}

void LookupActivity::newList() {
  auto keyboard = makeUniqueNoThrow<KeyboardEntryActivity>(renderer, mappedInput, "Name of the new list", "", 40, InputType::Text);
  if (!keyboard) return;
  startActivityForResult(std::move(keyboard), [this](const ActivityResult& result) {
    for (auto& t : pressedAt) t = 0;
    if (!result.isCancelled) {
      std::string name = std::get<KeyboardResult>(result.data).text;
      while (!name.empty() && name.back() == ' ') name.pop_back();
      while (!name.empty() && name.front() == ' ') name.erase(name.begin());
      for (auto& c : name)
        if (c == '\t' || c == '\n' || c == ',' || c == '"') c = ' ';  // it becomes a field of the saved-words file
      if (!name.empty()) pickList(name);
    }
    focus = Focus::Keys;
    requestUpdate();
  });
}

// The word's entry, in Matcha's definition panel. Saving there files it under the list.
void LookupActivity::open(const Match& m) {
  std::vector<DictionaryDefinitionActivity::Entry> entries;
  StrId failure = StrId::STR_NONE_OPT;
  if (!DictIndex::isAvailable()) {
    note = "The reader's dictionary is not on the card. Run sumitsubo card-setup.";
    return;
  }
  if (!japanese_nested::lookup(nullptr, m.form.c_str(), entries, failure) || entries.empty()) {
    note = "The reader's dictionary has no entry for " + m.form + ".";
    return;
  }
  auto& entry = entries.front();
  auto& card = entry.draft.card;
  card.word = entry.headword;
  card.reading = entry.reading.empty() ? m.reading : entry.reading;
  card.sentence = "<b>" + entry.headword + "</b>";  // no sentence on paper: the word stands for it
  card.definition = entry.definition;
  card.book = list;
  card.dictionary = entry.dictName;
  entry.draft.language = sentencemining::JAPANESE;
  sumitsubo::lookup::remember(store, m);
  auto panel = makeUniqueNoThrow<DictionaryDefinitionActivity>(renderer, mappedInput, std::move(entries));
  if (!panel) {
    note = "Not enough memory to show the entry.";
    return;
  }
  panel->setNestedLookup({nullptr, &japanese_nested::lookup});
  startActivityForResult(std::move(panel), [this](const ActivityResult&) {
    for (auto& t : pressedAt) t = 0;
    if (query.empty()) find();  // the word just opened leads the recent ones
    requestUpdate();
  });
}

void LookupActivity::loop() {
  bool shortPress[6] = {}, longPress[6] = {};
  bool any = false;
  for (int i = 0; i < 6; ++i) {
    if (mappedInput.wasPressed(BUTTONS[i])) {
      pressedAt[i] = millis();
      longFired[i] = false;
    }
    if (mappedInput.isPressed(BUTTONS[i]) && pressedAt[i] && !longFired[i] && millis() - pressedAt[i] >= LONG_MS) {
      longFired[i] = true;
      longPress[i] = true;
    }
    if (mappedInput.wasReleased(BUTTONS[i])) {
      shortPress[i] = pressedAt[i] && !longFired[i];
      pressedAt[i] = 0;
    }
    any |= shortPress[i] || longPress[i];
  }
  // A tap, where there is a touch screen: a label along the foot is that button; a key, a word, a
  // part or a kanji is itself, as if moved to and pressed.
  int tx = 0, ty = 0;
  sumitsubo::TapZones::Zone z{};
  bool tapped = false;
  if (taps.enabled && mappedInput.wasScreenTapped(tx, ty)) {
    RenderLock look;
    tapped = taps.at(tx, ty, z);
  }
  if (tapped && z.kind == sumitsubo::TapZones::Press) shortPress[z.group] = true;
  if (tapped && z.kind == sumitsubo::TapZones::Hold) longPress[z.group] = true;
  if (!any && !tapped) return;
  RenderLock lock;
  if (tapped && z.kind == sumitsubo::TapZones::Item) {
    switch (z.group) {
      case T_KEY:
        focus = Focus::Keys;
        keyRow = z.index / COLS;
        keyCol = z.index % COLS;
        break;
      case T_WORD:
        focus = Focus::Words;
        wordCursor = z.index;
        break;
      case T_LIST:
        listCursor = z.index;
        break;
      case T_PART:
        focus = Focus::Parts;
        partCursor = z.index;
        break;
      case T_KANJI:
        focus = Focus::Kanji;
        kanjiCursor = z.index;
        break;
      default:
        break;
    }
    shortPress[B_CONFIRM] = true;
  }
  if (longPress[B_BACK]) {
    lock.unlock();
    onGoHome(HomeMenuItem::DICTIONARY);
    return;
  }
  const int n = static_cast<int>(words.size());
  switch (focus) {
    case Focus::Keys: {
      const int cols = keyRow == ROWS - 1 ? K_COUNT : COLS;
      if (shortPress[B_LEFT]) keyCol = (keyCol + cols - 1) % cols;
      if (shortPress[B_RIGHT]) keyCol = (keyCol + 1) % cols;
      if (shortPress[B_UP] && keyRow > 0) {
        if (keyRow == ROWS - 1) keyCol = std::min(COLS - 1, keyCol * COLS / K_COUNT);  // from a wide key to the kana above it
        --keyRow;
      }
      if (shortPress[B_DOWN]) {
        if (keyRow < ROWS - 2) {
          ++keyRow;
        } else if (keyRow == ROWS - 2) {
          ++keyRow;
          keyCol = std::min(static_cast<int>(K_COUNT) - 1, keyCol * K_COUNT / COLS);
        } else if (n) {  // below the keys: the words
          focus = Focus::Words;
          wordCursor = 0;
        }
      }
      if (shortPress[B_BACK]) {
        if (query.empty()) {
          lock.unlock();
          onGoHome(HomeMenuItem::DICTIONARY);
          return;
        }
        query = sumitsubo::lookup::withoutLast(query);
        page = 0;
        note.clear();
        find();
      }
      if (shortPress[B_CONFIRM]) {
        if (keyRow < ROWS - 1) {
          type(KANA[keyRow][keyCol]);
        } else {
          note.clear();
          switch (keyCol) {
            case K_VOICED: query = sumitsubo::lookup::voiced(query); break;
            case K_SMALL: query = sumitsubo::lookup::small(query); break;
            case K_DELETE: query = sumitsubo::lookup::withoutLast(query); break;
            case K_CLEAR: query.clear(); break;
            case K_PARTS:
              if (parts.ready()) {
                focus = Focus::Parts;
              } else {
                note = "No kanji parts on the card yet. On the desktop: sumitsubo setup, then sync.";
              }
              break;
            case K_LIST:
              focus = Focus::Lists;
              listCursor = static_cast<int>(std::find(lists.begin(), lists.end(), list) - lists.begin());
              break;
            default: break;
          }
          page = 0;
          wordCursor = 0;
          if (keyCol != K_LIST && keyCol != K_PARTS) find();
        }
      }
      break;
    }
    case Focus::Parts: {
      const int count = parts.count(), rows = (count + COLS - 1) / COLS;
      int row = partCursor / COLS, col = partCursor % COLS;
      if (shortPress[B_LEFT]) col = (col + COLS - 1) % COLS;
      if (shortPress[B_RIGHT]) col = (col + 1) % COLS;
      if (shortPress[B_UP] && row > 0) --row;
      if (shortPress[B_DOWN]) {
        if (row + 1 < rows) ++row;
        else if (!found.empty()) focus = Focus::Kanji;
      }
      partCursor = std::min(count - 1, row * COLS + col);
      if (partCursor / COLS < partTop) partTop = partCursor / COLS;
      if (partCursor / COLS >= partTop + PART_ROWS) partTop = partCursor / COLS - PART_ROWS + 1;
      if (shortPress[B_CONFIRM]) {  // choose it, or let it go
        const auto it = std::find(chosen.begin(), chosen.end(), partCursor);
        if (it != chosen.end()) chosen.erase(it);
        else if (chosen.size() < 8) chosen.push_back(partCursor);
        foundPage = 0;
        kanjiCursor = 0;
        findKanji();
      }
      if (longPress[B_CONFIRM] && !found.empty()) focus = Focus::Kanji;  // on to the kanji found
      if (shortPress[B_BACK]) {
        if (chosen.empty()) {
          focus = Focus::Keys;
        } else {
          chosen.pop_back();
          foundPage = 0;
          findKanji();
        }
      }
      break;
    }
    case Focus::Kanji: {
      const int shown = static_cast<int>(found.size());
      const size_t per = FOUND_COLS * FOUND_ROWS;
      if (shortPress[B_BACK] || !shown) focus = Focus::Parts;
      if (shortPress[B_LEFT] && kanjiCursor > 0) --kanjiCursor;
      if (shortPress[B_RIGHT] && kanjiCursor + 1 < shown) ++kanjiCursor;
      if (shortPress[B_UP]) {
        if (kanjiCursor >= FOUND_COLS) {
          kanjiCursor -= FOUND_COLS;
        } else if (foundPage > 0) {
          --foundPage;
          findKanji();
        } else {
          focus = Focus::Parts;
        }
      }
      if (shortPress[B_DOWN]) {
        if (kanjiCursor + FOUND_COLS < shown) {
          kanjiCursor += FOUND_COLS;
        } else if ((foundPage + 1) * per < foundTotal) {
          ++foundPage;
          kanjiCursor = 0;
          findKanji();
        }
      }
      if (shortPress[B_CONFIRM] && kanjiCursor < shown) {  // its words
        picked = sumitsubo::lookup::utf8(found[static_cast<size_t>(kanjiCursor)]);
        haveInfo = sumitsubo::lookup::kanjiInfo(store, picked, info);
        page = 0;
        wordCursor = 0;
        note.clear();
        find();
        focus = Focus::Words;
      }
      break;
    }
    case Focus::Words:
      if (shortPress[B_BACK]) {
        if (picked.empty()) {
          focus = Focus::Keys;
        } else {  // back to the kanji found
          picked.clear();
          page = 0;
          find();
          focus = Focus::Kanji;
        }
        break;
      }
      if (shortPress[B_UP]) {
        if (wordCursor > 0) {
          --wordCursor;
        } else if (page > 0) {
          --page;
          find();
          wordCursor = std::max(0, static_cast<int>(words.size()) - 1);
        } else if (picked.empty()) {
          focus = Focus::Keys;
        }
      }
      if (shortPress[B_DOWN]) {
        if (wordCursor + 1 < n) {
          ++wordCursor;
        } else if (more) {
          ++page;
          wordCursor = 0;
          find();
        }
      }
      if (shortPress[B_LEFT] && !picked.empty()) saveKanji();
      if ((shortPress[B_CONFIRM] || shortPress[B_RIGHT]) && wordCursor < n) {
        const Match chosen = words[static_cast<size_t>(wordCursor)];
        lock.unlock();
        open(chosen);
      }
      break;
    case Focus::Lists: {
      const int count = static_cast<int>(lists.size()) + 1;  // and "A new list..."
      if (shortPress[B_BACK]) focus = Focus::Keys;
      if (shortPress[B_UP] && listCursor > 0) --listCursor;
      if (shortPress[B_DOWN] && listCursor + 1 < count) ++listCursor;
      if (shortPress[B_CONFIRM]) {
        if (listCursor < static_cast<int>(lists.size())) {
          pickList(lists[static_cast<size_t>(listCursor)]);
          focus = Focus::Keys;
        } else {
          lock.unlock();
          newList();
          return;
        }
      }
      break;
    }
  }
  requestUpdate();
}

void LookupActivity::drawHeader() const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int w = renderer.getScreenWidth();
  renderer.drawText(NOTE_FONT, SIDE, 12, "DICTIONARY", true, EpdFontFamily::BOLD);
  const int bw = renderer.getTextWidth(SMALL_FONT_ID, "100%") + metrics.batteryWidth + 14;
  GUI.drawBatteryLeft(renderer, Rect{w - SIDE - bw, 14, metrics.batteryWidth, metrics.batteryHeight}, true);
  renderer.fillRect(0, HEADER_H - 2, w, 2);
}

void LookupActivity::drawFooter(const char* back, const char* confirm, const char* left, const char* right, const char* side) const {
  const int w = renderer.getScreenWidth(), h = renderer.getScreenHeight();
  const int top = h - FOOT_H;
  if (side && *side) {
    const int y = top - SIDE_LINE_H;
    renderer.drawLine(0, y, w, y);
    renderer.drawText(TINY_FONT, SIDE, y + 6, "Side Up / Down");
    const int sx = SIDE + renderer.getTextWidth(TINY_FONT, "Side Up / Down") + 8;
    renderer.drawText(NOTE_FONT, sx, y + 3, renderer.truncatedText(NOTE_FONT, side, w - SIDE - sx, EpdFontFamily::BOLD).c_str(), true, EpdFontFamily::BOLD);
  }
  renderer.fillRect(0, top, w, 2);
  const char* const names[4] = {"Back", "Confirm", "Left", "Right"};
  const char* const actions[4] = {back, confirm, left, right};
  const int cell = w / 4;
  for (int i = 0; i < 4; ++i) {
    const int x = i * cell;
    if (i) renderer.drawLine(x, top, x, h);
    const int nw = renderer.getTextWidth(TINY_FONT, names[i]);
    renderer.drawText(TINY_FONT, x + (cell - nw) / 2, top + 6, names[i]);
    if (!actions[i] || !*actions[i]) continue;
    taps.add(x, top, cell, FOOT_H, sumitsubo::TapZones::Press, i);
    const int aw = renderer.getTextWidth(NOTE_FONT, actions[i], EpdFontFamily::BOLD);
    renderer.drawText(NOTE_FONT, x + (cell - aw) / 2, top + 22, actions[i], true, EpdFontFamily::BOLD);
  }
}

// The parts kanji are made of, in order of strokes; the chosen ones framed; under them the kanji
// that have all of those.
void LookupActivity::drawParts() {
  const int W = renderer.getScreenWidth(), H = renderer.getScreenHeight(), w = W - 2 * SIDE;
  const int px = parts.pictureSize(), count = parts.count();
  const int PART_CELL = std::min(48, w / COLS);  // ten across, on the narrower screens too
  int y = HEADER_H + 8;
  sumitsubo::lookup::Parts::Part at;
  parts.part(partCursor, at);
  const std::string where = chosen.empty() ? "Pick the parts you see." : std::to_string(chosen.size()) + (chosen.size() == 1 ? " part" : " parts") + " chosen";
  renderer.drawText(TEXT_FONT, SIDE, y + 6, where.c_str());
  const std::string strokes = std::to_string(at.strokes) + (at.strokes == 1 ? " stroke" : " strokes");
  renderer.drawText(NOTE_FONT, SIDE + w - renderer.getTextWidth(NOTE_FONT, strokes.c_str()), y + 10, strokes.c_str());
  y = HEADER_H + 46;
  renderer.drawLine(SIDE, y, SIDE + w, y);
  y += 6;
  const int first = partTop * COLS, n = std::min(count - first, PART_ROWS * COLS);
  std::vector<uint8_t> pics;
  parts.pictures(first, n, pics);
  const int each = px * px / 8;
  for (int i = 0; i < n; ++i) {
    const int index = first + i, cx = SIDE + (i % COLS) * PART_CELL, cy = y + (i / COLS) * PART_CELL;
    const bool on = focus == Focus::Parts && index == partCursor;
    const bool isChosen = std::find(chosen.begin(), chosen.end(), index) != chosen.end();
    taps.add(cx, cy, PART_CELL, PART_CELL, sumitsubo::TapZones::Item, T_PART, index);
    if (on) renderer.fillRect(cx + 1, cy + 1, PART_CELL - 2, PART_CELL - 2);
    if (isChosen) renderer.drawRect(cx + (on ? 4 : 1), cy + (on ? 4 : 1), PART_CELL - (on ? 8 : 2), PART_CELL - (on ? 8 : 2), on ? 2 : 3, !on);
    if (static_cast<int>(pics.size()) < (i + 1) * each) continue;
    const uint8_t* bits = pics.data() + static_cast<size_t>(i) * static_cast<size_t>(each);
    if (std::all_of(bits, bits + each, [](uint8_t b) { return b == 0; })) {  // no picture was made: the font's own shape
      sumitsubo::lookup::Parts::Part p;
      if (parts.part(index, p)) {
        const std::string s = sumitsubo::lookup::utf8(p.shape);
        renderer.drawText(WORD_FONT, cx + (PART_CELL - renderer.getTextWidth(WORD_FONT, s.c_str())) / 2, cy + (PART_CELL - renderer.getLineHeight(WORD_FONT)) / 2, s.c_str(), !on);
      }
      continue;
    }
    const int ox = cx + (PART_CELL - px) / 2, oy = cy + (PART_CELL - px) / 2;
    for (int py = 0; py < px; ++py)
      for (int qx = 0; qx < px; ++qx)
        if (bits[(py * px + qx) / 8] & (0x80 >> (qx % 8))) renderer.drawPixel(ox + qx, oy + py, !on);
  }
  const int rows = (count + COLS - 1) / COLS;
  y += PART_ROWS * PART_CELL + 4;
  const std::string pageNote = "rows " + std::to_string(partTop + 1) + " - " + std::to_string(std::min(rows, partTop + PART_ROWS)) + " of " + std::to_string(rows);
  renderer.drawText(TINY_FONT, SIDE + w - renderer.getTextWidth(TINY_FONT, pageNote.c_str()), y, pageNote.c_str());
  y += 18;
  renderer.drawLine(SIDE, y, SIDE + w, y);
  y += 8;
  // the kanji found
  if (chosen.empty()) {
    renderer.drawText(NOTE_FONT, SIDE, y + 4, "The kanji that have them are listed here.");
  } else if (found.empty()) {
    renderer.drawText(NOTE_FONT, SIDE, y + 4, "No kanji has all of these parts.");
  } else {
    const int cell = w / FOUND_COLS;
    for (int i = 0; i < static_cast<int>(found.size()); ++i) {
      const int kx = SIDE + (i % FOUND_COLS) * cell, ky = y + (i / FOUND_COLS) * KEY_H;
      const bool on = focus == Focus::Kanji && i == kanjiCursor;
      taps.add(kx, ky, cell, KEY_H, sumitsubo::TapZones::Item, T_KANJI, i);
      if (on) renderer.fillRect(kx + 1, ky + 1, cell - 2, KEY_H - 2);
      const std::string k = sumitsubo::lookup::utf8(found[static_cast<size_t>(i)]);
      renderer.drawText(KANA_FONT, kx + (cell - renderer.getTextWidth(KANA_FONT, k.c_str())) / 2, ky + (KEY_H - renderer.getLineHeight(KANA_FONT)) / 2, k.c_str(), !on);
    }
    const size_t per = FOUND_COLS * FOUND_ROWS;
    std::string total = std::to_string(foundTotal) + " kanji";
    if (foundTotal > per) total += ", page " + std::to_string(foundPage + 1) + " of " + std::to_string((foundTotal + per - 1) / per);
    renderer.drawText(TINY_FONT, SIDE + w - renderer.getTextWidth(TINY_FONT, total.c_str()), y + FOUND_ROWS * KEY_H + 2, total.c_str());
  }
  renderer.drawText(TINY_FONT, SIDE, H - FOOT_H - SIDE_LINE_H - 18, "Parts: KRADFILE/RADKFILE (c) EDRDG, CC BY-SA 4.0");
  if (focus == Focus::Kanji) drawFooter("Parts", "Its words", "Left", "Right", "rows, and further kanji");
  else drawFooter(chosen.empty() ? "Kana" : "Undo", "Choose", "Left", "Right", taps.enabled ? "rows; tap a kanji below" : "rows; hold Confirm: the kanji");
}

// The words written with the kanji picked from the parts.
void LookupActivity::drawPickedWords() {
  const int W = renderer.getScreenWidth(), w = W - 2 * SIDE;
  int y = HEADER_H + 10;
  renderer.drawText(KANA_FONT, SIDE, y + 6, picked.c_str(), true, EpdFontFamily::BOLD);
  const int tx = SIDE + renderer.getTextWidth(KANA_FONT, picked.c_str(), EpdFontFamily::BOLD) + 20, tw = SIDE + w - tx;
  if (haveInfo) {
    const int label = renderer.getTextWidth(TINY_FONT, "kun ") + 6;
    int ly = y;
    for (const auto& row : {std::make_pair("on", &info.ons), std::make_pair("kun", &info.kuns)}) {
      renderer.drawText(TINY_FONT, tx, ly + (renderer.getLineHeight(READ_FONT) - renderer.getLineHeight(TINY_FONT)) / 2, row.first);
      renderer.drawText(READ_FONT, tx + label, ly, renderer.truncatedText(READ_FONT, row.second->empty() ? "-" : row.second->c_str(), tw - label).c_str());
      ly += renderer.getLineHeight(READ_FONT) + 2;
    }
    renderer.drawText(TEXT_FONT, tx, ly + 2, renderer.truncatedText(TEXT_FONT, info.meaning.c_str(), tw).c_str());
    ly += 30;
    std::string about = info.level ? "JLPT N" + std::to_string(info.level) : std::string();
    const std::string grade = info.grade >= 1 && info.grade <= 6 ? "school year " + std::to_string(info.grade)
                              : info.grade == 8 ? "secondary school" : info.grade >= 9 ? "for names" : "";
    if (!grade.empty()) about += (about.empty() ? "" : ", ") + grade;
    if (info.strokes > 0) about += (about.empty() ? "" : ", ") + std::to_string(info.strokes) + (info.strokes == 1 ? " stroke" : " strokes");
    renderer.drawText(TINY_FONT, tx, ly + 2, about.c_str());
  } else {
    renderer.drawText(NOTE_FONT, tx, y + 12, "No kanji details on the card yet: sync once more.");
  }
  y = HEADER_H + infoHeight(renderer);
  renderer.drawLine(SIDE, y, SIDE + w, y);
  renderer.drawText(TINY_FONT, SIDE, y + 6, "Words written with it");
  y += 26;
  if (!note.empty()) {
    renderer.drawText(NOTE_FONT, SIDE, y + 4, renderer.truncatedText(NOTE_FONT, note.c_str(), w).c_str());
    y += 26;
  }
  if (words.empty()) renderer.drawText(NOTE_FONT, SIDE, y + 4, "The dictionary lists no word written with it.");
  const int rows = wordRows();
  for (int i = 0; i < static_cast<int>(words.size()) && i < rows; ++i) {
    const auto& m = words[static_cast<size_t>(i)];
    const bool on = i == wordCursor;
    const int ry = y + i * WORD_H;
    taps.add(0, ry, W, WORD_H, sumitsubo::TapZones::Item, T_WORD, i);
    if (on) renderer.fillRect(SIDE - 8, ry, w + 16, WORD_H - 2);
    const int fw = std::min(w * 3 / 5, renderer.getTextWidth(WORD_FONT, m.form.c_str(), EpdFontFamily::BOLD));
    renderer.drawText(WORD_FONT, SIDE, ry + (WORD_H - 2 - renderer.getLineHeight(WORD_FONT)) / 2,
                      renderer.truncatedText(WORD_FONT, m.form.c_str(), w * 3 / 5, EpdFontFamily::BOLD).c_str(), !on, EpdFontFamily::BOLD);
    renderer.drawText(READ_FONT, SIDE + fw + 18, ry + (WORD_H - 2 - renderer.getLineHeight(READ_FONT)) / 2,
                      renderer.truncatedText(READ_FONT, m.reading.c_str(), w - fw - 18).c_str(), !on);
  }
  if (more || page > 0) {
    const std::string where = "page " + std::to_string(page + 1) + (more ? ", more below" : "");
    renderer.drawText(TINY_FONT, SIDE + w - renderer.getTextWidth(TINY_FONT, where.c_str()), HEADER_H + infoHeight(renderer) + 6, where.c_str());
  }
  drawFooter("Kanji", "Open", "Save kanji", "Open", "move through the words");
}

void LookupActivity::render(RenderLock&&) {
  renderer.clearScreen();
  taps.clear();
  const int W = renderer.getScreenWidth(), H = renderer.getScreenHeight(), w = W - 2 * SIDE;
  drawHeader();
  const std::string to = "saves to: " + list;
  {  // between the title and the battery, whatever the width of the screen
    const int from = SIDE + renderer.getTextWidth(NOTE_FONT, "DICTIONARY", EpdFontFamily::BOLD) + 16;
    const int room = W - SIDE - renderer.getTextWidth(SMALL_FONT_ID, "100%") - UITheme::getInstance().getMetrics().batteryWidth - 30 - from;
    renderer.drawText(NOTE_FONT, from, 12, renderer.truncatedText(NOTE_FONT, to.c_str(), room).c_str());
  }

  if (focus == Focus::Lists) {  // where a saved word goes
    int y = HEADER_H + 24;
    renderer.drawText(TEXT_FONT, SIDE, y, "Save looked-up words to", true, EpdFontFamily::BOLD);
    y += renderer.getLineHeight(TEXT_FONT) + 14;
    const int count = static_cast<int>(lists.size()) + 1, rowH = 44;
    const int shown = std::max(1, (H - FOOT_H - SIDE_LINE_H - y - 8) / rowH), first = std::max(0, std::min(listCursor - shown / 2, count - shown));
    for (int i = first; i < count && i < first + shown; ++i) {
      const bool on = i == listCursor;
      taps.add(0, y, W, rowH, sumitsubo::TapZones::Item, T_LIST, i);
      if (on) renderer.fillRect(SIDE - 8, y, w + 16, rowH - 2);
      const std::string name = i < static_cast<int>(lists.size()) ? lists[static_cast<size_t>(i)] : "A new list...";
      const std::string mark = i < static_cast<int>(lists.size()) && lists[static_cast<size_t>(i)] == list ? "  (now)" : "";
      renderer.drawText(READ_FONT, SIDE, y + (rowH - 2 - renderer.getLineHeight(READ_FONT)) / 2, renderer.truncatedText(READ_FONT, (name + mark).c_str(), w).c_str(), !on);
      y += rowH;
    }
    drawFooter("Back", "Choose", "", "", "move");
    renderer.displayBuffer();
    return;
  }

  if (focus == Focus::Parts || focus == Focus::Kanji) {
    drawParts();
    renderer.displayBuffer();
    return;
  }
  if (!picked.empty()) {
    drawPickedWords();
    renderer.displayBuffer();
    return;
  }

  // the kana typed
  int y = HEADER_H + 10;
  if (query.empty()) {
    renderer.drawText(TEXT_FONT, SIDE, y + 10, "Type a word's reading in kana.");
  } else {
    renderer.drawText(KANA_FONT, SIDE, y + (46 - renderer.getLineHeight(KANA_FONT)) / 2, renderer.truncatedText(KANA_FONT, (query + "_").c_str(), w).c_str(), true,
                      EpdFontFamily::BOLD);
  }
  y = HEADER_H + 56;
  renderer.drawLine(SIDE, y, SIDE + w, y);

  // the keys
  const int top = HEADER_H + 62, cellW = w / COLS;
  for (int r = 0; r < ROWS - 1; ++r)
    for (int c = 0; c < COLS; ++c) {
      const char* kana = KANA[r][c];
      const int x = SIDE + c * cellW, ky = top + r * KEY_H;
      const bool on = focus == Focus::Keys && r == keyRow && c == keyCol;
      if (on) renderer.fillRect(x + 1, ky + 1, cellW - 2, KEY_H - 2);
      if (!*kana) continue;
      taps.add(x, ky, cellW, KEY_H, sumitsubo::TapZones::Item, T_KEY, r * COLS + c);
      renderer.drawText(KANA_FONT, x + (cellW - renderer.getTextWidth(KANA_FONT, kana)) / 2, ky + (KEY_H - renderer.getLineHeight(KANA_FONT)) / 2, kana, !on);
    }
  const int wide = w / K_COUNT, ky = top + (ROWS - 1) * KEY_H;
  for (int k = 0; k < K_COUNT; ++k) {
    const int x = SIDE + k * wide;
    const bool on = focus == Focus::Keys && keyRow == ROWS - 1 && k == keyCol;
    renderer.drawRect(x + 2, ky + 2, wide - 4, KEY_H - 4);
    taps.add(x, ky, wide, KEY_H, sumitsubo::TapZones::Item, T_KEY, (ROWS - 1) * COLS + k);
    if (on) renderer.fillRect(x + 2, ky + 2, wide - 4, KEY_H - 4);
    const int font = k <= K_SMALL ? READ_FONT : NOTE_FONT;
    const auto style = k <= K_SMALL ? EpdFontFamily::REGULAR : EpdFontFamily::BOLD;
    renderer.drawText(font, x + (wide - renderer.getTextWidth(font, ACTIONS[k], style)) / 2, ky + (KEY_H - renderer.getLineHeight(font)) / 2, ACTIONS[k], !on, style);
  }

  // the words, under the keys: Down from the last row of keys goes into them
  y = top + ROWS * KEY_H + 6;
  renderer.drawLine(SIDE, y, SIDE + w, y);
  y += 6;
  const int rows = wordRows();
  if (!note.empty()) {
    renderer.drawText(NOTE_FONT, SIDE, y + 4, renderer.truncatedText(NOTE_FONT, note.c_str(), w).c_str());
  } else if (!haveIndex) {
    renderer.drawText(NOTE_FONT, SIDE, y + 4, "No word index on the card yet. Sync with the desktop program.");
  } else if (words.empty()) {
    renderer.drawText(NOTE_FONT, SIDE, y + 4, query.empty() ? "The words you open are listed here." : "No word has a reading that begins so.");
  } else {
    if (query.empty()) renderer.drawText(TINY_FONT, SIDE + w - renderer.getTextWidth(TINY_FONT, "last opened"), y - 2, "last opened");
    for (int i = 0; i < static_cast<int>(words.size()) && i < rows; ++i) {
      const auto& m = words[static_cast<size_t>(i)];
      const bool on = focus == Focus::Words && i == wordCursor;
      const int ry = y + i * WORD_H;
      taps.add(0, ry, W, WORD_H, sumitsubo::TapZones::Item, T_WORD, i);
      if (on) renderer.fillRect(SIDE - 8, ry, w + 16, WORD_H - 2);
      const int fw = std::min(w * 3 / 5, renderer.getTextWidth(WORD_FONT, m.form.c_str(), EpdFontFamily::BOLD));
      renderer.drawText(WORD_FONT, SIDE, ry + (WORD_H - 2 - renderer.getLineHeight(WORD_FONT)) / 2,
                        renderer.truncatedText(WORD_FONT, m.form.c_str(), w * 3 / 5, EpdFontFamily::BOLD).c_str(), !on, EpdFontFamily::BOLD);
      if (m.reading != m.form)
        renderer.drawText(READ_FONT, SIDE + fw + 18, ry + (WORD_H - 2 - renderer.getLineHeight(READ_FONT)) / 2,
                          renderer.truncatedText(READ_FONT, m.reading.c_str(), w - fw - 18).c_str(), !on);
    }
    if (more || page > 0) {
      const std::string where = "page " + std::to_string(page + 1) + (more ? ", more below" : "");
      renderer.drawText(TINY_FONT, SIDE + w - renderer.getTextWidth(TINY_FONT, where.c_str()), y + rows * WORD_H - 14, where.c_str());
    }
  }

  if (focus == Focus::Words) drawFooter("Keys", "Open", "", "Open", "move through the words");
  else drawFooter(query.empty() ? "Home" : "Delete", keyRow == ROWS - 1 ? "Press" : "Type", "Left", "Right", "rows of keys, then the words");
  renderer.displayBuffer();
}
