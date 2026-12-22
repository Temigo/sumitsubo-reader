#pragma once
// What the Home screen shows of Study without reading the deck: the day's cards, how many days
// in a row you have studied, and about how long today will take.
//
// Counting the day's cards means a pass over the whole deck, which takes Study a moment and Home
// must not take. So Study leaves its figures in a small file whenever it has counted them
// (HomeSummary::note), with the reviews that fall due on each of the next days, and Home reads
// that file. On the day the figures were taken they are exact. On a later day, before Study has
// been opened, they are what that day holds if nothing was studied meanwhile, which is the case:
// any study rewrites the file. After AHEAD_DAYS days, or with no file, Home shows no number.
#include <cstdint>
#include <ctime>
#include <string>

#include "Store.h"
#include "Study.h"

namespace sumitsubo {

constexpr const char* HOME_FILE = "/sumitsubo/log/home.ini";
constexpr int DEFAULT_SECS_PER_CARD = 15;

struct HomeSummary {
  int day = 0;                  // the day the figures were taken; 0 = no file
  int reviews = 0, fresh = 0;   // still to do on that day
  int kinds[KINDS] = {};        // those cards, by Kind
  int later[AHEAD_DAYS] = {};   // reviews falling due 1, 2, ... days after
  int newWaiting = 0;           // new cards beyond that day's
  int dailyNew = 0;
  int lastStudyDay = 0, streak = 0;  // days in a row with a review, ending on lastStudyDay
  int secsPerCard = 0;          // measured over your sessions; 0 = not yet

  bool load(Store& store);
  bool save(Store& store) const;

  // Study has counted: keep the figures. lastReviewDay is the day of the last review in the log;
  // seconds and cards are what was answered since the last note, to learn how long a card takes.
  static void note(Store& store, int32_t today, const Counts& counts, const Ahead& ahead, int dailyNew, int32_t lastReviewDay,
                   uint32_t seconds, int cards);

  struct View {
    bool known = false;  // there are figures for this day
    bool exact = false;  // counted today, with the kinds; otherwise worked out from an earlier day
    int due = 0, fresh = 0;
    int kinds[KINDS] = {};
    int streak = 0;      // 0 when the run has been broken
    int minutes = 0;
  };
  View on(int32_t today) const;
};

// Days since 1970-01-01 of the local date at time t (as Study counts its days).
int32_t dayOf(time_t t);

// How much of a book you can read, in per cent, as the desktop worked it out at the last sync;
// -1 when it did not send this book. Reads books.tsv only.
int bookReadable(Store& store, const std::string& bookPath);

}  // namespace sumitsubo
