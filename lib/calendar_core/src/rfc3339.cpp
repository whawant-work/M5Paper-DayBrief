#include "rfc3339.h"

#include <cstdio>

namespace calendar_core {
namespace {

bool readNumber(std::string_view value, size_t offset, size_t length,
                int& out) {
  if (offset + length > value.size()) return false;
  out = 0;
  for (size_t i = offset; i < offset + length; ++i) {
    if (value[i] < '0' || value[i] > '9') return false;
    out = out * 10 + value[i] - '0';
  }
  return true;
}

bool isLeapYear(int year) {
  return year % 4 == 0 && (year % 100 != 0 || year % 400 == 0);
}

// Howard Hinnant's civil calendar algorithms avoid libc time-zone state.
int64_t daysFromCivil(int year, unsigned month, unsigned day) {
  year -= month <= 2;
  const int era = (year >= 0 ? year : year - 399) / 400;
  const unsigned yearOfEra = static_cast<unsigned>(year - era * 400);
  const unsigned dayOfYear =
      (153 * (month + (month > 2 ? -3 : 9)) + 2) / 5 + day - 1;
  const unsigned dayOfEra =
      yearOfEra * 365 + yearOfEra / 4 - yearOfEra / 100 + dayOfYear;
  return era * 146097LL + static_cast<int64_t>(dayOfEra) - 719468LL;
}

void civilFromDays(int64_t days, int64_t& year, unsigned& month,
                   unsigned& day) {
  const int64_t shifted = days + 719468;
  const int64_t era =
      (shifted >= 0 ? shifted : shifted - 146096) / 146097;
  const int64_t dayOfEra = shifted - era * 146097;
  const int64_t yearOfEra =
      (dayOfEra - dayOfEra / 1460 + dayOfEra / 36524 -
       dayOfEra / 146096) /
      365;
  year = yearOfEra + era * 400;
  const int64_t dayOfYear =
      dayOfEra - (365 * yearOfEra + yearOfEra / 4 - yearOfEra / 100);
  const int64_t monthPrime = (5 * dayOfYear + 2) / 153;
  day = static_cast<unsigned>(dayOfYear - (153 * monthPrime + 2) / 5 + 1);
  month = static_cast<unsigned>(monthPrime + (monthPrime < 10 ? 3 : -9));
  year += month <= 2;
}

}  // namespace

bool parseRfc3339(std::string_view value, int64_t& epoch) {
  int year;
  int month;
  int day;
  int hour;
  int minute;
  int second;
  if (value.size() < 20 || value[4] != '-' || value[7] != '-' ||
      value[10] != 'T' || value[13] != ':' || value[16] != ':' ||
      !readNumber(value, 0, 4, year) || !readNumber(value, 5, 2, month) ||
      !readNumber(value, 8, 2, day) || !readNumber(value, 11, 2, hour) ||
      !readNumber(value, 14, 2, minute) ||
      !readNumber(value, 17, 2, second)) {
    return false;
  }

  static constexpr int kDaysPerMonth[] = {31, 28, 31, 30, 31, 30,
                                           31, 31, 30, 31, 30, 31};
  if (year < 1 || month < 1 || month > 12 || hour > 23 || minute > 59 ||
      second > 59) {
    return false;
  }
  const int maximumDay =
      month == 2 && isLeapYear(year) ? 29 : kDaysPerMonth[month - 1];
  if (day < 1 || day > maximumDay) return false;

  size_t zonePosition = 19;
  if (value[zonePosition] == '.') {
    const size_t fractionStart = ++zonePosition;
    while (zonePosition < value.size() && value[zonePosition] >= '0' &&
           value[zonePosition] <= '9') {
      ++zonePosition;
    }
    if (zonePosition == fractionStart) return false;
  }

  int utcOffsetSeconds = 0;
  if (zonePosition >= value.size()) return false;
  if (value[zonePosition] == 'Z') {
    if (zonePosition + 1 != value.size()) return false;
  } else {
    if ((value[zonePosition] != '+' && value[zonePosition] != '-') ||
        zonePosition + 6 != value.size() || value[zonePosition + 3] != ':') {
      return false;
    }
    int offsetHour;
    int offsetMinute;
    if (!readNumber(value, zonePosition + 1, 2, offsetHour) ||
        !readNumber(value, zonePosition + 4, 2, offsetMinute) ||
        offsetHour > 23 || offsetMinute > 59) {
      return false;
    }
    utcOffsetSeconds = (offsetHour * 60 + offsetMinute) * 60;
    if (value[zonePosition] == '-') utcOffsetSeconds = -utcOffsetSeconds;
  }

  epoch = daysFromCivil(year, static_cast<unsigned>(month),
                        static_cast<unsigned>(day)) *
              86400LL +
          hour * 3600LL + minute * 60LL + second - utcOffsetSeconds;
  return true;
}

std::string formatUtcRfc3339(int64_t epoch) {
  int64_t days = epoch / 86400;
  int64_t secondOfDay = epoch % 86400;
  if (secondOfDay < 0) {
    secondOfDay += 86400;
    --days;
  }

  int64_t year;
  unsigned month;
  unsigned day;
  civilFromDays(days, year, month, day);

  const int hour = static_cast<int>(secondOfDay / 3600);
  const int minute = static_cast<int>((secondOfDay % 3600) / 60);
  const int second = static_cast<int>(secondOfDay % 60);
  char buffer[64];
  std::snprintf(buffer, sizeof(buffer), "%04lld-%02u-%02uT%02d:%02d:%02dZ",
                static_cast<long long>(year), month, day, hour, minute, second);
  return buffer;
}

}  // namespace calendar_core
