#include "LookupActivity.h"

#include <Arduino.h>
#include <DictIndex.h>
#include <GfxRenderer.h>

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

// The fifty sounds, a column per consonant as in a kana table; "" is a gap.
const char* const KANA[5][COLS] = {
    {"あ", "か", "さ", "た", "な", "は", "ま", "や", "ら", "わ"},
    {"い", "き", "し", "ち", "に", "ひ", "み", "", "り", "を"},
    {"う", "く", "す", "つ", "ぬ", "ふ", "む", "ゆ", "る", "ん"},
    {"え", "け", "せ", "て", "ね", "へ", "め", "", "れ", "ー"},
    {"お", "こ", "そ", "と", "の", "ほ", "も", "よ", "ろ", ""},
};
// The last row: five keys, two columns wide each.
enum { K_VOICED, K_SMALL, K_DELETE, K_CLEAR, K_LIST, K_COUNT };
const char* const ACTIONS[K_COUNT] = {"゛゜", "小", "Delete", "Clear", "List"};
}  // namespace

void LookupActivity::onEnter() {
  Activity::onEnter();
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
  find();
  requestUpdate();
}

void LookupActivity::onExit() {
  sdFontSystem.releaseWordLookupFallback(renderer);
  sdFontSystem.setCjkFallbackNeeded(renderer, CjkScript::None);
  Activity::onExit();
}

int LookupActivity::wordRows() const {
  const int top = HEADER_H + 62 + ROWS * KEY_H + 12, bottom = renderer.getScreenHeight() - FOOT_H - SIDE_LINE_H - 4;
  return std::max(1, (bottom - top) / WORD_H);
}

// What is listed for the kana typed so far: the matches, or with nothing typed the words last opened.
void LookupActivity::find() {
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
  if (!any) return;
  RenderLock lock;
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
        if (keyRow == ROWS - 1) keyCol = std::min(COLS - 1, keyCol * 2);  // from a wide key to the kana above it
        --keyRow;
      }
      if (shortPress[B_DOWN]) {
        if (keyRow < ROWS - 2) {
          ++keyRow;
        } else if (keyRow == ROWS - 2) {
          ++keyRow;
          keyCol = std::min(static_cast<int>(K_COUNT) - 1, keyCol / 2);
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
            case K_LIST:
              focus = Focus::Lists;
              listCursor = static_cast<int>(std::find(lists.begin(), lists.end(), list) - lists.begin());
              break;
            default: break;
          }
          page = 0;
          wordCursor = 0;
          if (keyCol != K_LIST) find();
        }
      }
      break;
    }
    case Focus::Words:
      if (shortPress[B_BACK]) focus = Focus::Keys;
      if (shortPress[B_UP]) {
        if (wordCursor > 0) {
          --wordCursor;
        } else if (page > 0) {
          --page;
          find();
          wordCursor = std::max(0, static_cast<int>(words.size()) - 1);
        } else {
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
    renderer.drawText(NOTE_FONT, SIDE + renderer.getTextWidth(TINY_FONT, "Side Up / Down") + 8, y + 3, side, true, EpdFontFamily::BOLD);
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
    const int aw = renderer.getTextWidth(NOTE_FONT, actions[i], EpdFontFamily::BOLD);
    renderer.drawText(NOTE_FONT, x + (cell - aw) / 2, top + 22, actions[i], true, EpdFontFamily::BOLD);
  }
}

void LookupActivity::render(RenderLock&&) {
  renderer.clearScreen();
  const int W = renderer.getScreenWidth(), H = renderer.getScreenHeight(), w = W - 2 * SIDE;
  drawHeader();
  const std::string to = "saves to: " + list;
  renderer.drawText(NOTE_FONT, W / 2 - renderer.getTextWidth(NOTE_FONT, to.c_str()) / 2, 12, renderer.truncatedText(NOTE_FONT, to.c_str(), w / 2 + 40).c_str());

  if (focus == Focus::Lists) {  // where a saved word goes
    int y = HEADER_H + 24;
    renderer.drawText(TEXT_FONT, SIDE, y, "Save looked-up words to", true, EpdFontFamily::BOLD);
    y += renderer.getLineHeight(TEXT_FONT) + 14;
    const int count = static_cast<int>(lists.size()) + 1, rowH = 44;
    const int shown = std::max(1, (H - FOOT_H - SIDE_LINE_H - y - 8) / rowH), first = std::max(0, std::min(listCursor - shown / 2, count - shown));
    for (int i = first; i < count && i < first + shown; ++i) {
      const bool on = i == listCursor;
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
      renderer.drawText(KANA_FONT, x + (cellW - renderer.getTextWidth(KANA_FONT, kana)) / 2, ky + (KEY_H - renderer.getLineHeight(KANA_FONT)) / 2, kana, !on);
    }
  const int wide = w / K_COUNT, ky = top + (ROWS - 1) * KEY_H;
  for (int k = 0; k < K_COUNT; ++k) {
    const int x = SIDE + k * wide;
    const bool on = focus == Focus::Keys && keyRow == ROWS - 1 && k == keyCol;
    renderer.drawRect(x + 2, ky + 2, wide - 4, KEY_H - 4);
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
  else drawFooter(query.empty() ? "Home" : "Delete", keyRow == ROWS - 1 ? "Press" : "Type", "Left", "Right", "rows of keys, then the words below");
  renderer.displayBuffer();
}
