#pragma once
// Sumitsubo's Dictionary: look up a word by typing its reading in kana, with no book open. For a
// word met on paper. The entry opens in Matcha's own definition panel; saving it there files the
// word under a word list, and the desktop program makes its card at the next sync.
// The search itself is lib/Sumitsubo/Lookup; this file draws and reads buttons.
#include <Lookup.h>

#include "Touch.h"

#include <string>
#include <vector>

#include "SdStore.h"
#include "activities/Activity.h"

class LookupActivity final : public Activity {
 public:
  explicit LookupActivity(GfxRenderer& renderer, MappedInputManager& mappedInput) : Activity("Lookup", renderer, mappedInput) {}
  void onEnter() override;
  void onExit() override;
  void loop() override;
  void render(RenderLock&&) override;

 private:
  enum class Focus { Keys, Words, Lists, Parts, Kanji };
  SdStore store;
  Focus focus = Focus::Keys;
  std::string query;                             // the kana typed so far
  std::vector<sumitsubo::lookup::Match> words;   // what is listed: matches, or the words last opened
  bool more = false, haveIndex = true;
  size_t page = 0;
  int keyRow = 0, keyCol = 0, wordCursor = 0, listCursor = 0;
  std::vector<std::string> lists;
  std::string list;                              // where a saved word goes
  std::string note;                              // one line under the typed kana, until the next key
  // Finding a kanji by its parts: the parts chosen, the kanji that have them all, and the one picked,
  // whose words are then listed in place of the matches for kana.
  sumitsubo::lookup::Parts parts;
  std::vector<int> chosen;
  std::vector<uint32_t> found;
  size_t foundTotal = 0, foundPage = 0;
  int partCursor = 0, partTop = 0, kanjiCursor = 0;
  std::string picked;
  sumitsubo::lookup::KanjiInfo info;  // of the kanji picked
  bool haveInfo = false;
  unsigned long pressedAt[6] = {};
  mutable sumitsubo::TapZones taps;  // where the screen can be tapped, on a reader with a touch screen
  bool longFired[6] = {};

  void find();
  void type(const char* kana);
  void open(const sumitsubo::lookup::Match& m);
  void pickList(const std::string& name);
  void newList();
  void findKanji();
  void saveKanji();
  void drawParts();
  void drawPickedWords();
  int wordRows() const;
  void drawHeader() const;
  void drawFooter(const char* back, const char* confirm, const char* left, const char* right, const char* side) const;
};
