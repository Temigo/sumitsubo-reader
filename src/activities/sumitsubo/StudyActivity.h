#pragma once
// Sumitsubo's Study mode: today's reviews and new cards from the deck the desktop program wrote.
// One activity, several screens. The scheduling and the deck live in lib/Sumitsubo, which knows
// nothing of this firmware; this file only draws and reads buttons. Design: docs/sumitsubo-design.md
#include <BigGlyphs.h>
#include <ReaderLink.h>
#include <Study.h>

#include <memory>
#include <string>
#include <vector>

#include "Grammar.h"
#include "Home.h"
#include "Marks.h"
#include "SdStore.h"
#include "Touch.h"
#include "activities/Activity.h"

class StudyActivity final : public Activity {
 public:
  explicit StudyActivity(GfxRenderer& renderer, MappedInputManager& mappedInput)
      : Activity("Study", renderer, mappedInput), study(store) {}
  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  enum class Screen { Message, DateCheck, Today, CardFront, CardBack, Entry, Menu, Done, Sources, Options, Grammar, GrammarEntry, GrammarDict, Phrases };
  // What was asked for here since the last sync: patterns to make cards of, phrases to say.
  sumitsubo::Marks marks;
  // What your grammar dictionaries say of the open pattern, cut into lines for this screen.
  std::vector<std::string> dictLines;
  int dictTop = 0;
  bool grammarHasDict = false;
  void openGrammarDict();
  int dictPerPage() const;
  void drawGrammarDict() const;
  // The set phrases of talks, to tick the ones you need to say: only the page on the screen is held.
  int phraseTotal = 0, phraseCursor = 0, phraseFirst = 0;
  std::vector<sumitsubo::PhraseRow> phraseRows;
  void openPhrases();
  void phraseMove(int by);
  void drawPhrases() const;
  // The grammar list of the source chosen on the Sources page: only the page on the screen is held.
  int grammarSource = 0, grammarTotal = 0, grammarCursor = 0, grammarFirst = 0;
  std::string grammarTitle;
  std::vector<sumitsubo::GrammarRow> grammarRows;
  void openGrammar(int source, const std::string& title);
  void grammarMove(int by);
  void drawGrammar() const;
  void drawGrammarEntry() const;
  sumitsubo::Prefs prefs;
  int optionCursor = 0;
  void badSentence();
  void smoothCard(bool back);
  sumitsubo::BigGlyphs big;
  sumitsubo::BigGlyphs bigFront;  // larger still, for the front of a kanji card
  void drawMark(int x, int y, int w, int h, int scale) const;
  void drawOptions() const;
  SdStore store;
  // For the Home screen (lib/Sumitsubo/Home.h): the day's figures are left in a small file each
  // time they change, with how long the cards answered since took.
  uint32_t cardShownAt = 0, paceMs = 0;
  int paceCards = 0;
  int notedReviews = -1, notedFresh = -1;
  int32_t notedDay = 0;
  void noteHome();
  sumitsubo::Study study;
  sumitsubo::Card card;
  Screen screen = Screen::Message;
  Screen menuFrom = Screen::CardBack;  // where the card menu was opened, to return there
  std::string message;
  int32_t today = 0;
  bool clockTrusted = false, hintsHidden = false, offeredMore = false;
  bool kanaHint = false;  // on a "say it" card: the first kana of the answer was asked for
  // The rows of a card's menu, which depend on the card: what each says and what it does.
  enum class MenuAct { BadSentence, Suspend, Known, Say, Unsay, Leave, Cancel };
  struct MenuRow {
    const char* label;
    MenuAct act;
  };
  std::vector<MenuRow> menuRows() const;
  int sourceCursor = 0, menuCursor = 0;
  unsigned long pressedAt[6] = {0, 0, 0, 0, 0, 0};
  mutable sumitsubo::TapZones taps;  // where the screen can be tapped, on a reader with a touch screen
  bool longFired[6] = {false, false, false, false, false, false};
  std::vector<sumitsubo::SourceStats> sourceRows;
  // Beside the list of sources: the same figures by tag and by series. Left and Right move between the three.
  std::vector<sumitsubo::SourceStats> tagRows, seriesRows;
  int sourcePage = 0;  // 0 sources, 1 tags, 2 series
  const std::vector<sumitsubo::SourceStats>& rows() const { return sourcePage == 1 ? tagRows : sourcePage == 2 ? seriesRows : sourceRows; }
  std::string sessionName;  // what a session over part of the deck is over: a source, a tag or a series
  // The figures the screens show. Working them out reads through the deck on the card, so it is
  // done when a screen is entered (figures()), never while drawing.
  sumitsubo::Counts todayCounts;
  sumitsubo::Summary doneSummary;
  sumitsubo::Totals wordTotals;
  void figures();

  void open(int32_t day);
  void nextCard();
  void drawHeader(const char* left, const std::string& middle) const;
  void drawFooter(const char* back, const char* confirm, const char* left, const char* right, const char* side) const;
  int drawSentence(const sumitsubo::Sentence& s, int x, int y, int width, int fontId, bool blankTarget, bool draw = true) const;
  int fitFont(const sumitsubo::Sentence& s, int width, int room, bool blankTarget) const;
  int drawWrapped(int fontId, const std::string& text, int x, int y, int width, int maxLines, bool bold = false) const;
  // `from` is the first sense to draw; `shown`, when given, receives how many were drawn.
  int drawSenses(const std::string& gloss, int x, int y, int width, int bottom, bool& cut, int from = 0, int* shown = nullptr) const;
  int entryFrom = 0, entryShown = 0;  // the "in full" screen: its first sense, and how many it holds
  bool entryCut = false;
  void drawToday() const;
  void drawCard(bool back) const;
  int drawHeadline(int y, int w) const;
  int drawReadings(int y, int w) const;
  int drawFamily(int y, int w) const;
  void drawWordLike(bool back, int top, int bottom) const;
  void drawKanji(bool back, int top, int bottom) const;
  bool drawKanjiAnswer(int y, int bottom, int maxLines) const;
  void drawContrast(bool back, int top, int bottom) const;
  void drawDone() const;
  void drawSources() const;
  void drawDateCheck() const;
  std::string sourceTitle(int id) const;
  std::string clock(bool withTime) const;
  bool definitionCut = false;
};
