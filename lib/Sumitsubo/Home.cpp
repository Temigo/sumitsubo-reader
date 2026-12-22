#include "Home.h"

#include <algorithm>
#include <cstdlib>

#include "ReaderLink.h"

namespace sumitsubo {

namespace {

std::string list(const int* v, const int n) {
  std::string out;
  for (int i = 0; i < n; ++i) out += (i ? "," : "") + std::to_string(v[i]);
  return out;
}

void unlist(const std::string& text, int* v, const int n) {
  const auto c = split(text, ',');
  for (int i = 0; i < n; ++i) v[i] = i < static_cast<int>(c.size()) ? std::max(0, std::atoi(c[static_cast<size_t>(i)].c_str())) : 0;
}

// The run of days with a review that ends at the last day in the log. Read once, when there is no
// summary yet; afterwards the run is carried from day to day.
void runFromLog(Store& store, int& lastDay, int& run) {
  lastDay = 0;
  run = 0;
  store.lines(LOG_FILE, [&](uint32_t, const std::string& line) {
    const auto c = split(line, ',');
    if (c.size() < 3) return true;
    const int d = std::atoi(c[0].c_str()), rating = std::atoi(c[2].c_str());
    if (d <= 0 || rating < 1 || rating > 4 || d == lastDay) return true;
    run = d == lastDay + 1 ? run + 1 : 1;
    lastDay = d;
    return true;
  });
}

}  // namespace

bool HomeSummary::load(Store& store) {
  *this = HomeSummary{};
  std::string text;
  if (!store.read(HOME_FILE, text)) return false;
  size_t from = 0;
  while (from < text.size()) {
    const size_t nl = text.find('\n', from);
    const std::string line = text.substr(from, nl == std::string::npos ? std::string::npos : nl - from);
    from = nl == std::string::npos ? text.size() : nl + 1;
    const size_t eq = line.find('=');
    if (eq == std::string::npos) continue;
    const std::string key = line.substr(0, eq), value = line.substr(eq + 1);
    const int n = std::atoi(value.c_str());
    if (key == "day") day = n;
    else if (key == "reviews") reviews = std::max(0, n);
    else if (key == "new") fresh = std::max(0, n);
    else if (key == "kinds") unlist(value, kinds, KINDS);
    else if (key == "later") unlist(value, later, AHEAD_DAYS);
    else if (key == "new_waiting") newWaiting = std::max(0, n);
    else if (key == "daily_new") dailyNew = std::max(0, n);
    else if (key == "last_study_day") lastStudyDay = n;
    else if (key == "streak") streak = std::max(0, n);
    else if (key == "secs_per_card") secsPerCard = std::max(0, n);
  }
  return day > 0;
}

bool HomeSummary::save(Store& store) const {
  return store.write(HOME_FILE, "day=" + std::to_string(day) + "\nreviews=" + std::to_string(reviews) + "\nnew=" + std::to_string(fresh) +
                                    "\nkinds=" + list(kinds, KINDS) + "\nlater=" + list(later, AHEAD_DAYS) +
                                    "\nnew_waiting=" + std::to_string(newWaiting) + "\ndaily_new=" + std::to_string(dailyNew) +
                                    "\nlast_study_day=" + std::to_string(lastStudyDay) + "\nstreak=" + std::to_string(streak) +
                                    "\nsecs_per_card=" + std::to_string(secsPerCard) + "\n");
}

void HomeSummary::note(Store& store, const int32_t today, const Counts& counts, const Ahead& ahead, const int dailyNew,
                       const int32_t lastReviewDay, const uint32_t seconds, const int cards) {
  HomeSummary was;
  const bool had = was.load(store);
  HomeSummary s;
  s.day = today;
  s.reviews = counts.reviews;
  s.fresh = counts.fresh;
  for (int k = 0; k < KINDS; ++k) s.kinds[k] = counts.byKind[k] + counts.freshByKind[k];
  for (int d = 0; d < AHEAD_DAYS; ++d) s.later[d] = ahead.later[d];
  s.newWaiting = ahead.newWaiting;
  s.dailyNew = dailyNew;
  s.lastStudyDay = was.lastStudyDay;
  s.streak = was.streak;
  if (!had) runFromLog(store, s.lastStudyDay, s.streak);
  if (lastReviewDay == today && s.lastStudyDay != today) {
    s.streak = s.lastStudyDay == today - 1 ? s.streak + 1 : 1;
    s.lastStudyDay = today;
  }
  s.secsPerCard = was.secsPerCard;
  if (cards >= 5) {  // a few cards say little about the pace
    const int pace = std::clamp(static_cast<int>(seconds / static_cast<uint32_t>(cards)), 3, 120);
    s.secsPerCard = was.secsPerCard ? (was.secsPerCard * 2 + pace + 1) / 3 : pace;
  }
  s.save(store);
}

HomeSummary::View HomeSummary::on(const int32_t today) const {
  View v;
  if (day <= 0) return v;
  v.streak = lastStudyDay >= today - 1 ? streak : 0;
  const int ahead = std::max<int32_t>(0, today - day);  // a clock behind the file: the file's own day
  if (ahead > AHEAD_DAYS) return v;
  v.known = true;
  v.exact = ahead == 0;
  v.due = reviews;
  v.fresh = fresh;
  if (v.exact) {
    for (int k = 0; k < KINDS; ++k) v.kinds[k] = kinds[k];
  } else {
    for (int d = 0; d < ahead; ++d) v.due += later[d];
    v.fresh = std::min(dailyNew, fresh + newWaiting);
  }
  const int secs = secsPerCard > 0 ? secsPerCard : DEFAULT_SECS_PER_CARD;
  v.minutes = ((v.due + v.fresh) * secs + 59) / 60;
  return v;
}

int32_t dayOf(const time_t t) {
  struct tm tm {};
  localtime_r(&t, &tm);
  int y = tm.tm_year + 1900;
  const int m = tm.tm_mon + 1, d = tm.tm_mday;
  if (m <= 2) --y;
  const int era = (y >= 0 ? y : y - 399) / 400;
  const int yoe = y - era * 400;
  const int doy = (153 * (m + (m > 2 ? -3 : 9)) + 2) / 5 + d - 1;
  const int doe = yoe * 365 + yoe / 4 - yoe / 100 + doy;
  return era * 146097 + doe - 719468;
}

int bookReadable(Store& store, const std::string& bookPath) {
  const size_t slash = bookPath.find_last_of('/');
  const std::string name = slash == std::string::npos ? bookPath : bookPath.substr(slash + 1);
  int pct = -1;
  // books.tsv: file name, source id, readable (per mille), new words, longest marked word
  store.lines(BOOKS_FILE, [&](uint32_t, const std::string& line) {
    const auto c = split(line, '\t');
    if (c.size() < 3 || c[0] != name) return true;
    pct = (std::atoi(c[2].c_str()) + 5) / 10;
    return false;
  });
  return pct;
}

}  // namespace sumitsubo
