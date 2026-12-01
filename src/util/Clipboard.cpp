#include "util/Clipboard.h"

#include "term/Kitty.h"
#include "term/Output.h"
#include "util/Sandbox.h"
#include "util/Tmux.h"

#include <cstdint>

namespace rega
{

std::string osc52(std::string_view text)
{
	return "\x1b]52;c;" +
	       kitty::base64(reinterpret_cast<const uint8_t*>(text.data()),
	                     text.size()) +
	       "\x07";
}

bool copyToClipboard(std::string_view text, bool tmux)
{
	// -w also sends the buffer to the terminal's clipboard (OSC 52).
	const bool local = localOnly();
	if(tmux)
	{
		return runTmux(local
		                   ? std::vector<std::string>{"load-buffer", "-"}
		                   : std::vector<std::string>{"load-buffer", "-w", "-"},
		               text)
		    .m_ok;
	}
	if(local)
	{
		return false; // the terminal's clipboard is the only one there is
	}
	term::writeRaw(osc52(text), true);
	return true;
}

bool tmuxSelectPane(char dir, bool tmux)
{
	if(!tmux)
	{
		return false;
	}
	return runTmux({"select-pane", std::string("-") + dir}).m_ok;
}

} // namespace rega
