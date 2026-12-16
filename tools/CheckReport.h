#pragma once

#include <juce_core/juce_core.h>

#include <cstdlib>
#include <iostream>

/**
 * Reporting for the check tools. In GitHub Actions, results are also written as workflow annotations,
 * which show on the run's page and through GitHub's public API, without needing access to the logs.
 */
namespace checkreport {

inline bool onGitHubActions() { return std::getenv("GITHUB_ACTIONS") != nullptr; }

/** level: "error", "warning" or "notice". */
inline void annotate(const char* level, const char* tool, const juce::String& message) {
    if (!onGitHubActions()) return;
    const auto escaped = message.replace("%", "%25").replace("\r", "%0D").replace("\n", "%0A");
    std::cout << "::" << level << " title=" << tool << "::" << escaped << std::endl;
}

}  // namespace checkreport
