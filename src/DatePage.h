#ifndef DATE_PAGE_H
#define DATE_PAGE_H

#include <GroupView.h>
#include <OptionPopUp.h>
#include <SupportDefs.h>
#include <map>
#include <unicode/calendar.h>
#include <unicode/gregocal.h>
#include <unicode/timezone.h>

class RangeSet {
public:
  RangeSet();
  virtual ~RangeSet();
  void set(int64 start, int64 end, bool value);
  bool operator[](int64 index);
  const std::map<int64,int64> &ranges();

private:
  std::map<int64,int64> inner;
};

class DayPager;

class DatePager : public BGroupView {
public:
  DatePager(const BMessage &specifier, U_ICU_NAMESPACE::Calendar *when);
  ~DatePager() override;
  void AttachedToWindow() override;
  void MessageReceived(BMessage *msg) override;
  void populate();
  int32 year();
  const U_ICU_NAMESPACE::TimeZone *tz();

private:
  void populateYears(bool force = false);
  BMessage specifier;
  BMessenger resetQuery;
  std::unique_ptr<U_ICU_NAMESPACE::Calendar> when;
  RangeSet hasMessages;
  BOptionPopUp *yearPager = NULL;
  DayPager *dayPager = NULL;
friend class DayPager;
};

#endif // _H
