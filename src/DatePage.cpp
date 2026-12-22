#include "DatePage.h"
#include <DateFormat.h>
#include <Messenger.h>
#include <Window.h>
#include <algorithm>
#include <set>
#include <vector>

RangeSet::RangeSet() {}

RangeSet::~RangeSet() {}

static inline bool contiguous(int64 s1, int64 e1, int64 s2, int64 e2) {
  if (s1 > s2) {
    int64 st = s2;
    int64 et = e2;
    s2 = s1;
    e2 = e1;
    s1 = st;
    e1 = et;
  }
  return e1 + 1 >= s2;
}

void RangeSet::set(int64 start, int64 end, bool value) {
  std::vector<std::pair<int64, int64>> q;
  std::map<int64, int64>::iterator ends[2] = {
      this->inner.upper_bound(start + 2), this->inner.upper_bound(end + 1)};
  for (auto &e : ends) {
    if (e != this->inner.begin())
      e--;
  }
  if (value) {
    if (ends[0] != this->inner.end() &&
        contiguous(start, end, ends[0]->first, ends[0]->second)) {
      start = std::min(start, ends[0]->first);
    }
    if (ends[1] != this->inner.end() &&
        contiguous(start, end, ends[1]->first, ends[1]->second)) {
      end = std::max(end, ends[1]->second);
    }
    q.push_back({start, end});
  } else {
    if (ends[0] != this->inner.end() &&
        contiguous(start, end, ends[0]->first, ends[0]->second)) {
      q.push_back({ends[0]->first, start - 1});
    }
    if (ends[1] != this->inner.end() &&
        contiguous(start, end, ends[1]->first, ends[1]->second)) {
      q.push_back({end + 1, ends[1]->second});
    }
  }
  if (ends[1] != this->inner.end())
    ends[1]++;
  for (auto i = ends[0]; i != ends[1] && i != this->inner.end();) {
    if (contiguous(start, end, i->first, i->second))
      i = this->inner.erase(i);
    else
      i++;
  }
  for (const auto &[a, b] : q) {
    if (b >= a)
      this->inner.insert({a, b});
  }
}

bool RangeSet::operator[](int64 index) {
  if (this->inner.empty())
    return false;
  auto it = this->inner.upper_bound(index);
  if (it == this->inner.begin())
    return false;
  it--;
  return it->first <= index && it->second >= index;
}

const std::map<int64, int64> &RangeSet::ranges() { return this->inner; }

static std::pair<int64, int64> yearBlock(const U_ICU_NAMESPACE::TimeZone *tz,
                                         int32 year) {
  UErrorCode status = U_ZERO_ERROR;
  auto cal = std::unique_ptr<U_ICU_NAMESPACE::Calendar>(
      U_ICU_NAMESPACE::Calendar::createInstance(tz->clone(), status));
  cal->set(UCAL_YEAR, year);
  cal->set(UCAL_DAY_OF_YEAR, 1);
  cal->set(UCAL_MILLISECONDS_IN_DAY, 0);
  UDate boy = cal->getTime(status);
  cal->set(UCAL_YEAR, year + 1);
  return {(int64)boy, (int64)(cal->getTime(status) - 1)};
}

static std::set<int32> yearsInSet(const U_ICU_NAMESPACE::TimeZone *tz,
                                  RangeSet &ranges) {
  std::set<int32> result;
  UErrorCode status = U_ZERO_ERROR;
  auto cal = std::unique_ptr<U_ICU_NAMESPACE::Calendar>(
      U_ICU_NAMESPACE::Calendar::createInstance(tz->clone(), status));
  for (auto &[start, end] : ranges.ranges()) {
    cal->setTime((UDate)start, status);
    int32 a = cal->get(UCAL_YEAR, status);
    if (status != U_ZERO_ERROR)
      continue;
    cal->setTime((UDate)end, status);
    int32 b = cal->get(UCAL_YEAR, status);
    if (status != U_ZERO_ERROR)
      continue;
    for (int32 i = a; i <= b; i++)
      result.insert(i);
  }
  return result;
}

static std::pair<int64, int64> tsBlock(const U_ICU_NAMESPACE::TimeZone *tz,
                                       int32 year, int64 timestamp) {
  UErrorCode status = U_ZERO_ERROR;
  auto cal = std::unique_ptr<U_ICU_NAMESPACE::Calendar>(
      U_ICU_NAMESPACE::Calendar::createInstance(tz->clone(), status));
  cal->setTime((UDate)timestamp, status);
  bool thisYear = cal->get(UCAL_YEAR, status) == year;
  if (!thisYear)
    cal->set(UCAL_DAY_OF_YEAR, 1);
  cal->set(UCAL_MILLISECONDS_IN_DAY, 0);
  UDate bob = cal->getTime(status);
  cal->add(thisYear ? UCAL_DAY_OF_YEAR : UCAL_YEAR, 1, status);
  return {(int64)bob, (int64)(cal->getTime(status) - 1)};
}

// TODO: error handling
static int weeksInYear(const U_ICU_NAMESPACE::TimeZone *tz,
                       UCalendarDaysOfWeek start, int32 year) {
  UErrorCode status = U_ZERO_ERROR;
  auto cal = std::unique_ptr<U_ICU_NAMESPACE::Calendar>(
      U_ICU_NAMESPACE::Calendar::createInstance(tz->clone(), status));
  cal->setFirstDayOfWeek(start);
  cal->setMinimalDaysInFirstWeek(1);
  cal->clear();
  cal->set(UCAL_YEAR, year);
  cal->set(UCAL_DAY_OF_YEAR, 1);
  auto count = cal->getActualMaximum(UCAL_WEEK_OF_YEAR, status);
  cal->set(UCAL_YEAR, year + 1);
  cal->add(UCAL_DAY_OF_YEAR, -1, status);
  return cal->get(UCAL_WEEK_OF_YEAR, status) == 1 ? count + 1 : count;
}

class DayPager : public BView {
public:
  DayPager();
  ~DayPager() override;
  bool HasHeightForWidth() override;
  void GetHeightForWidth(float width, float *min, float *max,
                         float *preferred) override;
  void MessageReceived(BMessage *msg) override;
  void Draw(BRect updateRect) override;
  void AttachedToWindow() override;
  void MouseUp(BPoint where) override;
  void MouseMoved (BPoint where, uint32 code, const BMessage *dragMessage) override;

private:
  std::unique_ptr<U_ICU_NAMESPACE::Calendar> dateLookup(float x, float y);
};

DayPager::DayPager()
    :
    BView("Day page",
          B_FULL_UPDATE_ON_RESIZE | B_WILL_DRAW | B_NAVIGABLE_JUMP |
              B_FRAME_EVENTS | B_SUPPORTS_LAYOUT) {
  this->SetExplicitMinSize(BSize(B_SIZE_UNSET, B_SIZE_UNSET));
  this->SetExplicitMaxSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
  this->SetExplicitPreferredSize(BSize(B_SIZE_UNLIMITED, B_SIZE_UNSET));
}

DayPager::~DayPager() {}

bool DayPager::HasHeightForWidth() { return true; }

// TODO: Make start of week configurable
void DayPager::GetHeightForWidth(float width, float *min, float *max,
                                 float *preferred) {
  if (auto parent = dynamic_cast<DatePager *>(this->Parent())) {
    auto columns = weeksInYear(parent->tz(), UCAL_MONDAY, parent->year());
    float unit = width / columns;
    float v = unit * 7;
    if (min)
      *min = v;
    if (max)
      *max = v;
    if (preferred)
      *preferred = v;
  } else {
    return BView::GetHeightForWidth(width, min, max, preferred);
  }
}

void DayPager::MouseMoved(BPoint where, uint32 code,
                          const BMessage *dragMessage) {
  auto cal = this->dateLookup(where.x, where.y);
  BDateFormat formatter;
  UErrorCode status = U_ZERO_ERROR;
  if (cal == NULL) {
    this->SetToolTip((char *)NULL);
    return;
  }
  time_t seconds = cal->getTime(status) / 1000;
  if (BString result;
      formatter.Format(result, seconds, B_LONG_DATE_FORMAT) == B_OK) {
    this->SetToolTip(result);
    this->ShowToolTip();
  } else {
    this->SetToolTip((char *)NULL);
  }
}

void DayPager::MouseUp(BPoint where) {
  UErrorCode status = U_ZERO_ERROR;
  auto cal = this->dateLookup(where.x, where.y);
  if (cal == NULL)
    return;
  BMessage msg(B_SET_PROPERTY);
  msg.AddInt64("data", cal->getTime(status));
  if (status != U_ZERO_ERROR)
    return;
  msg.AddSpecifier("Date");
  // TODO: Don't assume the window is the place to handle this.
  BMessenger(static_cast<BHandler *>(this->Window())).SendMessage(&msg);
  if (auto parent = dynamic_cast<DatePager *>(this->Parent())) {
    parent->when = std::move(cal);
    this->Invalidate();
  }
}

void DayPager::MessageReceived(BMessage *msg) {
  //  if (BPoint where; (msg->what == '_MMV' || msg->what == '_MSI') &&
  //      msg->FindPoint("be:view_where", &where) == B_OK) {
  //  } else {
  //    msg->PrintToStream();
  //  }
  BView::MessageReceived(msg);
}

void DayPager::AttachedToWindow() {
  this->AdoptParentColors();
  this->SetLowColor(ui_color(B_DOCUMENT_BACKGROUND_COLOR));
}

void DayPager::Draw(BRect updateRect) {
  if (auto parent = dynamic_cast<DatePager *>(this->Parent())) {
    UErrorCode status = U_ZERO_ERROR;
    auto cal = std::unique_ptr<U_ICU_NAMESPACE::Calendar>(
        U_ICU_NAMESPACE::Calendar::createInstance(parent->tz()->clone(),
                                                  status));
    auto selected =
        std::unique_ptr<U_ICU_NAMESPACE::Calendar>(parent->when->clone());
    cal->setFirstDayOfWeek(UCAL_MONDAY);
    cal->setMinimalDaysInFirstWeek(1);
    cal->clear();
    cal->set(UCAL_YEAR, parent->year());
    cal->set(UCAL_DAY_OF_YEAR, 1);
    selected->set(UCAL_MILLISECONDS_IN_DAY, 0);
    auto end = std::unique_ptr<U_ICU_NAMESPACE::Calendar>(cal->clone());
    end->set(UCAL_YEAR, parent->year() + 1);
    auto bounds = this->Bounds().Size();
    auto weeks = weeksInYear(parent->tz(), UCAL_MONDAY, parent->year());
    bounds.SetHeight(bounds.Height() / 7);
    bounds.SetWidth(bounds.Width() / weeks);
    this->SetPenSize(1);
    for (; cal->before(*end, status); cal->add(UCAL_DAY_OF_YEAR, 1, status)) {
      // TODO: distinguish read and unread messages
      auto x = cal->get(UCAL_WEEK_OF_YEAR, status) - 1;
      auto year = cal->get(UCAL_YEAR_WOY, status);
      if (year != parent->year())
        x = weeks - 1;
      auto y = (cal->get(UCAL_DAY_OF_WEEK, status) + 7 - UCAL_MONDAY) % 7;
      auto rect = BRect(bounds.Width() * x, bounds.Height() * y,
                        bounds.Width() * (x + 1), bounds.Height() * (y + 1));
      if (cal->equals(*selected, status) && status == U_ZERO_ERROR) {
        this->SetHighColor(ui_color(B_CONTROL_HIGHLIGHT_COLOR));
        this->StrokeRect(rect, B_SOLID_HIGH);
      }
      this->SetHighColor(ui_color(parent->hasMessages[cal->getTime(status)]
                                      ? B_LIST_SELECTED_BACKGROUND_COLOR
                                      : B_SHADOW_COLOR));
      rect.InsetBy(1, 1);
      this->FillRect(rect, B_SOLID_HIGH);
    }
  }
}

std::unique_ptr<U_ICU_NAMESPACE::Calendar> DayPager::dateLookup(float x,
                                                                float y) {
  if (auto parent = dynamic_cast<DatePager *>(this->Parent())) {
    UErrorCode status = U_ZERO_ERROR;
    auto cal = std::unique_ptr<U_ICU_NAMESPACE::Calendar>(
        U_ICU_NAMESPACE::Calendar::createInstance(parent->tz()->clone(),
                                                  status));
    auto columns = weeksInYear(parent->tz(), UCAL_MONDAY, parent->year());
    auto bounds = this->Bounds().Size();
    auto firstDay = cal->getFirstDayOfWeek(status);
    auto minDays = cal->getMinimalDaysInFirstWeek();
    cal->setFirstDayOfWeek(UCAL_MONDAY);
    cal->setMinimalDaysInFirstWeek(1);
    cal->clear();
    cal->set(UCAL_YEAR_WOY, parent->year());
    int32 week = (int32)(x * columns / bounds.Width()) + 1;
    int32 day = (int32)(y * 7 / bounds.Height()) + UCAL_MONDAY;
    cal->set(UCAL_WEEK_OF_YEAR, week);
    cal->set(UCAL_DAY_OF_WEEK, day);
    if (cal->get(UCAL_YEAR, status) != parent->year() || status != U_ZERO_ERROR)
      return NULL;
    cal->setFirstDayOfWeek(firstDay);
    cal->setMinimalDaysInFirstWeek(minDays);
    return cal;
  }
  return NULL;
}

DatePager::DatePager(const BMessage &specifier, U_ICU_NAMESPACE::Calendar *when)
    :
    BGroupView(B_VERTICAL, 0),
    specifier(specifier),
    when(when->clone()) {}

DatePager::~DatePager() {}

void DatePager::AttachedToWindow() {
  this->yearPager = new BOptionPopUp("year", NULL, new BMessage('ychd'));
  this->dayPager = new DayPager();
  this->populateYears();
  this->AddChild(this->yearPager);
  this->AddChild(this->dayPager);
  this->yearPager->SetTarget(BMessenger(this));
  this->populate();
}

void DatePager::populateYears(bool force) {
  auto years = yearsInSet(this->tz(), this->hasMessages);
  years.insert(this->year());
  if (!force && this->yearPager->CountOptions() == years.size())
    return;
  while (this->yearPager->CountOptions() != 0)
    this->yearPager->RemoveOptionAt(0);
  for (auto y : years) {
    BString str;
    str << y;
    this->yearPager->AddOption(str.String(), y);
  }
  this->yearPager->SelectOptionFor(this->year());
}

void DatePager::MessageReceived(BMessage *msg) {
  if (BMessenger resetter; msg->FindMessenger("result", &resetter) == B_OK) {
    this->resetQuery = resetter;
  } else if (double timestamp;
             msg->FindDouble("timestamp", &timestamp) == B_OK) {
    auto [lo, hi] = tsBlock(this->tz(), this->year(), (int64)timestamp);
    this->hasMessages.set(lo, hi, true);
    this->dayPager->Invalidate();
    this->populateYears();
    this->populate();
  } else if (msg->what == 'ychd') {
    if (int32 year; msg->FindInt32("be:value", &year) == B_OK) {
      this->resetQuery.SendMessage('STOP');
      this->resetQuery = BMessenger();
      auto [yb, ye] = yearBlock(this->tz(), year);
      this->hasMessages.set(yb, ye, false);
      this->when->set(UCAL_YEAR, year);
      UErrorCode status = U_ZERO_ERROR;
      yb = this->when->getTime(status);
      if (status != U_ZERO_ERROR) {
        this->when->set(UCAL_DAY_OF_YEAR, 1);
        yb = this->when->getTime(status);
      }
      BMessage setter(B_SET_PROPERTY);
      setter.AddInt64("data", yb);
      setter.AddSpecifier("Date");
      BMessenger(static_cast<BHandler *>(this->Window())).SendMessage(&setter);
      this->Window()->InvalidateLayout();
      this->populate();
      this->populateYears(true);
    }
  } else {
    BGroupView::MessageReceived(msg);
  }
}

void DatePager::populate() {
  BMessage spec = this->specifier;
  spec.RemoveName("earliest");
  spec.RemoveName("latest");
  spec.RemoveName("property");
  spec.AddString("property", "Post");
  if (spec.what == 'CPLX') {
    for (const auto &[lo, hi] : this->hasMessages.ranges()) {
      spec.AddInt64("latest", (int64)lo - 1);
      spec.AddInt64("earliest", (int64)hi + 1);
    }
  }
  BMessage rq(B_GET_PROPERTY);
  rq.AddSpecifier(&spec);
  rq.AddMessenger("target", BMessenger(this));
  rq.AddInt32("limit", 1);
  // TODO: Remember how other subsystems message the database.
  BMessenger("application/x-vnd.habitat").SendMessage(&rq);
}

int32 DatePager::year() {
  UErrorCode status = U_ZERO_ERROR;
  return this->when->get(UCAL_YEAR, status);
}

const U_ICU_NAMESPACE::TimeZone *DatePager::tz() {
  return &this->when->getTimeZone();
}
