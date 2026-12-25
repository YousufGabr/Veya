// The switch between Windows Ink and WinTab. The only place that uses Qt's private interface for it.
#pragma once
namespace wb {
bool winTabEnabled();
bool setWinTabEnabled(bool);  // false if that system is not available
}  // namespace wb
