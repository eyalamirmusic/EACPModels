#pragma once

#include <string>

namespace EACPModels::Controls
{
// Whether the page an app runs in draws its loading screen, as on the web.
bool pageShowsLoading();

// Tells that page, through its eacpLoading({progress, label, done}) where it
// has one. Does nothing off the web.
void reportLoading(float progress, const std::string& label, bool done);
} // namespace EACPModels::Controls
