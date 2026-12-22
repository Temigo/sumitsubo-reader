#include "StudyActivity.h"

#include <Arduino.h>
#include <GfxRenderer.h>
#include <HalClock.h>
#include <HalTiltSensor.h>

#include <algorithm>
#include <cstring>
#include <ctime>

#include "SdCardFontSystem.h"
#include "components/UITheme.h"
#include "fontIds.h"

using sumitsubo::Kind;
using sumitsubo::Rating;
using Button = MappedInputManager::Button;

namespace {
constexpr int SIDE = 24;             // left and right margin
constexpr int HEADER_H = 44;
constexpr int SIDE_LINE_H = 30;      // the line above the button row that says what the side buttons do
constexpr int FOOT_H = 52;           // the button row: four cells, one per front button
constexpr unsigned long LONG_MS = 700;
constexpr int SOURCES_PER_PAGE = 5;
constexpr int GRAMMAR_PER_PAGE = 7;
constexpr int BODY_FONT = NOTOSERIF_16_FONT_ID;   // sentences
constexpr int WORD_FONT = NOTOSERIF_18_FONT_ID;
constexpr int TEXT_FONT = UI_12_FONT_ID;          // meanings, messages
constexpr int NOTE_FONT = UI_10_FONT_ID;
constexpr int RUBY_FONT = SMALL_FONT_ID;
const Button BUTTONS[6] = {Button::Back, Button::Confirm, Button::Left, Button::Right, Button::Up, Button::Down};
enum { B_BACK, B_CONFIRM, B_LEFT, B_RIGHT, B_UP, B_DOWN };
enum { T_ROW };  // what can be tapped besides the buttons' labels: a row of a list
constexpr int OPTIONS_N = 6;
constexpr int MARK_OPTION = 5;  // the one option that is not on or off

size_t utf8Len(const unsigned char c) { return c < 0x80 ? 1 : c < 0xE0 ? 2 : c < 0xF0 ? 3 : 4; }

uint32_t codepointAt(const std::string& s, const size_t i, size_t& n) {
  const auto c = static_cast<unsigned char>(s[i]);
  n = std::min(utf8Len(c), s.size() - i);
  uint32_t cp = n == 1 ? c : n == 2 ? (c & 0x1F) : n == 3 ? (c & 0x0F) : (c & 0x07);
  for (size_t k = 1; k < n; ++k) cp = (cp << 6) | (static_cast<unsigned char>(s[i + k]) & 0x3F);
  return cp;
}

// Written in kana alone (コンピュータ, ゆっくり): its reading would only say it again.
bool kanaOnly(const std::string& s) {
  if (s.empty()) return false;
  for (size_t i = 0, n = 0; i < s.size(); i += n) {
    const uint32_t cp = codepointAt(s, i, n);
    if (!((cp >= 0x3040 && cp <= 0x30FF) || cp == 0x3000 || cp == ' ')) return false;
  }
  return true;
}

// A kanji's reading as KANJIDIC writes it (ドウ, おな.じ, -ど.り) in the plain hiragana a card's
// reading is in: katakana to hiragana, and only what the kanji itself is read as, before the dot.
std::string plainReading(const std::string& s) {
  std::string out;
  for (size_t i = 0, n = 0; i < s.size(); i += n) {
    uint32_t cp = codepointAt(s, i, n);
    if (cp == '.') break;
    if (cp == '-') continue;
    if (cp >= 0x30A1 && cp <= 0x30F6) cp -= 0x60;
    out += static_cast<char>(0xE0 | (cp >> 12));
    out += static_cast<char>(0x80 | ((cp >> 6) & 0x3F));
    out += static_cast<char>(0x80 | (cp & 0x3F));
  }
  return out;
}
bool closesLine(const std::string& ch) {   // never starts a line
  static const char* const marks[] = {"、", "。", "」", "』", "）", "，", "．", "？", "！", ",", ".", ")"};
  for (const auto* m : marks)
    if (ch == m) return true;
  return false;
}
// Days since 1970-01-01 of the local calendar date at time t. Worked out from the date itself:
// the device's C library has no timegm().
int32_t localDay(const time_t t) {
  struct tm tm {};
  localtime_r(&t, &tm);
  int y = tm.tm_year + 1900;
  const int m = tm.tm_mon + 1, d = tm.tm_mday;
  if (m <= 2) --y;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const int yoe = y - era * 400;                                      // year of the 400-year cycle
  const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;     // day of a year that starts in March
  const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return static_cast<int32_t>(era * 146097 + doe - 719468);
}
std::string dayText(const int32_t day, const char* fmt) {
  const time_t t = static_cast<time_t>(day) * 86400;
  struct tm tm {};
  gmtime_r(&t, &tm);
  char buf[48];
  strftime(buf, sizeof buf, fmt, &tm);
  return buf;
}
const char* kindName(const Kind k) {
  switch (k) {
    case Kind::Word: return "WORD";
    case Kind::Kanji: return "KANJI";
    case Kind::Colloc: return "COLLOCATION";
    case Kind::Contrast: return "CONTRAST";
    case Kind::Produce: return "SAY IT";
    case Kind::Grammar: return "GRAMMAR";
    default: return "CARD";
  }
}
}  // namespace

// ---- life cycle ----------------------------------------------------------------------------------

void StudyActivity::onEnter() {
  Activity::onEnter();
  taps.enabled = mappedInput.hasTouch();
  // Japanese from the card's fonts when they are installed (Noto Sans/Serif JP, as for books):
  // better shapes than the built-in subset, and the rare kanji it lacks. Borrowed the way
  // Matcha's word-lookup panel borrows them, and given back in onExit().
  sdFontSystem.setCjkFallbackNeeded(renderer, CjkScript::Japanese);
  sdFontSystem.ensureLoaded(renderer);
  sdFontSystem.ensureWordLookupFallback(renderer, BODY_FONT, 16);
  sdFontSystem.ensureWordLookupFallback(renderer, WORD_FONT, 18);
  prefs = sumitsubo::Prefs::load(store);
  big.open(store);
  bigFront.open(store, sumitsubo::BIG_FRONT_FILE, 4);
  hintsHidden = !prefs.hints;
  halTiltSensor.clearPendingEvents();
  sumitsubo::studyWantsTilt = prefs.tilt;
  const time_t now = time(nullptr);
  struct tm tm {};
  localtime_r(&now, &tm);
  clockTrusted = halClock.hasTime() && tm.tm_year + 1900 >= 2026;
  today = localDay(now);
  // Reading the deck takes a moment (longer the first time after a sync): say so first.
  message = "Reading your deck...";
  screen = Screen::Message;
  requestUpdateAndWait();
  RenderLock lock;
  if (!study.load(today)) {
    message = study.error();
    screen = Screen::Message;
  } else if (!clockTrusted || today < study.lastReviewDay()) {
    // Reviews are scheduled by day, so a clock that lost its time must not be believed.
    today = std::max<int32_t>(std::max(today, study.lastReviewDay()), study.settings().writtenDay);
    screen = Screen::DateCheck;
  } else {
    screen = Screen::Today;
    figures();
  }
  requestUpdate();
}

// Leave the day's figures where Home finds them. Only when they have changed: this runs with
// every redraw of the pages that show them.
void StudyActivity::noteHome() {
  if (notedDay == today && notedReviews == todayCounts.reviews && notedFresh == todayCounts.fresh && !paceCards) return;
  sumitsubo::HomeSummary::note(store, today, todayCounts, study.ahead(), study.settings().dailyNew, study.lastReviewDay(), paceMs / 1000,
                               paceCards);
  notedDay = today;
  notedReviews = todayCounts.reviews;
  notedFresh = todayCounts.fresh;
  paceMs = 0;
  paceCards = 0;
}

void StudyActivity::figures() {
  todayCounts = study.counts();
  noteHome();
  doneSummary = study.summary();
  wordTotals = study.totals();
  sourceRows = study.sources();
  tagRows = study.groups(sumitsubo::Study::Group::Tag);
  seriesRows = study.groups(sumitsubo::Study::Group::Series);
}

void StudyActivity::onExit() {
  sumitsubo::studyWantsTilt = false;
  study.checkpoint();  // the next start reads only what the log gains from here on
  if (paceCards && study.size()) {  // left in the middle of a session: Home is told what is still to do
    todayCounts = study.counts();
    noteHome();
  }
  sdFontSystem.releaseWordLookupFallback(renderer);
  sdFontSystem.setCjkFallbackNeeded(renderer, CjkScript::None);
  Activity::onExit();
}

void StudyActivity::open(const int32_t day) {
  today = day;
  if (!study.load(today)) {
    message = study.error();
    screen = Screen::Message;
  } else {
    screen = Screen::Today;
    figures();
  }
}

// A card's menu. A word card can mark its word as one to say; a "say it" card can only take that
// back (suspending it, or calling it known, would be said of reading the word, which is another card).
std::vector<StudyActivity::MenuRow> StudyActivity::menuRows() const {
  std::vector<MenuRow> rows;
  if (!card.sentences.empty()) rows.push_back({"Bad sentence: use another", MenuAct::BadSentence});
  if (card.kind == Kind::Produce) {
    rows.push_back({"No need to say this", MenuAct::Unsay});
  } else {
    rows.push_back({"Suspend this card", MenuAct::Suspend});
    rows.push_back({"I know this well", MenuAct::Known});
    if (card.kind == Kind::Word)
      rows.push_back(study.currentSay(card.say) ? MenuRow{"No need to say this", MenuAct::Unsay} : MenuRow{"I need to say this", MenuAct::Say});
  }
  rows.push_back({"Leave Study", MenuAct::Leave});
  rows.push_back({"Cancel", MenuAct::Cancel});
  return rows;
}

// The grammar list of a source, from the Sources page.
void StudyActivity::openGrammar(const int source, const std::string& title) {
  grammarSource = source;
  grammarTitle = title;
  grammarTotal = sumitsubo::grammarCount(store, source);
  grammarCursor = 0;
  grammarFirst = 0;
  grammarRows = sumitsubo::grammarPage(store, source, 0, GRAMMAR_PER_PAGE);
  marks.load(store);
  grammarMove(0);
  screen = Screen::Grammar;
}

void StudyActivity::grammarMove(const int by) {
  if (grammarTotal <= 0) return;
  grammarCursor = std::max(0, std::min(grammarTotal - 1, grammarCursor + by));
  const int first = grammarCursor / GRAMMAR_PER_PAGE * GRAMMAR_PER_PAGE;
  if (first != grammarFirst) {
    grammarFirst = first;
    grammarRows = sumitsubo::grammarPage(store, grammarSource, first, GRAMMAR_PER_PAGE);
  }
  const int at = grammarCursor - grammarFirst;
  grammarHasDict = at >= 0 && at < static_cast<int>(grammarRows.size()) && !grammarRows[static_cast<size_t>(at)].id.empty() &&
                   store.size(sumitsubo::grammarEntryPath(grammarRows[static_cast<size_t>(at)].id)) > 0;
}

int StudyActivity::dictPerPage() const {
  return std::max(4, (renderer.getScreenHeight() - HEADER_H - FOOT_H - SIDE_LINE_H - 70) / renderer.getLineHeight(NOTE_FONT));
}

// The entry of your grammar dictionaries for the open pattern: read once and cut into lines that
// fit, then shown a page at a time. The desktop keeps these files short enough to hold.
void StudyActivity::openGrammarDict() {
  dictLines.clear();
  dictTop = 0;
  const int at = grammarCursor - grammarFirst;
  if (at < 0 || at >= static_cast<int>(grammarRows.size())) return;
  std::string text;
  if (!store.read(sumitsubo::grammarEntryPath(grammarRows[static_cast<size_t>(at)].id), text)) return;
  const int w = renderer.getScreenWidth() - 2 * SIDE;
  size_t from = 0;
  while (from <= text.size() && dictLines.size() < 400) {
    const size_t nl = text.find('\n', from);
    const std::string para = text.substr(from, nl == std::string::npos ? std::string::npos : nl - from);
    if (para.empty()) {
      if (!dictLines.empty() && !dictLines.back().empty()) dictLines.emplace_back();
    } else {
      for (auto& line : renderer.wrappedText(NOTE_FONT, para.c_str(), w, 40)) dictLines.push_back(std::move(line));
    }
    if (nl == std::string::npos) break;
    from = nl + 1;
  }
  screen = Screen::GrammarDict;
}

void StudyActivity::openPhrases() {
  marks.load(store);
  phraseTotal = sumitsubo::phraseCount(store);
  phraseCursor = 0;
  phraseFirst = 0;
  phraseRows = sumitsubo::phrasePage(store, 0, GRAMMAR_PER_PAGE);
  screen = Screen::Phrases;
}

void StudyActivity::phraseMove(const int by) {
  if (phraseTotal <= 0) return;
  phraseCursor = std::max(0, std::min(phraseTotal - 1, phraseCursor + by));
  const int first = phraseCursor / GRAMMAR_PER_PAGE * GRAMMAR_PER_PAGE;
  if (first != phraseFirst) {
    phraseFirst = first;
    phraseRows = sumitsubo::phrasePage(store, first, GRAMMAR_PER_PAGE);
  }
}

void StudyActivity::nextCard() {
  kanaHint = false;
  if (study.current(card)) {
    screen = Screen::CardFront;
    cardShownAt = millis();
  } else {
    screen = Screen::Done;
    study.checkpoint();
  }
}

// ---- buttons -------------------------------------------------------------------------------------

void StudyActivity::loop() {
  // One event per button: a short press on release, or a long press once it has been held.
  bool shortPress[6] = {}, longPress[6] = {};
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
  }
  // Tilting is a second way to press the button in that direction, on a card only: a flick the way
  // a page is turned forward is Right (Good), the other way Left (Again), up and down the side buttons.
  if (prefs.tilt && (screen == Screen::CardFront || screen == Screen::CardBack)) {
    if (halTiltSensor.wasTiltedForward()) shortPress[B_RIGHT] = true;
    if (halTiltSensor.wasTiltedBack()) shortPress[B_LEFT] = true;
    if (halTiltSensor.wasTiltedUp()) shortPress[B_UP] = true;
    if (halTiltSensor.wasTiltedDown()) shortPress[B_DOWN] = true;
  } else {
    halTiltSensor.clearPendingEvents();
  }
  // A tap, where there is a touch screen: on a label along the foot it is that button, on a card
  // waiting to be shown it is Show, on a row it is that row.
  int tapGroup = -1, tapIndex = 0;
  int tx = 0, ty = 0;
  if (taps.enabled && mappedInput.wasScreenTapped(tx, ty)) {
    sumitsubo::TapZones::Zone z{};
    bool hit = false;
    {
      RenderLock look;
      hit = taps.at(tx, ty, z);
    }
    if (hit && z.kind == sumitsubo::TapZones::Press) shortPress[z.group] = true;
    if (hit && z.kind == sumitsubo::TapZones::Hold) longPress[z.group] = true;
    if (hit && z.kind == sumitsubo::TapZones::Item) tapGroup = z.group, tapIndex = z.index;
  }
  auto setHints = [&](const bool hidden) {
    hintsHidden = hidden;
    prefs.hints = !hidden;
    prefs.save(store);
  };
  bool any = false;
  for (int i = 0; i < 6; ++i) any |= shortPress[i] || longPress[i];
  if (!any && tapGroup < 0) return;
  RenderLock lock;  // the render task draws from what the buttons change
  const Screen before = screen;
  bool redraw = false;
  auto leave = [&] {
    screen = Screen::Today;
    redraw = true;
  };

  switch (screen) {
    case Screen::Message:
      if (shortPress[B_BACK] || shortPress[B_CONFIRM]) {
        lock.unlock();
        onGoHome(HomeMenuItem::STUDY);
        return;
      }
      break;
    case Screen::DateCheck:
      if (shortPress[B_UP]) ++today, redraw = true;
      if (shortPress[B_DOWN]) --today, redraw = true;
      if (shortPress[B_CONFIRM] || shortPress[B_RIGHT]) open(today), redraw = true;
      if (shortPress[B_BACK]) {
        lock.unlock();
        onGoHome(HomeMenuItem::STUDY);
        return;
      }
      break;
    case Screen::Today:
      if (shortPress[B_BACK]) {
        lock.unlock();
        onGoHome(HomeMenuItem::STUDY);
        return;
      }
      if (longPress[B_CONFIRM]) {
        optionCursor = 0;
        screen = Screen::Options;
      } else if (shortPress[B_CONFIRM] || shortPress[B_RIGHT]) {
        study.start();
        sessionName.clear();
        offeredMore = false;
        nextCard();
      } else if (shortPress[B_LEFT]) {
        sourceCursor = 0;
        sourcePage = 0;
        screen = Screen::Sources;
      } else if (shortPress[B_DOWN]) {
        openPhrases();
      }
      break;
    case Screen::Options:
      if (tapGroup == T_ROW && tapIndex < OPTIONS_N) optionCursor = tapIndex, shortPress[B_CONFIRM] = true;
      if (shortPress[B_BACK]) screen = Screen::Today;
      if (shortPress[B_DOWN]) optionCursor = (optionCursor + 1) % OPTIONS_N, redraw = true;
      if (shortPress[B_UP]) optionCursor = (optionCursor + OPTIONS_N - 1) % OPTIONS_N, redraw = true;
      if (shortPress[B_CONFIRM] || shortPress[B_RIGHT] || shortPress[B_LEFT]) {
        bool* const which[MARK_OPTION] = {&prefs.hints, &prefs.markNew, &prefs.furiganaNeeded, &prefs.tilt, &prefs.smooth};
        if (optionCursor == MARK_OPTION) prefs.mark = prefs.mark % 3 + 1;  // grey, box, heavy underline
        else *which[optionCursor] = !*which[optionCursor];
        hintsHidden = !prefs.hints;
        sumitsubo::studyWantsTilt = prefs.tilt;
        prefs.save(store);
        redraw = true;
      }
      break;
    case Screen::Sources: {
      if (shortPress[B_RIGHT] || shortPress[B_LEFT]) {  // sources, by tag, by series
        sourcePage = (sourcePage + (shortPress[B_RIGHT] ? 1 : 2)) % 3;
        sourceCursor = 0;
        redraw = true;
      }
      const int n = static_cast<int>(rows().size());
      if (tapGroup == T_ROW && tapIndex < n) sourceCursor = tapIndex, redraw = true;  // then Study this, at the foot
      if (shortPress[B_BACK]) screen = Screen::Today;
      if (shortPress[B_DOWN] && sourceCursor + 1 < n) ++sourceCursor, redraw = true;
      if (shortPress[B_UP] && sourceCursor > 0) --sourceCursor, redraw = true;
      if (longPress[B_CONFIRM] && n && sourcePage == 0) {  // the patterns this source uses
        const auto& row = rows()[static_cast<size_t>(sourceCursor)];
        openGrammar(row.source.id, row.source.title);
      } else if (shortPress[B_CONFIRM] && n) {
        const auto& row = rows()[static_cast<size_t>(sourceCursor)];
        sessionName = row.source.title;
        if (sourcePage == 0) study.start(row.source.id);
        else study.startGroup(row.mask);
        offeredMore = false;
        nextCard();
      }
      break;
    }
    case Screen::Grammar: {
      const int shown = static_cast<int>(grammarRows.size());
      if (tapGroup == T_ROW && tapIndex < shown) grammarCursor = grammarFirst + tapIndex, shortPress[B_CONFIRM] = true;
      if (shortPress[B_BACK]) screen = Screen::Sources;
      if (shortPress[B_DOWN]) grammarMove(1), redraw = true;
      if (shortPress[B_UP]) grammarMove(-1), redraw = true;
      if (shortPress[B_RIGHT]) grammarMove(GRAMMAR_PER_PAGE), redraw = true;
      if (shortPress[B_LEFT]) grammarMove(-GRAMMAR_PER_PAGE), redraw = true;
      if (shortPress[B_CONFIRM] && grammarTotal > 0) screen = Screen::GrammarEntry;
      break;
    }
    case Screen::GrammarEntry: {
      const int at = grammarCursor - grammarFirst;
      const bool here = at >= 0 && at < static_cast<int>(grammarRows.size());
      if (shortPress[B_BACK] || shortPress[B_CONFIRM]) screen = Screen::Grammar;
      if (shortPress[B_DOWN]) grammarMove(1), redraw = true;
      if (shortPress[B_UP]) grammarMove(-1), redraw = true;
      if (shortPress[B_LEFT] && here && !grammarRows[static_cast<size_t>(at)].id.empty()) {  // a card of it, or no longer
        const auto& r = grammarRows[static_cast<size_t>(at)];
        marks.set(store, today, 'g', r.id, !marks.is('g', r.id, r.pinned));
        redraw = true;
      }
      if (shortPress[B_RIGHT] && grammarHasDict) openGrammarDict();
      break;
    }
    case Screen::GrammarDict: {
      const int per = dictPerPage(), n = static_cast<int>(dictLines.size());
      if (shortPress[B_BACK] || shortPress[B_CONFIRM]) {
        dictLines.clear();
        dictLines.shrink_to_fit();
        screen = Screen::GrammarEntry;
      }
      if ((shortPress[B_DOWN] || shortPress[B_RIGHT]) && dictTop + per < n) dictTop += per, redraw = true;
      if ((shortPress[B_UP] || shortPress[B_LEFT]) && dictTop > 0) dictTop = std::max(0, dictTop - per), redraw = true;
      break;
    }
    case Screen::Phrases: {
      const int shown = static_cast<int>(phraseRows.size());
      if (tapGroup == T_ROW && tapIndex < shown) {  // a tap chooses the row; a tap on the chosen row ticks it
        if (phraseFirst + tapIndex == phraseCursor) shortPress[B_CONFIRM] = true;
        else phraseCursor = phraseFirst + tapIndex, redraw = true;
      }
      if (shortPress[B_BACK]) screen = Screen::Today;
      if (shortPress[B_DOWN]) phraseMove(1), redraw = true;
      if (shortPress[B_UP]) phraseMove(-1), redraw = true;
      if (shortPress[B_RIGHT]) phraseMove(GRAMMAR_PER_PAGE), redraw = true;
      if (shortPress[B_LEFT]) phraseMove(-GRAMMAR_PER_PAGE), redraw = true;
      const int at = phraseCursor - phraseFirst;
      if (shortPress[B_CONFIRM] && at >= 0 && at < shown) {
        const auto& r = phraseRows[static_cast<size_t>(at)];
        marks.set(store, today, 'p', r.id, !marks.is('p', r.id, r.said));
        redraw = true;
      }
      break;
    }
    case Screen::CardFront:
      if (longPress[B_BACK]) badSentence(), redraw = true;
      else if (longPress[B_CONFIRM]) menuCursor = 0, menuFrom = Screen::CardFront, screen = Screen::Menu;
      else if (longPress[B_DOWN]) setHints(!hintsHidden), redraw = true;
      else if (shortPress[B_LEFT] && card.kind == Kind::Produce && !kanaHint) kanaHint = true, redraw = true;  // how it starts
      else if (shortPress[B_CONFIRM] || shortPress[B_LEFT] || shortPress[B_RIGHT]) screen = Screen::CardBack;
      else if (shortPress[B_UP] || shortPress[B_DOWN]) {
        study.stepSentence(shortPress[B_UP] ? -1 : 1);
        study.current(card);
        redraw = true;
      } else if (shortPress[B_BACK] && study.canUndo()) {
        study.undo();
        nextCard();
        redraw = true;
      } else if (shortPress[B_BACK]) {
        leave();  // nothing to take back: Back is the way out
      }
      break;
    case Screen::CardBack: {
      Rating verdict = Rating::Good;
      bool given = true;
      if (longPress[B_BACK]) {
        badSentence();
        redraw = true;
        break;
      }
      if (longPress[B_DOWN]) {
        setHints(!hintsHidden);
        redraw = true;
        break;
      }
      if (longPress[B_CONFIRM]) {
        menuCursor = 0;
        menuFrom = Screen::CardBack;
        screen = Screen::Menu;
        break;
      }
      if (shortPress[B_RIGHT]) verdict = Rating::Good;  // onward, as a page is turned
      else if (shortPress[B_LEFT]) verdict = Rating::Again;
      else if (shortPress[B_UP]) verdict = Rating::Easy;
      else if (shortPress[B_DOWN]) verdict = Rating::Hard;
      else given = false;
      if (given) {
        paceMs += std::min<uint32_t>(120000, millis() - cardShownAt);  // a card left open is not a slow card
        ++paceCards;
        study.answer(verdict);
        nextCard();
        redraw = true;
      } else if (shortPress[B_CONFIRM] && definitionCut) {
        screen = Screen::Entry;
        entryFrom = 0;
      } else if (shortPress[B_BACK] && study.canUndo()) {
        study.undo();
        nextCard();
        redraw = true;
      } else if (shortPress[B_BACK]) {
        leave();
      }
      break;
    }
    case Screen::Entry:
      if (shortPress[B_BACK] || shortPress[B_CONFIRM]) screen = Screen::CardBack;
      // a definition longer than the screen: Down or Right for the next senses, Up or Left back
      if ((shortPress[B_DOWN] || shortPress[B_RIGHT]) && entryCut && entryShown > 0) entryFrom += entryShown, redraw = true;
      if ((shortPress[B_UP] || shortPress[B_LEFT]) && entryFrom > 0) entryFrom = 0, redraw = true;
      break;
    case Screen::Menu: {
      const auto rows = menuRows();
      const int n = static_cast<int>(rows.size());
      if (tapGroup == T_ROW && tapIndex < n) menuCursor = tapIndex, shortPress[B_CONFIRM] = true;
      if (shortPress[B_BACK]) screen = menuFrom;
      if (shortPress[B_DOWN]) menuCursor = (menuCursor + 1) % n, redraw = true;
      if (shortPress[B_UP]) menuCursor = (menuCursor + n - 1) % n, redraw = true;
      if (shortPress[B_CONFIRM]) {
        using Mark = sumitsubo::Study::Mark;
        const MenuAct act = rows[static_cast<size_t>(std::min(menuCursor, n - 1))].act;
        if (act == MenuAct::Cancel) {
          screen = menuFrom;
        } else if (act == MenuAct::Leave) {
          leave();
        } else if (act == MenuAct::Say || (act == MenuAct::Unsay && card.kind != Kind::Produce)) {
          study.mark(act == MenuAct::Say ? Mark::Say : Mark::Unsay);  // the card stays; the desktop acts on it at the next sync
          screen = menuFrom;
        } else {
          study.mark(act == MenuAct::BadSentence ? Mark::BadSentence
                     : act == MenuAct::Suspend   ? Mark::Suspend
                     : act == MenuAct::Unsay     ? Mark::Unsay
                                                 : Mark::Known);
          nextCard();
          redraw = true;
        }
      }
      break;
    }
    case Screen::Done: {
      if (shortPress[B_BACK] || shortPress[B_CONFIRM]) {
        lock.unlock();
        onGoHome(HomeMenuItem::STUDY);
        return;
      }
      if (shortPress[B_LEFT]) {
        sourceCursor = 0;
        screen = Screen::Sources;
      } else if (shortPress[B_RIGHT]) {
        const auto s = doneSummary;
        if (study.partial() && s.leftElsewhere + s.newElsewhere > 0) {
          study.start();  // go on into the other sources
          sessionName.clear();
          nextCard();
        } else if (study.settings().moreNew == "free" || (study.settings().moreNew == "once" && !offeredMore)) {
          offeredMore = true;
          if (study.addNew(study.settings().moreCount)) nextCard();
        }
        redraw = true;
      }
      break;
    }
  }
  if ((redraw || screen != before) && (screen == Screen::Today || screen == Screen::Done || screen == Screen::Sources)) figures();
  if (redraw || screen != before) requestUpdate();
}

// ---- drawing: pieces -----------------------------------------------------------------------------

std::string StudyActivity::clock(const bool withTime) const {
  if (!clockTrusted || !withTime) return dayText(today, "%a %d %b");
  const time_t now = time(nullptr);
  struct tm tm {};
  localtime_r(&now, &tm);
  char buf[48];
  strftime(buf, sizeof buf, "%a %d %b  %H:%M", &tm);
  return buf;
}

std::string StudyActivity::sourceTitle(const int id) const { return study.sourceTitle(id); }

void StudyActivity::drawHeader(const char* left, const std::string& middle) const {
  const auto& metrics = UITheme::getInstance().getMetrics();
  const int w = renderer.getScreenWidth();
  renderer.drawText(NOTE_FONT, SIDE, 12, left, true, EpdFontFamily::BOLD);
  const int mw = renderer.getTextWidth(NOTE_FONT, middle.c_str());
  renderer.drawText(NOTE_FONT, (w - mw) / 2, 12, middle.c_str());
  // The battery, with its percentage, where Matcha's own screens have it.
  const int bw = renderer.getTextWidth(SMALL_FONT_ID, "100%") + metrics.batteryWidth + 14;
  GUI.drawBatteryLeft(renderer, Rect{w - SIDE - bw, 14, metrics.batteryWidth, metrics.batteryHeight}, true);
  renderer.fillRect(0, HEADER_H - 2, w, 2);
}

void StudyActivity::drawFooter(const char* back, const char* confirm, const char* left, const char* right, const char* side) const {
  const int w = renderer.getScreenWidth(), h = renderer.getScreenHeight();
  const int top = h - FOOT_H;
  if (side && *side) {  // what the two side buttons do: "name|action" pairs separated by tabs
    const int y = top - SIDE_LINE_H;
    renderer.drawLine(0, y, w, y);
    int x = SIDE;
    std::string all = side;
    size_t start = 0;
    // the gap between hints shrinks, on a narrow screen, until they all fit
    int total = 0, count = 1;
    for (size_t a = 0;;) {
      const size_t tab = all.find('\t', a);
      const std::string part = all.substr(a, tab == std::string::npos ? std::string::npos : tab - a);
      const size_t bar = part.find('|');
      total += renderer.getTextWidth(RUBY_FONT, part.substr(0, bar).c_str()) + 8 +
               (bar == std::string::npos ? 0 : renderer.getTextWidth(NOTE_FONT, part.substr(bar + 1).c_str(), EpdFontFamily::BOLD));
      if (tab == std::string::npos) break;
      a = tab + 1;
      ++count;
    }
    const int gap = count > 1 ? std::max(8, std::min(28, (w - 2 * SIDE - total) / (count - 1))) : 28;
    for (;;) {
      const size_t tab = all.find('\t', start);
      const std::string part = all.substr(start, tab == std::string::npos ? std::string::npos : tab - start);
      const size_t bar = part.find('|');
      const std::string name = part.substr(0, bar), action = bar == std::string::npos ? "" : part.substr(bar + 1);
      const int from = x;
      renderer.drawText(RUBY_FONT, x, y + 6, name.c_str());
      x += renderer.getTextWidth(RUBY_FONT, name.c_str()) + 8;
      renderer.drawText(NOTE_FONT, x, y + 3, action.c_str(), true, EpdFontFamily::BOLD);
      x += renderer.getTextWidth(NOTE_FONT, action.c_str(), EpdFontFamily::BOLD) + gap;
      // a hint that names one button is that button when tapped
      if (name == "Hold Back") taps.add(from - 10, y - 6, x - from - gap + 20, SIDE_LINE_H + 6, sumitsubo::TapZones::Hold, B_BACK);
      else if (name == "Hold Confirm") taps.add(from - 10, y - 6, x - from - gap + 20, SIDE_LINE_H + 6, sumitsubo::TapZones::Hold, B_CONFIRM);
      else if (name == "Side Up") taps.add(from - 10, y - 6, x - from - gap + 20, SIDE_LINE_H + 6, sumitsubo::TapZones::Press, B_UP);
      else if (name == "Down" || name == "Side Down") taps.add(from - 10, y - 6, x - from - gap + 20, SIDE_LINE_H + 6, sumitsubo::TapZones::Press, B_DOWN);
      if (tab == std::string::npos) break;
      start = tab + 1;
    }
  }
  renderer.fillRect(0, top, w, 2);
  const char* const names[4] = {"Back", "Confirm", "Left", "Right"};
  const char* const actions[4] = {back, confirm, left, right};
  const int cell = w / 4;
  for (int i = 0; i < 4; ++i) {
    const int x = i * cell;
    if (i) renderer.drawLine(x, top, x, h);
    const bool live = actions[i] && *actions[i];
    const int nw = renderer.getTextWidth(RUBY_FONT, names[i]);
    renderer.drawText(RUBY_FONT, x + (cell - nw) / 2, top + 6, names[i]);
    if (!live) continue;  // the cell stays, so the others never shift; it just does nothing now
    taps.add(x, top, cell, FOOT_H, std::strstr(actions[i], "(hold)") || !std::strcmp(actions[i], "Menu") ? sumitsubo::TapZones::Hold : sumitsubo::TapZones::Press, i);
    const int aw = renderer.getTextWidth(NOTE_FONT, actions[i], EpdFontFamily::BOLD);
    renderer.drawText(NOTE_FONT, x + (cell - aw) / 2, top + 22, actions[i], true, EpdFontFamily::BOLD);
  }
}

// A sentence, wrapped at any character as Japanese is: the tested part underlined (or left as a
// blank), furigana above the words that carry it. Returns the y below the last line.
int StudyActivity::drawSentence(const sumitsubo::Sentence& s, const int x0, const int y0, const int width, const int fontId,
                                const bool blankTarget, const bool draw) const {
  bool hasRuby = false;
  for (const auto& r : s.runs) hasRuby |= !r.ruby.empty();
  const int rubyH = hasRuby ? renderer.getLineHeight(RUBY_FONT) - 2 : 0;
  const int charH = renderer.getLineHeight(fontId);
  const int lineH = charH + rubyH + 4;
  const int em = renderer.getTextWidth(fontId, "国");
  int x = x0, y = y0 + rubyH;
  bool blankDrawn = false;
  // The tested word is marked as one piece per line: from where it starts on a line to where it ends.
  int markX = 0, markY = 0, markW = 0;
  const auto flush = [&] {
    if (markW > 0 && draw) drawMark(markX, markY, markW, charH, 1);
    markW = 0;
  };
  const auto mark = [&](const int px, const int py, const int pw) {
    if (markW > 0 && (py != markY || px != markX + markW)) flush();
    if (markW == 0) markX = px, markY = py;
    markW += pw;
  };
  for (const auto& run : s.runs) {
    if (!run.target) flush();
    if (run.target && blankTarget) {
      if (blankDrawn) continue;
      blankDrawn = true;
      const int bw = em * 4;
      if (x + bw > x0 + width) x = x0, y += lineH;
      if (draw) renderer.fillRect(x + 4, y + charH - 3, bw - 8, 3);
      x += bw;
      continue;
    }
    if (!run.target) blankDrawn = false;
    if (!run.ruby.empty()) {  // a word with furigana stays on one line
      const int bw = renderer.getTextWidth(fontId, run.text.c_str());
      const int rw = renderer.getTextWidth(RUBY_FONT, run.ruby.c_str());
      const int cell = std::max(bw, rw);
      if (x + cell > x0 + width && x > x0) x = x0, y += lineH;
      if (draw) {
        renderer.drawText(fontId, x + (cell - bw) / 2, y, run.text.c_str());
        renderer.drawText(RUBY_FONT, x + (cell - rw) / 2, y - rubyH, run.ruby.c_str());
      }
      if (run.target) mark(x, y, cell);
      x += cell;
      continue;
    }
    for (size_t i = 0; i < run.text.size();) {
      const size_t n = utf8Len(static_cast<unsigned char>(run.text[i]));
      const std::string ch = run.text.substr(i, n);
      i += n;
      const int cw = renderer.getTextWidth(fontId, ch.c_str());
      if (x + cw > x0 + width && x > x0 && !closesLine(ch)) x = x0, y += lineH;
      if (draw) {
        renderer.drawText(fontId, x, y, ch.c_str());
      }
      if (run.target) mark(x, y, cw);
      x += cw;
    }
  }
  flush();
  return y + lineH;
}

// The largest of three type sizes at which the sentence fits in `room` pixels of height.
int StudyActivity::fitFont(const sumitsubo::Sentence& s, const int width, const int room, const bool blankTarget) const {
  static const int sizes[] = {NOTOSERIF_16_FONT_ID, NOTOSERIF_14_FONT_ID, NOTOSERIF_12_FONT_ID};
  for (const int f : sizes)
    if (drawSentence(s, 0, 0, width, f, blankTarget, false) <= room) return f;
  return sizes[2];
}

int StudyActivity::drawWrapped(const int fontId, const std::string& text, const int x, int y, const int width, const int maxLines,
                               const bool bold) const {
  const auto style = bold ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
  for (const auto& line : renderer.wrappedText(fontId, text.c_str(), width, maxLines, style)) {
    renderer.drawText(fontId, x, y, line.c_str(), true, style);
    y += renderer.getLineHeight(fontId);
  }
  return y;
}

// The whole definition, sense by sense, for as long as there is room; `cut` says it did not fit.
int StudyActivity::drawSenses(const std::string& gloss, const int x, int y, const int width, const int bottom, bool& cut, const int from,
                              int* const shown) const {
  cut = false;
  if (shown) *shown = 0;
  const int lineH = renderer.getLineHeight(TEXT_FONT);
  std::vector<std::string> senses;
  size_t start = 0;
  for (;;) {
    const size_t bar = gloss.find(" | ", start);
    senses.push_back(gloss.substr(start, bar == std::string::npos ? std::string::npos : bar - start));
    if (bar == std::string::npos) break;
    start = bar + 3;
  }
  for (size_t i = static_cast<size_t>(std::max(0, from)); i < senses.size(); ++i) {
    const std::string text = senses.size() > 1 ? std::to_string(i + 1) + ". " + senses[i] : senses[i];
    const auto lines = renderer.wrappedText(TEXT_FONT, text.c_str(), width, 12);
    if (y + static_cast<int>(lines.size()) * lineH > bottom) {
      cut = true;
      break;
    }
    for (const auto& line : lines) {
      renderer.drawText(TEXT_FONT, x, y, line.c_str());
      y += lineH;
    }
    if (shown) ++*shown;
    y += 4;
  }
  return y;
}

// ---- drawing: screens ----------------------------------------------------------------------------

void StudyActivity::render(RenderLock&&) {
  renderer.clearScreen();
  taps.clear();
  const int w = renderer.getScreenWidth() - 2 * SIDE;
  switch (screen) {
    case Screen::Message:
      drawHeader("STUDY", "");
      drawWrapped(TEXT_FONT, message, SIDE, HEADER_H + 40, w, 10);
      drawFooter("Home", "Home", "", "", nullptr);
      break;
    case Screen::DateCheck: drawDateCheck(); break;
    case Screen::Today: drawToday(); break;
    case Screen::CardFront:
    case Screen::CardBack:
      drawCard(screen == Screen::CardBack);
      if (prefs.smooth) {
        renderer.displayBuffer();
        smoothCard(screen == Screen::CardBack);
        return;
      }
      break;
    case Screen::Entry: {
      drawHeader(kindName(card.kind), "in full");
      if (card.kind == Kind::Kanji) {
        drawKanjiAnswer(HEADER_H + 20, renderer.getScreenHeight() - FOOT_H - 10, 12);
        drawFooter("Back", "Back", "", "", nullptr);
        break;
      }
      int y = HEADER_H + 20;
      y = drawHeadline(y, w) + 6;
      drawSenses(card.gloss, SIDE, y, w, renderer.getScreenHeight() - FOOT_H - 10, entryCut, entryFrom, &entryShown);
      drawFooter("Back", "Back", entryFrom > 0 ? "First" : "", entryCut ? "More" : "", nullptr);
      break;
    }
    case Screen::Menu: {
      drawHeader(kindName(card.kind), "this card");
      int y = HEADER_H + 40;
      const int rowH = renderer.getLineHeight(TEXT_FONT) + 22;
      const auto rows = menuRows();
      for (int i = 0; i < static_cast<int>(rows.size()); ++i) {
        taps.add(0, y - 8, renderer.getScreenWidth(), rowH, sumitsubo::TapZones::Item, T_ROW, i);
        if (i == menuCursor) renderer.fillRect(SIDE - 8, y - 8, w + 16, rowH - 6);
        renderer.drawText(TEXT_FONT, SIDE, y, rows[static_cast<size_t>(i)].label, i != menuCursor);
        y += rowH;
      }
      if (card.kind == Kind::Word)
        drawWrapped(NOTE_FONT, "A word you need to say gets a second card, which gives the meaning and asks for the word. It arrives with the next sync.", SIDE,
                    y + 10, w, 4);
      drawFooter("Cancel", "Choose", "", "", "Side Up / Down|move");
      break;
    }
    case Screen::Done: drawDone(); break;
    case Screen::Sources: drawSources(); break;
    case Screen::Options: drawOptions(); break;
    case Screen::Grammar: drawGrammar(); break;
    case Screen::GrammarEntry: drawGrammarEntry(); break;
    case Screen::GrammarDict: drawGrammarDict(); break;
    case Screen::Phrases: drawPhrases(); break;
  }
  renderer.displayBuffer();
}

void StudyActivity::drawDateCheck() const {
  const int w = renderer.getScreenWidth() - 2 * SIDE;
  drawHeader("STUDY", "");
  int y = HEADER_H + 50;
  y = drawWrapped(TEXT_FONT, "The clock may be wrong. Reviews are scheduled by day, so the date has to be right.", SIDE, y, w, 4);
  y += 30;
  renderer.drawText(TEXT_FONT, SIDE, y, "Is today");
  y += renderer.getLineHeight(TEXT_FONT) + 14;
  renderer.drawText(WORD_FONT, SIDE, y, dayText(today, "%A").c_str(), true, EpdFontFamily::BOLD);
  y += renderer.getLineHeight(WORD_FONT) + 4;
  renderer.drawText(WORD_FONT, SIDE, y, (dayText(today, "%d %B %Y") + " ?").c_str(), true, EpdFontFamily::BOLD);
  y += renderer.getLineHeight(WORD_FONT) + 30;
  if (study.lastReviewDay())
    drawWrapped(NOTE_FONT, "Your last review was recorded on " + dayText(study.lastReviewDay(), "%A %d %B") + ".", SIDE, y, w, 2);
  drawFooter("Home", "Yes", "", "Yes", "Side Up / Down|a day later / earlier");
}

void StudyActivity::drawToday() const {
  const int sw = renderer.getScreenWidth(), w = sw - 2 * SIDE;
  drawHeader("STUDY", clock(true));
  const auto c = todayCounts;
  int y = HEADER_H + 34;
  const int boxW = (w - 14) / 2, boxH = 118;
  const std::string nums[2] = {std::to_string(c.reviews), std::to_string(c.fresh)};
  const char* const names[2] = {"reviews due", "new today"};
  for (int i = 0; i < 2; ++i) {
    const int x = SIDE + i * (boxW + 14);
    renderer.drawRect(x, y, boxW, boxH, 2, true);
    renderer.drawTextScaled(WORD_FONT, x + 16, y + 10, nums[i].c_str(), 448, true, EpdFontFamily::BOLD);
    renderer.drawText(NOTE_FONT, x + 16, y + boxH - 34, names[i]);
  }
  y += boxH + 26;
  const int minutes = std::max(1, (c.reviews + c.fresh) * 19 / 60);
  renderer.drawText(TEXT_FONT, SIDE, y, ("About " + std::to_string(minutes) + (minutes == 1 ? " minute." : " minutes.")).c_str());
  y += renderer.getLineHeight(TEXT_FONT) + 26;
  renderer.drawText(RUBY_FONT, SIDE, y, "REVIEWS", true, EpdFontFamily::BOLD);
  y += renderer.getLineHeight(RUBY_FONT) + 6;
  std::string kinds = std::to_string(c.byKind[0]) + " word  -  " + std::to_string(c.byKind[1]) + " kanji  -  " +
                      std::to_string(c.byKind[2]) + " collocation  -  " + std::to_string(c.byKind[3]) + " contrast";
  if (c.byKind[5] > 0) kinds += "  -  " + std::to_string(c.byKind[5]) + " say it";
  if (c.byKind[6] > 0) kinds += "  -  " + std::to_string(c.byKind[6]) + " grammar";
  y = drawWrapped(NOTE_FONT, kinds, SIDE, y, w, 2) + 30;   // two lines on a narrow screen
  if (taps.enabled) {  // where Confirm cannot be held (it is the power button too), the options are a tap away
    const int below = drawWrapped(NOTE_FONT, "To study one source only, or to see how far along each one is, open Sources.", SIDE, y, w, 3) + 18;
    const int bw = renderer.getTextWidth(TEXT_FONT, "Options", EpdFontFamily::BOLD) + 36, bh = renderer.getLineHeight(TEXT_FONT) + 16;
    renderer.drawRect(SIDE, below, bw, bh);
    renderer.drawText(TEXT_FONT, SIDE + 18, below + 8, "Options", true, EpdFontFamily::BOLD);
    taps.add(SIDE - 8, below - 8, bw + 16, bh + 16, sumitsubo::TapZones::Hold, B_CONFIRM);
  } else {
    drawWrapped(NOTE_FONT, "To study one source only, or to see how far along each one is, open Sources. Hold Confirm for the options.", SIDE, y, w, 3);
  }
  drawFooter("Home", "Start", "Sources", "Start", "Side Down|phrases to say");
}

// A second pass over a card that is already on the screen in black and white: the letters are
// drawn again into two planes that tell the panel which of their edge pixels are light or dark
// grey (the reader's own text smoothing, in its plain whole-screen form). Anything drawn in
// black leaves the planes untouched, so the whole card can simply be drawn again.
void StudyActivity::smoothCard(const bool back) {
  renderer.waitRefreshComplete();
  if (!renderer.storeBwBuffer()) return;  // no memory to set the page aside: it stays black and white
  for (int plane = 0; plane < 2; ++plane) {
    renderer.clearScreen(0x00);
    renderer.setRenderMode(plane == 0 ? GfxRenderer::GRAYSCALE_LSB : GfxRenderer::GRAYSCALE_MSB);
    drawCard(back);
    if (plane == 0) renderer.copyGrayscaleLsbBuffers();
    else renderer.copyGrayscaleMsbBuffers();
  }
  renderer.displayGrayBuffer();
  renderer.setRenderMode(GfxRenderer::BW);
  renderer.restoreBwBuffer();
}

// The tested word in its sentence, or the tested kanji in its word, marked the way Options says.
// (x, y, w, h) is the text's own box; scale is 2 for the large word of a kanji card.
void StudyActivity::drawMark(const int x, const int y, const int w, const int h, const int scale) const {
  switch (prefs.mark) {
    case 1: {  // a grey ground: one pixel in eight, in a staggered grid, which leaves the strokes clean
      const int x0 = x - 2 * scale, x1 = x + w + 2 * scale, y0 = y - scale, y1 = y + h + 2 * scale;
      for (int py = y0; py < y1; ++py) {
        if (py & 1) continue;
        for (int px = x0 + ((py & 2) ? 2 : 0) - (x0 & 3) + 4; px < x1; px += 4) renderer.drawPixel(px, py);
      }
      break;
    }
    case 2:
      renderer.drawRoundedRect(x - 3 * scale, y - 2 * scale, w + 6 * scale, h + 5 * scale, 2 * scale, 6 * scale, true);
      break;
    case 3:
      renderer.fillRect(x, y + h - 2, w, 6 * scale);
      break;
    default:
      renderer.fillRect(x, y + h - 3, w, 3 * scale);
  }
}

// Hold Back on a card: this sentence is no good. The card comes back with its next sentence, or
// steps aside for today when it has no other.
void StudyActivity::badSentence() {
  if (card.sentences.empty()) return;
  study.mark(sumitsubo::Study::Mark::BadSentence);
  nextCard();
}

void StudyActivity::drawOptions() const {
  const int w = renderer.getScreenWidth() - 2 * SIDE;
  drawHeader("STUDY", "options");
  const char* const names[OPTIONS_N] = {"Button hints on cards", "Books: mark new words", "Books: furigana where needed",
                                        "Tilt to answer a card", "Cards: smooth letters", "Cards: the tested word"};
  const char* const notes[OPTIONS_N] = {
      "Also switched by holding Side Down on a card.",
      "A line by each word still new to you, in books the desktop sent.",
      "Furigana is left off words you know well.",
      "Flick as to turn a page: forward Good, back Again, up Easy, down Hard. Needs tilt page turn in Settings.",
      "Grey at the edges of letters; a card settles a moment later.",
      "",
  };
  const bool values[OPTIONS_N] = {prefs.hints, prefs.markNew, prefs.furiganaNeeded, prefs.tilt, prefs.smooth, false};
  int y = HEADER_H + 28;
  for (int i = 0; i < OPTIONS_N; ++i) {
    const int top = y;
    const int rowH = renderer.getLineHeight(TEXT_FONT) + 14;
    if (i == optionCursor) renderer.fillRect(SIDE - 8, top - 6, w + 16, rowH);
    const char* const v = i == MARK_OPTION ? (prefs.mark == 2 ? "Box" : prefs.mark == 3 ? "Underline" : prefs.mark == 1 ? "Grey" : "Thin line")
                                           : values[i] ? "On" : "Off";
    const int vw = renderer.getTextWidth(TEXT_FONT, v, EpdFontFamily::BOLD);
    renderer.drawText(TEXT_FONT, SIDE, y, renderer.truncatedText(TEXT_FONT, names[i], w - vw - 14, EpdFontFamily::BOLD).c_str(), i != optionCursor, EpdFontFamily::BOLD);
    renderer.drawText(TEXT_FONT, SIDE + w - vw, y, v, i != optionCursor, EpdFontFamily::BOLD);
    y += rowH + 4;
    y = drawWrapped(NOTE_FONT, notes[i], SIDE, y, w, 3) + 22;
    taps.add(0, top - 6, renderer.getScreenWidth(), y - top - 4, sumitsubo::TapZones::Item, T_ROW, i);
  }
  drawFooter("Back", "Change", "", "", "Side Up / Down|move");
}

void StudyActivity::drawCard(const bool back) const {
  drawHeader(kindName(card.kind), std::to_string(study.position()) + " / " + std::to_string(study.length()));
  int bottom = renderer.getScreenHeight() - 10;
  if (!hintsHidden) bottom = renderer.getScreenHeight() - FOOT_H - SIDE_LINE_H - 8;
  const_cast<StudyActivity*>(this)->definitionCut = false;
  if (card.kind == Kind::Kanji) drawKanji(back, HEADER_H + 20, bottom);
  else if (card.kind == Kind::Contrast) drawContrast(back, HEADER_H + 20, bottom);
  else drawWordLike(back, HEADER_H + 20, bottom);
  if (hintsHidden) return;
  if (!back) {
    const bool many = card.sentences.size() > 1;
    const bool has = !card.sentences.empty();
    taps.add(0, HEADER_H, renderer.getScreenWidth(), renderer.getScreenHeight() - FOOT_H - SIDE_LINE_H - HEADER_H, sumitsubo::TapZones::Press, B_CONFIRM);
    drawFooter(study.canUndo() ? "Undo" : "Leave", "Show", card.kind == Kind::Produce && !kanaHint ? "Hint" : "Show", "Show",
               many ? "Side Up / Down|next sentence\tHold Back|bad one" : has ? "Hold Back|bad sentence" : "");
  } else {
    drawFooter(study.canUndo() ? "Undo" : "Leave", definitionCut ? "Show all" : taps.enabled ? "Menu" : "Menu (hold)", "Again", "Good",
               card.sentences.empty() ? "Side Up|Easy\tSide Down|Hard" : "Side Up|Easy\tDown|Hard\tHold Back|bad sentence");
  }
}

// The word, large, with its reading smaller beside it (none for a word written in kana), and under
// it what kind of word it is. Returns where the meaning starts.
int StudyActivity::drawHeadline(int y, const int w) const {
  if (renderer.getTextWidth(WORD_FONT, card.head.c_str(), EpdFontFamily::BOLD) > w) {
    // a set phrase or a pattern with its variants: too long for the large type, so on up to three lines of the smaller
    y = drawWrapped(BODY_FONT, card.head, SIDE, y, w, 3, true) + 4;
  } else {
    renderer.drawText(WORD_FONT, SIDE, y, card.head.c_str(), true, EpdFontFamily::BOLD);
    const int hw = renderer.getTextWidth(WORD_FONT, card.head.c_str(), EpdFontFamily::BOLD);
    const bool reading = !kanaOnly(card.head) && card.reading != card.head && !card.reading.empty();
    const bool beside = reading && hw + 18 + renderer.getTextWidth(BODY_FONT, card.reading.c_str()) <= w;
    if (beside)
      renderer.drawText(BODY_FONT, SIDE + hw + 18, y + renderer.getLineHeight(WORD_FONT) - renderer.getLineHeight(BODY_FONT) - 2, card.reading.c_str());
    y += renderer.getLineHeight(WORD_FONT) + 4;
    if (reading && !beside) y = drawWrapped(BODY_FONT, card.reading, SIDE, y - 2, w, 2) + 4;  // a long word: its reading in full, underneath
  }
  if (!card.wordClass.empty() || !card.kinds.empty()) {
    int x = SIDE;
    const int lh = renderer.getLineHeight(RUBY_FONT);
    if (!card.kinds.empty()) {  // a four-character word, a proverb, an idiom: in a frame
      const int kw = renderer.getTextWidth(RUBY_FONT, card.kinds.c_str());
      renderer.drawRect(x, y, kw + 14, lh + 6);
      renderer.drawText(RUBY_FONT, x + 7, y + 3, card.kinds.c_str());
      x += kw + 14 + 12;
    }
    renderer.drawText(RUBY_FONT, x, y + 3, renderer.truncatedText(RUBY_FONT, card.wordClass.c_str(), SIDE + w - x).c_str());
    y += lh + 12;
  } else {
    y += 6;
  }
  return y;
}

// The word's family, when it has one: the block and other words of yours built on it ("〜率: 透過率 吸収率").
int StudyActivity::drawFamily(int y, const int w) const {
  if (card.family.empty()) return y;
  renderer.drawText(NOTE_FONT, SIDE, y, renderer.truncatedText(NOTE_FONT, card.family.c_str(), w).c_str());
  return y + renderer.getLineHeight(NOTE_FONT) + 8;
}

// Every reading the kanji has, on then kun, the one this card asks for in bold and framed.
int StudyActivity::drawReadings(int y, const int w) const {
  if (card.ons.empty() && card.kuns.empty()) return y;
  const int lh = renderer.getLineHeight(TEXT_FONT), labelH = renderer.getLineHeight(RUBY_FONT);
  int x = SIDE, lines = 1;
  bool marked = false;
  for (const auto& group : {std::make_pair("on", &card.ons), std::make_pair("kun", &card.kuns)}) {
    if (group.second->empty()) continue;
    const int lw = renderer.getTextWidth(RUBY_FONT, group.first) + 8;
    if (x > SIDE && x + lw + 40 > SIDE + w) x = SIDE, y += lh + 6, ++lines;
    if (lines > 3) break;
    renderer.drawText(RUBY_FONT, x, y + lh - labelH - 2, group.first);
    x += lw;
    for (size_t at = 0; at < group.second->size();) {
      size_t end = group.second->find(' ', at);
      if (end == std::string::npos) end = group.second->size();
      const std::string one = group.second->substr(at, end - at);
      at = end + 1;
      if (one.empty()) continue;
      const bool tested = !marked && plainReading(one) == card.reading;
      const auto style = tested ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
      const int rw = renderer.getTextWidth(TEXT_FONT, one.c_str(), style);
      if (x + rw > SIDE + w) x = SIDE, y += lh + 6, ++lines;
      if (lines > 3) break;
      if (tested) {
        renderer.drawRect(x - 5, y - 2, rw + 10, lh + 4, 2, true);
        marked = true;
      }
      renderer.drawText(TEXT_FONT, x, y, one.c_str(), true, style);
      x += rw + 16;
    }
    x += 10;
  }
  return y + lh + 10;
}

void StudyActivity::drawWordLike(const bool back, const int top, const int bottom) const {
  const int w = renderer.getScreenWidth() - 2 * SIDE;
  const bool produce = card.kind == Kind::Produce;
  const bool colloc = card.kind == Kind::Colloc || produce;  // the tested part is left out on the front
  // What a "say it" card asks with, under its sentence: the meaning, and what kind of word is wanted.
  const std::string prompt = produce ? sumitsubo::sayPrompt(card.gloss) : std::string();
  const int promptLines = produce ? static_cast<int>(renderer.wrappedText(TEXT_FONT, prompt.c_str(), w - 24, 3).size()) : 0;
  const int promptH = produce ? promptLines * renderer.getLineHeight(TEXT_FONT) + renderer.getLineHeight(BODY_FONT) + 30 : 0;
  const int room = bottom - top - 230 - promptH;  // what the question may take, leaving the answer its share
  int y = top;
  if (!card.sentences.empty()) {
    const auto& s = card.sentences[0];
    y = drawSentence(s, SIDE, y, w, fitFont(s, w, room - 30, colloc), colloc && !back);
    if (colloc && !produce && study.currentIsYoung() && !card.extra.empty()) {  // the hint fades once the card is mature
      const std::string hint = "Hint: " + card.extra;
      const int hw = renderer.getTextWidth(NOTE_FONT, hint.c_str());
      renderer.drawRect(SIDE, y + 4, hw + 20, renderer.getLineHeight(NOTE_FONT) + 10);
      renderer.drawText(NOTE_FONT, SIDE + 10, y + 9, hint.c_str());
      y += renderer.getLineHeight(NOTE_FONT) + 20;
    }
    std::string where = sourceTitle(s.source);
    if (!s.place.empty()) where += "  -  " + s.place;
    if (card.sentences.size() > 1)
      where += "  -  sentence " + std::to_string(study.sentenceIndex() % static_cast<int>(card.sentences.size()) + 1) + " of " +
               std::to_string(card.sentences.size());
    renderer.drawText(RUBY_FONT, SIDE, y + 4, renderer.truncatedText(RUBY_FONT, where.c_str(), w).c_str());
    y += renderer.getLineHeight(RUBY_FONT) + 4;
  } else if (!produce) {
    renderer.drawText(WORD_FONT, SIDE, y, card.head.c_str());
    y += renderer.getLineHeight(WORD_FONT);
  }
  if (produce) {  // "Say:" and the meaning in a frame, the word's class under it, and the hint when asked for
    y += 10;
    const int boxTop = y;
    renderer.drawText(RUBY_FONT, SIDE + 12, y + 8, "SAY", true, EpdFontFamily::BOLD);
    const int labelW = renderer.getTextWidth(RUBY_FONT, "SAY", EpdFontFamily::BOLD) + 14;
    y = drawWrapped(TEXT_FONT, prompt, SIDE + 12 + labelW, y + 6, w - 24 - labelW, 3, true) + 6;
    renderer.drawRect(SIDE, boxTop, w, y - boxTop, 2, true);
    y += 6;
    // One line under the frame, there whether or not it is filled, so that nothing moves when the
    // hint is asked for or the card is turned: the word's class, then how the answer starts.
    const int lineH = renderer.getLineHeight(BODY_FONT);
    int x = SIDE;
    if (!card.wordClass.empty() && !back) {  // on the back it stands under the answer
      renderer.drawText(RUBY_FONT, x, y + lineH - renderer.getLineHeight(RUBY_FONT) - 4, card.wordClass.c_str());
      x += renderer.getTextWidth(RUBY_FONT, card.wordClass.c_str()) + 24;
    }
    if (kanaHint && !back) {
      renderer.drawText(RUBY_FONT, x, y + lineH - renderer.getLineHeight(RUBY_FONT) - 4, "starts with");
      x += renderer.getTextWidth(RUBY_FONT, "starts with") + 10;
      renderer.drawText(BODY_FONT, x, y, sumitsubo::firstChar(card.reading.empty() ? card.head : card.reading).c_str(), true, EpdFontFamily::BOLD);
    }
    y += lineH + 2;
  }
  // The answer area starts under the question, at the same place before and after it is shown.
  const int answerTop = std::max(top + 200, y + 12);
  for (int x = SIDE; x < SIDE + w; x += 8) renderer.drawLine(x, answerTop, x + 4, answerTop);
  if (!back) return;
  y = answerTop + 16;
  y = drawHeadline(y, w);
  y = drawFamily(y, w);
  if (produce && !card.extra.empty()) {  // other words that answer the same prompt: not a miss
    y = drawWrapped(NOTE_FONT, "Also: " + card.extra, SIDE, y, w, 2) + 8;
  }
  bool cut = false;
  drawSenses(card.gloss, SIDE, y, w, bottom - 24, cut);
  if (cut) {
    const char* more = "... more senses: Confirm shows all";
    renderer.drawText(NOTE_FONT, SIDE + w - renderer.getTextWidth(NOTE_FONT, more, EpdFontFamily::BOLD), bottom - 22, more, true, EpdFontFamily::BOLD);
  }
  const_cast<StudyActivity*>(this)->definitionCut = cut;
}

void StudyActivity::drawKanji(const bool back, const int top, const int bottom) const {
  const int sw = renderer.getScreenWidth(), w = sw - 2 * SIDE;
  const std::string word = card.words.empty() ? card.head : card.words[0].word;
  // The word, large and centred, the tested kanji underlined.
  // Each character comes from the deck's own large drawings when it has them (true size, four
  // greys); one it lacks is the reader font enlarged, which is rougher.
  constexpr uint16_t SCALE = 640;  // 2.5 x
  std::vector<std::pair<std::string, const sumitsubo::BigGlyph*>> parts;
  int total = 0;
  for (size_t i = 0; i < word.size();) {
    const size_t n = utf8Len(static_cast<unsigned char>(word[i]));
    parts.emplace_back(word.substr(i, n), nullptr);
    i += n;
  }
  // On the front the word stands alone and is drawn as large as the width allows, from the larger
  // drawings when the deck has them and the word is short enough to keep them all in memory. On
  // the back, where the answer needs the room, it keeps its usual size. Only one set of drawings
  // is held at a time.
  auto* self = const_cast<StudyActivity*>(this);
  bool front = !back && self->bigFront.ready() && parts.size() <= 4;
  if (front)
    for (auto& part : parts) front = front && self->bigFront.find(sumitsubo::firstCodepoint(part.first)) != nullptr;
  (front ? self->big : self->bigFront).forget();
  auto& bigGlyphs = front ? self->bigFront : self->big;
  // looked up in one go: a later lookup may move the few glyphs that are kept
  bool allBig = front || (bigGlyphs.ready() && parts.size() <= 8);
  for (auto& part : parts) allBig = allBig && bigGlyphs.find(sumitsubo::firstCodepoint(part.first)) != nullptr;
  for (auto& part : parts) {
    if (allBig) part.second = bigGlyphs.find(sumitsubo::firstCodepoint(part.first));
    total += part.second ? part.second->advance : renderer.getTextWidthScaled(WORD_FONT, part.first.c_str(), SCALE);
  }
  // 256 is full size: a word wider than the screen is drawn smaller, each pixel the mean of what it covers
  const int zoom = allBig && total > w ? std::max(64, 256 * w / total) : 256;
  total = total * zoom / 256;
  int x = (sw - total) / 2;
  const int bigH = (allBig ? bigGlyphs.lineHeight() : renderer.getLineHeightScaled(WORD_FONT, SCALE)) * zoom / 256;
  const auto mode = renderer.getRenderMode();
  for (const auto& part : parts) {
    const std::string& ch = part.first;
    int cw;
    if (const sumitsubo::BigGlyph* g = part.second) {
      cw = g->advance * zoom / 256;
      const int outW = (g->width * zoom + 255) / 256, outH = (g->height * zoom + 255) / 256;
      for (int gy = 0; gy < outH; ++gy) {
        for (int gx = 0; gx < outW; ++gx) {
          uint8_t level;
          if (zoom == 256) {
            level = g->level(gx, gy);
          } else {
            const int x0 = gx * 256 / zoom, x1 = std::min(g->width, std::max(x0 + 1, (gx + 1) * 256 / zoom));
            const int y0 = gy * 256 / zoom, y1 = std::min(g->height, std::max(y0 + 1, (gy + 1) * 256 / zoom));
            int sum = 0, n = 0;
            for (int sy = y0; sy < y1; ++sy)
              for (int sx = x0; sx < x1; ++sx) sum += g->level(sx, sy), ++n;
            level = n ? static_cast<uint8_t>((sum * 2 + n) / (2 * n)) : 0;
          }
          if (!level) continue;
          const int px = x + g->left * zoom / 256 + gx, py = top + 6 + g->top * zoom / 256 + gy;
          // As the reader draws its own letters: every inked pixel black first, then the two grey
          // planes say which of them are to be lightened. Without smoothing, the faint edge is left off.
          if (mode == GfxRenderer::BW) {
            if (prefs.smooth || level >= 2) renderer.drawPixel(px, py, true);
          } else if (mode == GfxRenderer::GRAYSCALE_MSB) {
            if (level == 1 || level == 2) renderer.drawPixel(px, py, false);
          } else if (level == 2) {
            renderer.drawPixel(px, py, false);
          }
        }
      }
    } else {
      cw = renderer.getTextWidthScaled(WORD_FONT, ch.c_str(), SCALE);
      renderer.drawTextScaled(WORD_FONT, x, top + 6, ch.c_str(), SCALE);
    }
    if (ch == card.head && word != card.head && mode == GfxRenderer::BW) drawMark(x, top + 6, cw, bigH, 2);
    x += cw;
  }
  int y = top + bigH + 30;
  if (!card.sentence.empty()) {
    const int room = bottom - y - 230;
    y = drawSentence(card.sentence, SIDE, y, w, fitFont(card.sentence, w, room - 30, false), false);
    renderer.drawText(RUBY_FONT, SIDE, y + 4,
                      renderer.truncatedText(RUBY_FONT, (sourceTitle(card.sentence.source) + "  -  " + card.sentence.place).c_str(), w).c_str());
    y += renderer.getLineHeight(RUBY_FONT) + 4;
  }
  const int answerTop = std::max(top + 200, y + 12);
  for (int dx = SIDE; dx < SIDE + w; dx += 8) renderer.drawLine(dx, answerTop, dx + 4, answerTop);
  if (!back) return;
  y = answerTop + 14;
  const bool cut = drawKanjiAnswer(y, bottom, 3);
  const_cast<StudyActivity*>(this)->definitionCut = cut;
}

// The kanji with its reading and meaning, then every word of yours that uses the reading, the one
// from the front first. Each word has its reading beside it and its meaning underneath, in full
// for up to `maxLines` lines. Returns true when something did not fit (Confirm then shows all).
bool StudyActivity::drawKanjiAnswer(int y, const int bottom, const int maxLines) const {
  const int w = renderer.getScreenWidth() - 2 * SIDE;
  const int noteH = renderer.getLineHeight(NOTE_FONT);
  bool cut = false;
  auto meaning = [&](std::string gloss, const int x, int yy, const int width) {
    for (size_t at; (at = gloss.find(" | ")) != std::string::npos;) gloss.replace(at, 3, "  /  ");
    const auto all = renderer.wrappedText(NOTE_FONT, gloss.c_str(), width, 12);
    const auto lines = renderer.wrappedText(NOTE_FONT, gloss.c_str(), width, maxLines);
    cut |= all.size() > lines.size();
    for (const auto& line : lines) {
      renderer.drawText(NOTE_FONT, x, yy, line.c_str());
      yy += noteH;
    }
    return yy;
  };
  renderer.drawText(WORD_FONT, SIDE, y, card.head.c_str(), true, EpdFontFamily::BOLD);
  const int hw = renderer.getTextWidth(WORD_FONT, card.head.c_str(), EpdFontFamily::BOLD);
  renderer.drawText(WORD_FONT, SIDE + hw + 14, y, card.reading.c_str(), true, EpdFontFamily::BOLD);
  if (card.strokes > 0) {
    const std::string strokes = std::to_string(card.strokes) + (card.strokes == 1 ? " stroke" : " strokes");
    renderer.drawText(RUBY_FONT, SIDE + w - renderer.getTextWidth(RUBY_FONT, strokes.c_str()), y + renderer.getLineHeight(WORD_FONT) - renderer.getLineHeight(RUBY_FONT) - 4,
                      strokes.c_str());
  }
  y += renderer.getLineHeight(WORD_FONT) + 4;
  y = drawReadings(y, w);
  y = drawFamily(y, w);
  y = meaning(card.gloss, SIDE, y, w) + 8;
  bool first = true;
  const int headH = renderer.getLineHeight(BODY_FONT);
  for (const auto& wd : card.words) {
    if (wd.word == card.head && wd.reading == card.reading) continue;  // the kanji as a word of its own: already above
    if (y + headH + noteH + 12 > bottom) {
      cut = true;
      break;
    }
    renderer.drawLine(SIDE, y, SIDE + w, y);
    const auto style = first ? EpdFontFamily::BOLD : EpdFontFamily::REGULAR;
    renderer.drawText(BODY_FONT, SIDE, y + 6, renderer.truncatedText(BODY_FONT, wd.word.c_str(), w, style).c_str(), true, style);
    const int ww = renderer.getTextWidth(BODY_FONT, wd.word.c_str(), style);
    int below = y + 6 + headH;
    if (ww + 18 + renderer.getTextWidth(TEXT_FONT, wd.reading.c_str(), style) <= w) {
      renderer.drawText(TEXT_FONT, SIDE + ww + 18, y + 9, wd.reading.c_str(), true, style);
    } else {  // a long word: its reading underneath, not cut off at the edge
      renderer.drawText(TEXT_FONT, SIDE, below, renderer.truncatedText(TEXT_FONT, wd.reading.c_str(), w, style).c_str(), true, style);
      below += renderer.getLineHeight(TEXT_FONT) + 2;
    }
    y = meaning(wd.gloss, SIDE, below, w) + 6;
    first = false;
  }
  return cut;
}

void StudyActivity::drawContrast(const bool back, const int top, const int bottom) const {
  const int w = renderer.getScreenWidth() - 2 * SIDE;
  const size_t n = card.members.size();
  if (n == 0) return;
  const bool kanji = card.head == "look" || card.head == "read";
  if (kanji) {  // two by two, the kanji large, each with a word that uses it
    const int cellW = (w - 14) / 2, cellH = std::min(250, (bottom - top - 14) / 2);
    constexpr uint16_t SCALE = 640;
    for (size_t i = 0; i < n && i < 4; ++i) {
      const auto& m = card.members[i];
      const int x = SIDE + static_cast<int>(i % 2) * (cellW + 14), y = top + static_cast<int>(i / 2) * (cellH + 14);
      renderer.drawRect(x, y, cellW, cellH, 2, true);
      const int kw = renderer.getTextWidthScaled(WORD_FONT, m.head.c_str(), SCALE);
      renderer.drawTextScaled(WORD_FONT, x + (cellW - kw) / 2, y + 6, m.head.c_str(), SCALE, true, EpdFontFamily::BOLD);
      int ty = y + 12 + renderer.getLineHeightScaled(WORD_FONT, SCALE);
      const int ww = renderer.getTextWidth(BODY_FONT, m.word.c_str());
      renderer.drawText(BODY_FONT, x + (cellW - ww) / 2, ty, m.word.c_str());
      if (!back) continue;
      ty += renderer.getLineHeight(BODY_FONT) + 2;
      const int rw = renderer.getTextWidth(TEXT_FONT, m.reading.c_str(), EpdFontFamily::BOLD);
      renderer.drawText(TEXT_FONT, x + (cellW - rw) / 2, ty, m.reading.c_str(), true, EpdFontFamily::BOLD);
      ty += renderer.getLineHeight(TEXT_FONT);
      const std::string g = renderer.truncatedText(RUBY_FONT, m.gloss.c_str(), cellW - 12);
      renderer.drawText(RUBY_FONT, x + (cellW - renderer.getTextWidth(RUBY_FONT, g.c_str())) / 2, ty, g.c_str());
    }
    return;
  }
  // Words: stacked, each with its sentence; the answer adds reading, role and meaning.
  const int rowH = std::min(200, (bottom - top - 14 * static_cast<int>(std::min<size_t>(n, 4) - 1)) / static_cast<int>(std::min<size_t>(n, 4)));
  for (size_t i = 0; i < n && i < 4; ++i) {
    const auto& m = card.members[i];
    const int y = top + static_cast<int>(i) * (rowH + 14);
    renderer.drawRect(SIDE, y, w, rowH, 2, true);
    int ty = y + 10;
    renderer.drawText(WORD_FONT, SIDE + 14, ty, m.word.c_str(), true, EpdFontFamily::BOLD);
    if (back) {
      const int ww = renderer.getTextWidth(WORD_FONT, m.word.c_str(), EpdFontFamily::BOLD);
      const std::string r = m.role.empty() ? m.reading : m.reading + "  (" + m.role + ")";
      renderer.drawText(TEXT_FONT, SIDE + 14 + ww + 16, ty + 6, r.c_str(), true, EpdFontFamily::BOLD);
    }
    ty += renderer.getLineHeight(WORD_FONT) + 4;
    const int lineH = renderer.getLineHeight(NOTE_FONT);
    // The sentence sits at the foot of the row, in the largest type that fits two lines; one that
    // would not fit even small is left out.
    int sentFont = 0, sentH = 0;
    if (!m.sentence.empty()) {
      sentFont = fitFont(m.sentence, w - 28, rowH / 2, false);
      sentH = drawSentence(m.sentence, 0, 0, w - 28, sentFont, false, false);
      if (sentH > rowH / 2) sentFont = 0, sentH = 0;
    }
    const int room = y + rowH - 8 - ty - sentH;
    if (back) {
      for (const auto& line : renderer.wrappedText(NOTE_FONT, m.gloss.c_str(), w - 28, std::max(1, room / lineH))) {
        renderer.drawText(NOTE_FONT, SIDE + 14, ty, line.c_str());
        ty += lineH;
      }
    }
    if (sentFont) drawSentence(m.sentence, SIDE + 14, y + rowH - sentH - 4, w - 28, sentFont, false);
  }
}

void StudyActivity::drawDone() const {
  const int w = renderer.getScreenWidth() - 2 * SIDE;
  drawHeader("STUDY", clock(true));
  const auto s = doneSummary;
  const bool one = study.partial();
  int y = HEADER_H + 36;
  y = drawWrapped(WORD_FONT, one ? "Done with " + sessionName + "." : "Done for today.", SIDE, y, w, 3, true);
  y += 22;
  const int lineH = renderer.getLineHeight(TEXT_FONT) + 6;
  renderer.drawText(TEXT_FONT, SIDE, y, (std::to_string(s.cards) + " cards").c_str());
  y += lineH;
  renderer.drawText(TEXT_FONT, SIDE, y,
                    (std::to_string(s.good) + " Good  -  " + std::to_string(s.easy) + " Easy  -  " + std::to_string(s.hard) + " Hard  -  " +
                     std::to_string(s.again) + " Again").c_str());
  y += lineH;
  renderer.drawText(TEXT_FONT, SIDE, y, (std::to_string(s.started) + " new cards started").c_str());
  y += lineH + 16;
  renderer.drawLine(SIDE, y, SIDE + w, y);
  y += 18;
  renderer.drawText(TEXT_FONT, SIDE, y, ("Tomorrow: " + std::to_string(s.dueTomorrow) + " reviews due.").c_str());
  y += lineH + 24;
  const char* left = "";
  if (one && s.leftElsewhere + s.newElsewhere > 0) {
    renderer.drawRect(SIDE, y, w, 2 * lineH + 20, 2, true);
    renderer.drawText(TEXT_FONT, SIDE + 14, y + 10,
                      (std::to_string(s.leftElsewhere) + " reviews from other sources are still due today.").c_str(), true, EpdFontFamily::BOLD);
    renderer.drawText(NOTE_FONT, SIDE + 14, y + 12 + lineH, ("and " + std::to_string(s.newElsewhere) + " new cards").c_str());
    left = "Continue";
  } else if (study.settings().moreNew == "free" || (study.settings().moreNew == "once" && !offeredMore)) {
    left = "More new";
  }
  drawFooter("Home", "Home", "Sources", left, nullptr);
}

void StudyActivity::drawSources() const {
  const int w = renderer.getScreenWidth() - 2 * SIDE;
  const auto& list = rows();
  const int n = static_cast<int>(list.size());
  const int page = sourceCursor / SOURCES_PER_PAGE, first = page * SOURCES_PER_PAGE;
  const int lastShown = std::min(n, first + SOURCES_PER_PAGE);
  static const char* const names[3] = {"SOURCES", "BY TAG", "BY SERIES"};
  static const char* const shorter[3] = {"Sources", "By tag", "By series"};
  drawHeader(names[sourcePage], n ? std::to_string(first + 1) + " - " + std::to_string(lastShown) + " of " + std::to_string(n) : "");
  const auto t = wordTotals;
  int y = HEADER_H + 10;
  renderer.drawText(RUBY_FONT, SIDE, y,
                    ("Your words: " + std::to_string(t.mature) + " mature  -  " + std::to_string(t.young) + " young  -  " + std::to_string(t.fresh) + " new").c_str());
  y += renderer.getLineHeight(RUBY_FONT) + 8;
  renderer.fillRect(SIDE, y, w, 2);
  const int rowH = 126;
  for (int i = first; i < lastShown; ++i) {
    const auto& s = list[static_cast<size_t>(i)];
    const bool on = i == sourceCursor;
    taps.add(0, y + 2, renderer.getScreenWidth(), rowH, sumitsubo::TapZones::Item, T_ROW, i);
    if (on) renderer.fillRect(SIDE - 8, y + 2, w + 16, rowH - 2);
    const bool ink = !on;
    const std::string pct = std::to_string(s.readablePct) + "%";
    const int pw = renderer.getTextWidth(WORD_FONT, pct.c_str(), EpdFontFamily::BOLD);
    const int rw = std::max(60, renderer.getTextWidth(RUBY_FONT, "readable"));
    const char* tag = sourcePage != 0 ? "" : s.source.priority == 1 ? "  [First]" : s.source.priority == 3 ? "  [Later]" : "";
    renderer.drawText(TEXT_FONT, SIDE, y + 16, renderer.truncatedText(TEXT_FONT, (s.source.title + tag).c_str(), w - pw - rw - 30, EpdFontFamily::BOLD).c_str(), ink,
                      EpdFontFamily::BOLD);
    renderer.drawText(WORD_FONT, SIDE + w - pw - rw - 6, y + 8, pct.c_str(), ink, EpdFontFamily::BOLD);
    renderer.drawText(RUBY_FONT, SIDE + w - rw, y + 24, "readable", ink);
    const int barY = y + 58;
    renderer.drawRect(SIDE, barY, w, 9, ink);
    renderer.fillRect(SIDE, barY, w * std::min(100, s.readablePct) / 100, 9, ink);
    std::string line = "was " + std::to_string(static_cast<int>(s.source.addedPct + 0.5f)) + "% when added  -  ";
    if (s.newTotal > 0 && s.started < s.newTotal) {
      line += std::to_string(s.started) + " of " + std::to_string(s.newTotal) + " new words started (" + std::to_string(100 * s.started / s.newTotal) + "%)";
      if (s.lastNewDay) line += "  -  the last by " + dayText(s.lastNewDay, "%d %b");
    } else {
      line += "all " + std::to_string(s.newTotal) + " new words started";
    }
    renderer.drawText(RUBY_FONT, SIDE, barY + 16, renderer.truncatedText(RUBY_FONT, line.c_str(), w).c_str(), ink);
    renderer.drawText(RUBY_FONT, SIDE, barY + 16 + renderer.getLineHeight(RUBY_FONT),
                      ("today: " + std::to_string(s.reviewsToday) + " reviews  -  " + std::to_string(s.newToday) + " new").c_str(), ink);
    y += rowH;
    renderer.drawLine(SIDE, y, SIDE + w, y);
  }
  if (!n)
    drawWrapped(TEXT_FONT, sourcePage == 1 ? "No source has a tag yet. Give your sources tags in the desktop program, then sync."
                                           : "No source is in a series yet. Set a series on a source's page in the desktop program, then sync.",
                SIDE, y + 30, w, 4);
  drawFooter("Back", n ? "Study this" : "", shorter[(sourcePage + 2) % 3], shorter[(sourcePage + 1) % 3],
             n && sourcePage == 0 ? "Side Up / Down|move\tHold Confirm|its grammar" : "Side Up / Down|move, and turn the page");
}

// The patterns a source uses, the most used first: the pattern, how often, and what it means.
void StudyActivity::drawGrammar() const {
  const int w = renderer.getScreenWidth() - 2 * SIDE;
  const int last = std::min(grammarTotal, grammarFirst + static_cast<int>(grammarRows.size()));
  drawHeader("GRAMMAR", grammarTotal ? std::to_string(grammarFirst + 1) + " - " + std::to_string(last) + " of " + std::to_string(grammarTotal) : "");
  int y = HEADER_H + 10;
  renderer.drawText(RUBY_FONT, SIDE, y, renderer.truncatedText(RUBY_FONT, grammarTitle.c_str(), w).c_str());
  y += renderer.getLineHeight(RUBY_FONT) + 8;
  renderer.fillRect(SIDE, y, w, 2);
  if (!grammarTotal) {
    drawWrapped(TEXT_FONT, "No grammar list for this source. The desktop program writes one at a sync (version 0.17.0 or later) when the source uses any of the patterns it knows.",
                SIDE, y + 30, w, 6);
    drawFooter("Back", "", "", "", "");
    return;
  }
  const int rowH = 84;
  for (int i = 0; i < static_cast<int>(grammarRows.size()); ++i) {
    const auto& r = grammarRows[static_cast<size_t>(i)];
    const bool on = grammarFirst + i == grammarCursor, ink = !on;
    taps.add(0, y + 2, renderer.getScreenWidth(), rowH, sumitsubo::TapZones::Item, T_ROW, i);
    if (on) renderer.fillRect(SIDE - 8, y + 2, w + 16, rowH - 2);
    const std::string times = std::to_string(r.count) + "x";
    const int tw = renderer.getTextWidth(TEXT_FONT, times.c_str(), EpdFontFamily::BOLD);
    const bool carded = marks.is('g', r.id, r.pinned);
    const int cardW = carded ? renderer.getTextWidth(RUBY_FONT, "card") + 20 : 0;
    renderer.drawText(TEXT_FONT, SIDE, y + 12, renderer.truncatedText(TEXT_FONT, r.shown.c_str(), w - tw - 16 - cardW, EpdFontFamily::BOLD).c_str(), ink,
                      EpdFontFamily::BOLD);
    renderer.drawText(TEXT_FONT, SIDE + w - tw, y + 12, times.c_str(), ink, EpdFontFamily::BOLD);
    if (carded) {  // it has a card, or will after the next sync
      const int cx = SIDE + w - tw - cardW - 4;
      renderer.drawRect(cx, y + 14, cardW - 6, renderer.getLineHeight(RUBY_FONT) + 4, ink);
      renderer.drawText(RUBY_FONT, cx + 7, y + 16, "card", ink);
    }
    renderer.drawText(RUBY_FONT, SIDE, y + 16 + renderer.getLineHeight(TEXT_FONT),
                      renderer.truncatedText(RUBY_FONT, (r.reg + "  -  " + r.text).c_str(), w).c_str(), ink);
    y += rowH;
    renderer.drawLine(SIDE, y, SIDE + w, y);
  }
  drawFooter("Back", "Open", "Page up", "Page down", "Side Up / Down|move");
}

// One pattern in full: what it means, and the source's own sentences that use it.
void StudyActivity::drawGrammarEntry() const {
  const int w = renderer.getScreenWidth() - 2 * SIDE, bottom = renderer.getScreenHeight() - FOOT_H - SIDE_LINE_H - 10;
  drawHeader("GRAMMAR", std::to_string(grammarCursor + 1) + " of " + std::to_string(grammarTotal));
  const int at = grammarCursor - grammarFirst;
  if (at < 0 || at >= static_cast<int>(grammarRows.size())) {
    drawFooter("Back", "", "", "", "");
    return;
  }
  const auto& r = grammarRows[static_cast<size_t>(at)];
  int y = HEADER_H + 24;
  y = drawWrapped(BODY_FONT, r.shown, SIDE, y, w, 3, true) + 8;
  renderer.drawText(RUBY_FONT, SIDE, y, (r.reg + "  -  " + std::to_string(r.count) + (r.count == 1 ? " time in " : " times in ")).c_str());
  const int lead = renderer.getTextWidth(RUBY_FONT, (r.reg + "  -  " + std::to_string(r.count) + (r.count == 1 ? " time in " : " times in ")).c_str());
  renderer.drawText(RUBY_FONT, SIDE + lead, y, renderer.truncatedText(RUBY_FONT, grammarTitle.c_str(), w - lead).c_str());
  y += renderer.getLineHeight(RUBY_FONT) + 14;
  y = drawWrapped(TEXT_FONT, r.text, SIDE, y, w, 5) + 14;
  for (const auto& packed : r.sentences) {
    if (y + 60 > bottom) break;
    for (int x = SIDE; x < SIDE + w; x += 8) renderer.drawLine(x, y, std::min(x + 4, SIDE + w), y);
    y += 14;
    const sumitsubo::Sentence s = sumitsubo::parseSentence(packed, false);
    y = drawSentence(s, SIDE, y, w, fitFont(s, w, bottom - y, false), false) + 12;
  }
  if (r.sentences.empty()) drawWrapped(NOTE_FONT, "Its sentences in this source are too long to show here.", SIDE, y, w, 2);
  const bool carded = marks.is('g', r.id, r.pinned);
  if (carded) {
    const char* note = r.pinned ? "This pattern has a card." : "A card of this pattern arrives with the next sync.";
    renderer.drawText(RUBY_FONT, SIDE, bottom - renderer.getLineHeight(RUBY_FONT), note);
  } else if (r.pinned) {
    renderer.drawText(RUBY_FONT, SIDE, bottom - renderer.getLineHeight(RUBY_FONT), "Its card goes at the next sync.");
  }
  drawFooter("Back", "List", r.id.empty() ? "" : carded ? "Remove card" : "Make a card", grammarHasDict ? "Dictionary" : "", "Side Up / Down|previous, next");
}

// What your own grammar dictionaries say about the pattern, a page at a time.
void StudyActivity::drawGrammarDict() const {
  const int w = renderer.getScreenWidth() - 2 * SIDE;
  const int per = dictPerPage(), n = static_cast<int>(dictLines.size());
  const int at = grammarCursor - grammarFirst;
  drawHeader("DICTIONARY", n ? std::to_string(dictTop / per + 1) + " / " + std::to_string((n + per - 1) / per) : "");
  int y = HEADER_H + 14;
  if (at >= 0 && at < static_cast<int>(grammarRows.size())) {
    renderer.drawText(TEXT_FONT, SIDE, y, renderer.truncatedText(TEXT_FONT, grammarRows[static_cast<size_t>(at)].shown.c_str(), w, EpdFontFamily::BOLD).c_str(), true,
                      EpdFontFamily::BOLD);
  }
  y += renderer.getLineHeight(TEXT_FONT) + 6;
  renderer.fillRect(SIDE, y, w, 2);
  y += 10;
  const int lh = renderer.getLineHeight(NOTE_FONT);
  for (int i = dictTop; i < std::min(n, dictTop + per); ++i) {
    if (!dictLines[static_cast<size_t>(i)].empty()) renderer.drawText(NOTE_FONT, SIDE, y, dictLines[static_cast<size_t>(i)].c_str());
    y += lh;
  }
  if (!n) drawWrapped(TEXT_FONT, "This entry could not be read.", SIDE, y, w, 2);
  drawFooter("Back", "Back", dictTop > 0 ? "Page up" : "", dictTop + per < n ? "Page down" : "", "Side Up / Down|page");
}

// The set phrases of talks under the job each does. A tick says you need to say one: its card,
// which asks with the job, arrives with the next sync.
void StudyActivity::drawPhrases() const {
  const int w = renderer.getScreenWidth() - 2 * SIDE;
  const int last = std::min(phraseTotal, phraseFirst + static_cast<int>(phraseRows.size()));
  drawHeader("PHRASES", phraseTotal ? std::to_string(phraseFirst + 1) + " - " + std::to_string(last) + " of " + std::to_string(phraseTotal) : "");
  int y = HEADER_H + 10;
  const int at = phraseCursor - phraseFirst;
  const bool here = at >= 0 && at < static_cast<int>(phraseRows.size());
  renderer.drawText(RUBY_FONT, SIDE, y, renderer.truncatedText(RUBY_FONT, here ? phraseRows[static_cast<size_t>(at)].prompt.c_str() : "", w).c_str());
  y += renderer.getLineHeight(RUBY_FONT) + 8;
  renderer.fillRect(SIDE, y, w, 2);
  if (!phraseTotal) {
    drawWrapped(TEXT_FONT, "No phrase list on the card yet. The desktop program writes one at a sync (version 0.19.0 or later).", SIDE, y + 30, w, 5);
    drawFooter("Back", "", "", "", "");
    return;
  }
  const int rowH = 84, box = 22;
  bool ticked = false;
  for (int i = 0; i < static_cast<int>(phraseRows.size()); ++i) {
    const auto& r = phraseRows[static_cast<size_t>(i)];
    const bool on = phraseFirst + i == phraseCursor, ink = !on;
    const bool said = marks.is('p', r.id, r.said);
    if (on) ticked = said;
    taps.add(0, y + 2, renderer.getScreenWidth(), rowH, sumitsubo::TapZones::Item, T_ROW, i);
    if (on) renderer.fillRect(SIDE - 8, y + 2, w + 16, rowH - 2);
    renderer.drawRect(SIDE, y + 16, box, box, 2, ink);
    if (said) {  // a tick: two strokes, three pixels thick
      for (int t = 0; t < 3; ++t) {
        renderer.drawLine(SIDE + 4, y + 27 + t, SIDE + 9, y + 32 + t, ink);
        renderer.drawLine(SIDE + 9, y + 32 + t, SIDE + 18, y + 19 + t, ink);
      }
    }
    const std::string times = r.count ? std::to_string(r.count) + "x" : "";
    const int tw = times.empty() ? 0 : renderer.getTextWidth(TEXT_FONT, times.c_str(), EpdFontFamily::BOLD) + 12;
    renderer.drawText(TEXT_FONT, SIDE + box + 12, y + 12, renderer.truncatedText(TEXT_FONT, r.shown.c_str(), w - box - 12 - tw, EpdFontFamily::BOLD).c_str(), ink,
                      EpdFontFamily::BOLD);
    if (tw) renderer.drawText(TEXT_FONT, SIDE + w - tw + 12, y + 12, times.c_str(), ink, EpdFontFamily::BOLD);
    renderer.drawText(RUBY_FONT, SIDE + box + 12, y + 16 + renderer.getLineHeight(TEXT_FONT), renderer.truncatedText(RUBY_FONT, r.job.c_str(), w - box - 12).c_str(), ink);
    y += rowH;
    renderer.drawLine(SIDE, y, SIDE + w, y);
  }
  drawFooter("Back", ticked ? "Untick" : "I need this", "Page up", "Page down", "Side Up / Down|move");
}
