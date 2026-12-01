#pragma once

#include <string>
#include <string_view>
#include <vector>

namespace rega
{

/// What a `tmux` command printed, and whether it exited 0.
struct TmuxResult
{
	bool m_ok = false;
	std::string m_out; ///< stdout, trailing whitespace trimmed
	std::string m_err; ///< stderr, trimmed: why it failed
};

/// Run `tmux <args>` (no shell), `input` on its stdin. Once startTmuxBroker()
/// ran, through that helper, which runs only tmuxCommandAllowed() ones.
TmuxResult runTmux(const std::vector<std::string>& args,
                   std::string_view input = {});

/// Whether `tmux <args>` is one of the commands rega runs: fixed formats only,
/// since a tmux format's #() runs a shell command.
[[nodiscard]] bool tmuxCommandAllowed(const std::vector<std::string>& args);

/// Before denyNetwork(), in tmux: start a process outside the sandbox that
/// runs tmux for rega. The sandbox's no-new-privileges flag passes to every
/// program rega starts, and a tmux that is an AppImage can't mount itself
/// (fusermount is setuid) under it. No-op outside tmux or where there is no
/// sandbox; false if the helper could not be started (tmux runs directly).
bool startTmuxBroker();

} // namespace rega
