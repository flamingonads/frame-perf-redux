// The clock on the performance panel (the headset's time zone).
#pragma once

#include <ctime>
#include <string>

/**
 * Writes a time as clock text.
 * @param local the time in the headset's time zone
 * @param format 12 (such as "3:05 PM") or 24 (such as "15:05"). Empty for anything else
 * @return the text
 */
std::string formatClock(const std::tm& local, int format);

/**
 * Writes the current time as clock text.
 * @param format 12 or 24 (as formatClock)
 * @return the text, "--:--" if the time can't be read
 */
std::string localClock(int format);
