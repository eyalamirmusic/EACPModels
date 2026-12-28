#include "LoadingReport.h"

#include <emscripten/em_js.h>

// clang-format off
EM_JS(void, eacp_models_report_loading, (double progress, const char* label, int done), {
    var report = globalThis["eacpLoading"];

    if (typeof report === "function")
        report({"progress": progress, "label": UTF8ToString(label), "done": !!done});
});
// clang-format on

namespace EACPModels::Controls
{
bool pageShowsLoading()
{
    return true;
}

void reportLoading(float progress, const std::string& label, bool done)
{
    eacp_models_report_loading(
        static_cast<double>(progress), label.c_str(), done ? 1 : 0);
}
} // namespace EACPModels::Controls
